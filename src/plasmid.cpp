#include "plasmid.h"

#include <QDate>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <cstring>
#include <iterator>

namespace {
// IUPAC codes as sets of bases: A=1, C=2, G=4, T=8; 0 for anything else.
struct BaseTable {
    unsigned char bits[256] = {};
    BaseTable() {
        const std::pair<char, int> codes[] = {{'A', 1}, {'C', 2}, {'G', 4}, {'T', 8}, {'U', 8},
                                              {'R', 5}, {'Y', 10}, {'S', 6}, {'W', 9}, {'K', 12},
                                              {'M', 3}, {'B', 14}, {'D', 13}, {'H', 11}, {'V', 7}, {'N', 15}};
        for (const auto &[code, value] : codes) {
            bits[uchar(code)] = value;
            bits[uchar(code | 0x20)] = value;
        }
    }
};

int baseBits(char c) {
    // A table, since a genome's site search asks this billions of times.
    static const BaseTable table;
    return table.bits[uchar(c)];
}

char complementBase(char c) {
    const bool lower = c >= 'a' && c <= 'z';
    char upper = lower ? char(c - 32) : c;
    switch (upper) {
    case 'A': upper = 'T'; break;
    case 'T': case 'U': upper = 'A'; break;
    case 'C': upper = 'G'; break;
    case 'G': upper = 'C'; break;
    case 'R': upper = 'Y'; break;
    case 'Y': upper = 'R'; break;
    case 'K': upper = 'M'; break;
    case 'M': upper = 'K'; break;
    case 'B': upper = 'V'; break;
    case 'V': upper = 'B'; break;
    case 'D': upper = 'H'; break;
    case 'H': upper = 'D'; break;
    default: break; // S, W, N and anything else pair with themselves.
    }
    return lower ? char(upper + 32) : upper;
}

struct Node {
    QList<Range> ranges;
    int strand = 1;
};

// A small recursive-descent reader for GenBank locations: ranges, single
// bases, complement(), join() and order(), with < and > partial markers.
class LocationReader {
public:
    LocationReader(const QString &text, int length, bool circular)
        : m_text(QString(text).remove(QRegularExpression("\\s"))), m_length(length), m_circular(circular) {}

    bool read(Node *node, QString *error) {
        if (!readNode(node) || m_pos != m_text.size()) {
            *error = m_error.isEmpty() ? QStringLiteral("Cannot read the location \"%1\"").arg(m_text) : m_error;
            return false;
        }
        return true;
    }

private:
    bool take(const QString &word) {
        if (!m_text.mid(m_pos).startsWith(word))
            return false;
        m_pos += word.size();
        return true;
    }

    bool readNumber(int *value) {
        take("<") || take(">");
        if (take("one-of(")) {
            // One of several possible ends: take the first.
            if (!readNumber(value))
                return false;
            while (m_pos < m_text.size() && m_text[m_pos] != ')')
                ++m_pos;
            return take(")");
        }
        const int begin = m_pos;
        while (m_pos < m_text.size() && m_text[m_pos].isDigit())
            ++m_pos;
        bool ok = false;
        *value = m_text.mid(begin, m_pos - begin).toInt(&ok);
        return ok;
    }

    bool readNode(Node *node) {
        if (take("complement(")) {
            if (!readNode(node) || !take(")"))
                return false;
            node->strand = -node->strand;
            return true;
        }
        if (take("join(") || take("order(")) {
            QList<Node> children;
            do {
                Node child;
                if (!readNode(&child))
                    return false;
                children << child;
            } while (take(","));
            if (!take(")"))
                return false;
            // join(complement(b),complement(a)) lists the parts in the
            // reverse strand's order; store them in top-strand order.
            bool allReverse = true, mixed = false;
            for (const auto &child : children) {
                allReverse = allReverse && child.strand < 0;
                mixed = mixed || child.strand != children.first().strand;
            }
            if (allReverse)
                std::reverse(children.begin(), children.end());
            node->strand = allReverse ? -1 : 1;
            if (mixed) {
                m_error = QStringLiteral("Mixed strands in one location are not supported");
                return false;
            }
            for (const auto &child : children)
                node->ranges << child.ranges;
            return true;
        }
        if (m_pos < m_text.size() && !m_text[m_pos].isDigit() && m_text[m_pos] != '<' && m_text[m_pos] != '>' &&
            !m_text.mid(m_pos).startsWith("one-of(")) {
            m_error = m_text.mid(m_pos).contains(':')
                ? QStringLiteral("Locations in other records are not supported: %1").arg(m_text)
                : QString();
            return false;
        }
        int first = 0, last = 0;
        if (!readNumber(&first))
            return false;
        last = first;
        if (take("..") || take(".")) {
            if (!readNumber(&last))
                return false;
        } else if (take("^")) {
            // A site between two bases has no length; show it on the first.
            if (!readNumber(&last))
                return false;
            last = first;
        }
        if (first < 1 || last < 1 || first > m_length || last > m_length) {
            m_error = QStringLiteral("Position %1 is outside the %2 bp sequence")
                          .arg(qMax(first, last) > m_length ? qMax(first, last) : qMin(first, last))
                          .arg(m_length);
            return false;
        }
        if (first <= last) {
            node->ranges << Range{first - 1, last};
        } else if (m_circular) {
            // Some files write a feature across the origin as 2500..100.
            node->ranges << Range{first - 1, m_length} << Range{0, last};
        } else {
            m_error = QStringLiteral("Range %1..%2 runs backwards on a linear sequence").arg(first).arg(last);
            return false;
        }
        return true;
    }

    QString m_text;
    int m_length;
    bool m_circular;
    int m_pos = 0;
    QString m_error;
};

int parenDepth(const QString &text) {
    return text.count('(') - text.count(')');
}

void addQualifier(Feature *feature, const QString &text) {
    // text starts after the slash: key="value", key=value, or key.
    const int equals = text.indexOf('=');
    Qualifier qualifier;
    if (equals < 0) {
        qualifier.key = text.trimmed();
        qualifier.flag = true;
        qualifier.quoted = false;
    } else {
        qualifier.key = text.left(equals).trimmed();
        QString value = text.mid(equals + 1).trimmed();
        if (value.startsWith('"')) {
            value = value.mid(1);
            if (value.endsWith('"'))
                value.chop(1);
            value.replace("\"\"", "\"");
        } else {
            qualifier.quoted = false;
        }
        qualifier.value = value;
    }
    feature->qualifiers << qualifier;
}

// Quotes inside a GenBank value are doubled, so a value is closed when it
// holds an even number of quotes past its opening one.
bool quoteOpen(const QString &text) {
    const int equals = text.indexOf('=');
    if (equals < 0)
        return false;
    const QString value = text.mid(equals + 1).trimmed();
    if (!value.startsWith('"'))
        return false;
    return value.count('"') % 2 == 1;
}

// Adds a line's bases to the sequence, uppercased, skipping spaces,
// position numbers and the extra characters given, and returns the first
// character that is not a base, or a null QChar.
QChar appendBases(const QString &line, QByteArray *sequence, const char *skipped = "") {
    QChar bad;
    for (const QChar c : line) {
        if (c.isSpace() || c.isDigit() || (c.unicode() < 128 && c.unicode() && std::strchr(skipped, c.toLatin1())))
            continue;
        if (c.unicode() < 128 && baseBits(c.toLatin1())) {
            sequence->append(c.toUpper().toLatin1());
        } else if (bad.isNull()) {
            bad = c;
        }
    }
    return bad;
}

QString wrapped(const QString &text, int width, const QString &indent, bool breakAnywhere) {
    // Breaks at spaces where it can; long unbroken values (translations,
    // sequences) are cut at the width.
    QStringList lines;
    QString rest = text;
    while (rest.size() > width) {
        int cut = breakAnywhere ? -1 : rest.lastIndexOf(' ', width);
        if (cut <= 0)
            cut = width;
        lines << rest.left(cut).trimmed();
        rest = rest.mid(cut).trimmed();
    }
    lines << rest;
    return lines.join("\n" + indent);
}
} // namespace

QString Feature::qualifier(const QString &key) const {
    for (const auto &q : qualifiers)
        if (q.key == key)
            return q.value;
    return {};
}

void Feature::setQualifier(const QString &key, const QString &value) {
    for (auto &q : qualifiers)
        if (q.key == key) {
            q.value = value;
            q.flag = false;
            return;
        }
    qualifiers << Qualifier{key, value, true, false};
}

void Feature::removeQualifier(const QString &key) {
    qualifiers.erase(std::remove_if(qualifiers.begin(), qualifiers.end(),
                                    [&](const Qualifier &q) { return q.key == key; }),
                     qualifiers.end());
}

QString Feature::label() const {
    // The peptides cut from a polyprotein all carry its gene's name, so
    // their own product names tell them apart.
    if (type.endsWith("_peptide") || type == "propeptide")
        for (const char *key : {"label", "product"})
            if (const QString value = qualifier(key); !value.isEmpty())
                return value;
    for (const char *key : {"label", "gene", "product", "locus_tag", "standard_name"}) {
        const QString value = qualifier(key);
        if (!value.isEmpty())
            return value;
    }
    const QString note = qualifier("note");
    if (!note.isEmpty() && note.size() <= 32)
        return note;
    return type;
}

void Feature::setLabel(const QString &label) {
    // A label is written as /label, which ApE and SnapGene both read; the
    // gene or product it may have come from is left as it was.
    if (label.isEmpty())
        removeQualifier("label");
    else
        setQualifier("label", label);
}

QColor Feature::color() const {
    // ApE's color qualifiers are the closest thing GenBank has to a standard.
    const QColor stored(qualifier(strand < 0 ? "ApEinfo_revcolor" : "ApEinfo_fwdcolor"));
    if (stored.isValid())
        return stored;
    const QColor other(qualifier(strand < 0 ? "ApEinfo_fwdcolor" : "ApEinfo_revcolor"));
    return other.isValid() ? other : defaultColor(type);
}

void Feature::setColor(const QColor &color) {
    setQualifier("ApEinfo_fwdcolor", color.name());
    setQualifier("ApEinfo_revcolor", color.name());
}

int Feature::length() const {
    int total = 0;
    for (const auto &range : ranges)
        total += range.end - range.start;
    return total;
}

QColor Feature::defaultColor(const QString &type) {
    // Muted, distinct colors that print well and read on white.
    if (type == "CDS") return QColor("#4a7fc1");
    if (type == "gene") return QColor("#6a9fd8");
    if (type == "promoter") return QColor("#3f9b5a");
    if (type == "terminator") return QColor("#c4473d");
    if (type == "rep_origin") return QColor("#d9a326");
    if (type == "primer_bind") return QColor("#8a5cc2");
    if (type == "protein_bind") return QColor("#2f9c9c");
    if (type == "RBS") return QColor("#e07b39");
    if (type == "misc_feature") return QColor("#8c8f96");
    return QColor("#7d8592");
}

QList<bool> shownFeatures(const Plasmid &plasmid) {
    const auto &features = plasmid.features;
    auto overlap = [](const Feature &a, const Feature &b) {
        for (const auto &x : a.ranges)
            for (const auto &y : b.ranges)
                if (x.start < y.end && y.start < x.end)
                    return true;
        return false;
    };
    // Features other than genes, by the gene name or locus tag they carry.
    QHash<QString, QList<int>> named;
    for (int i = 0; i < features.size(); ++i)
        if (features[i].type != "gene")
            for (const char *key : {"gene", "locus_tag"})
                if (const QString value = features[i].qualifier(key); !value.isEmpty())
                    named[value] << i;
    QList<bool> shown(features.size(), true);
    for (int i = 0; i < features.size(); ++i) {
        const Feature &feature = features[i];
        if (feature.ranges.isEmpty() || (feature.type == "source" && feature.length() >= plasmid.length())) {
            shown[i] = false;
            continue;
        }
        if (feature.type != "gene")
            continue;
        for (const char *key : {"gene", "locus_tag"}) {
            const QString value = feature.qualifier(key);
            if (value.isEmpty())
                continue;
            for (int other : named.value(value))
                if (overlap(feature, features[other]))
                    shown[i] = false;
        }
    }
    return shown;
}

QByteArray reverseComplement(const QByteArray &sequence) {
    QByteArray result(sequence.size(), Qt::Uninitialized);
    for (qsizetype i = 0; i < sequence.size(); ++i)
        result[sequence.size() - 1 - i] = complementBase(sequence[i]);
    return result;
}

bool isBase(char c) {
    return baseBits(c);
}

bool isValidMotif(const QByteArray &motif) {
    if (motif.isEmpty())
        return false;
    for (char c : motif)
        if (!baseBits(c))
            return false;
    return true;
}

QList<Match> findMotif(const QByteArray &sequence, const QByteArray &motif, bool circular) {
    QList<Match> matches;
    const int n = sequence.size(), m = motif.size();
    if (!isValidMotif(motif) || m > n || n == 0)
        return matches;
    // The window past the end lets a circular sequence match across the origin.
    const QByteArray haystack = circular ? sequence + sequence.left(m - 1) : sequence;
    const int starts = circular ? n : n - m + 1;
    const QByteArray reverse = reverseComplement(motif);
    QByteArray forwardBits(m, 0), reverseBits(m, 0);
    for (int i = 0; i < m; ++i) {
        forwardBits[i] = char(baseBits(motif[i]));
        reverseBits[i] = char(baseBits(reverse[i]));
    }
    const bool palindrome = forwardBits == reverseBits;
    // A site of plain bases in a sequence with no lowercase or U matches
    // only its exact bytes, which a byte search finds far faster; enzyme
    // sites are, so a genome's sites take milliseconds, not seconds.
    const auto plain = [](const QByteArray &bytes, const char *allowed) {
        return std::all_of(bytes.begin(), bytes.end(), [&](char c) { return c && std::strchr(allowed, c); });
    };
    if (plain(motif, "ACGT") && std::none_of(haystack.begin(), haystack.end(),
                                             [](char c) { return c == 'U' || (c >= 'a' && c <= 'z'); })) {
        QList<Match> forward, backward;
        for (qsizetype at = haystack.indexOf(motif); at >= 0 && at < starts; at = haystack.indexOf(motif, at + 1))
            forward << Match{int(at), m, 1};
        if (!palindrome)
            for (qsizetype at = haystack.indexOf(reverse); at >= 0 && at < starts;
                 at = haystack.indexOf(reverse, at + 1))
                backward << Match{int(at), m, -1};
        // In the same order as the search below: by position, forward first.
        std::merge(forward.begin(), forward.end(), backward.begin(), backward.end(), std::back_inserter(matches),
                   [](const Match &x, const Match &y) { return x.start < y.start; });
        return matches;
    }
    // Each base as its set of bases once, so the search compares bits.
    QByteArray codes(haystack.size(), Qt::Uninitialized);
    for (qsizetype i = 0; i < haystack.size(); ++i)
        codes[i] = char(baseBits(haystack[i]));
    const uchar *bases = reinterpret_cast<const uchar *>(codes.constData());
    auto matchesAt = [&](const QByteArray &bits, int at) {
        const uchar *want = reinterpret_cast<const uchar *>(bits.constData());
        for (int i = 0; i < m; ++i) {
            const uchar base = bases[at + i];
            // A base matches when everything it might be is allowed.
            if (!base || (base & ~want[i]))
                return false;
        }
        return true;
    };
    for (int at = 0; at < starts; ++at) {
        if (matchesAt(forwardBits, at))
            matches << Match{at, m, 1};
        if (!palindrome && matchesAt(reverseBits, at))
            matches << Match{at, m, -1};
    }
    return matches;
}

QString formatLocation(const Feature &feature) {
    if (!feature.sourceLocation.isEmpty())
        return feature.sourceLocation;
    QStringList parts;
    for (const auto &range : feature.ranges)
        parts << (range.end - range.start == 1 ? QString::number(range.end)
                                               : QStringLiteral("%1..%2").arg(range.start + 1).arg(range.end));
    QString location = parts.size() == 1 ? parts.first() : "join(" + parts.join(',') + ")";
    return feature.strand < 0 ? "complement(" + location + ")" : location;
}

bool parseLocation(const QString &text, int length, bool circular, QList<Range> *ranges, int *strand,
                   QString *error) {
    LocationReader reader(text, length, circular);
    Node node;
    if (!reader.read(&node, error))
        return false;
    *ranges = node.ranges;
    *strand = node.strand;
    return true;
}

ParseResult parseGenBank(const QString &text) {
    ParseResult result;
    Plasmid &plasmid = result.plasmid;
    plasmid.format = "genbank";
    const QStringList lines = QString(text).replace("\r\n", "\n").split('\n');

    enum class Section { Before, Header, Features, Origin, Done } section = Section::Before;
    QStringList header;
    QByteArray sequence;
    // Features are read first and their locations checked once the length
    // is known, since ORIGIN comes last.
    struct Pending {
        Feature feature;
        QString location;
        int line = 0;
    };
    QList<Pending> pending;
    bool inQuote = false;
    int declaredLength = -1;
    int originLine = 0;

    for (int i = 0; i < lines.size(); ++i) {
        const QString &line = lines[i];
        const int number = i + 1;
        if (section == Section::Done) {
            if (line.startsWith("LOCUS")) {
                result.problems << makeProblem(number, false, "The file holds more than one record; showing the first");
                break;
            }
            continue;
        }
        if (line.startsWith("//")) {
            section = Section::Done;
            continue;
        }
        if (section == Section::Before) {
            if (line.trimmed().isEmpty())
                continue;
            if (!line.startsWith("LOCUS")) {
                result.problems << makeProblem(number, true, "A GenBank file starts with a LOCUS line");
                return result;
            }
            const QStringList tokens = line.mid(5).split(' ', Qt::SkipEmptyParts);
            plasmid.name = tokens.value(0);
            for (int t = 1; t < tokens.size(); ++t) {
                const QString token = tokens[t];
                if ((token == "bp" || token == "aa") && t > 0)
                    declaredLength = tokens[t - 1].toInt();
                if (token == "aa")
                    result.problems << makeProblem(number, true, "This is a protein record, not a DNA sequence");
                if (token.compare("circular", Qt::CaseInsensitive) == 0)
                    plasmid.circular = true;
                else if (token.compare("linear", Qt::CaseInsensitive) == 0)
                    plasmid.circular = false;
                else if (token.contains("DNA") || token.contains("RNA"))
                    plasmid.molecule = token;
            }
            if (!tokens.join(' ').contains(QRegularExpression("\\b(circular|linear)\\b",
                                                              QRegularExpression::CaseInsensitiveOption))) {
                // An RNA, such as an mRNA record, is never a circle.
                if (plasmid.molecule.contains("RNA")) {
                    plasmid.circular = false;
                } else {
                    result.problems << makeProblem(number, false,
                                                    "LOCUS gives no topology; treating the sequence as circular");
                }
            }
            // Division and date are the last two tokens when present.
            static const QRegularExpression date("^\\d{1,2}-[A-Z]{3}-\\d{4}$");
            if (tokens.size() >= 2 && date.match(tokens.last()).hasMatch() && tokens.size() >= 3)
                plasmid.division = tokens[tokens.size() - 2];
            section = Section::Header;
            continue;
        }
        if (section == Section::Header) {
            if (line.startsWith("FEATURES")) {
                section = Section::Features;
                continue;
            }
            if (line.startsWith("ORIGIN")) {
                section = Section::Origin;
                originLine = number;
                continue;
            }
            if (line.startsWith("DEFINITION"))
                plasmid.description = line.mid(12).trimmed();
            else if (line.startsWith("            ") && header.size() && header.last().startsWith("DEFINITION") &&
                     plasmid.description == header.last().mid(12).trimmed())
                plasmid.description += " " + line.trimmed();
            header << line;
            continue;
        }
        if (section == Section::Features) {
            if (line.startsWith("ORIGIN")) {
                section = Section::Origin;
                originLine = number;
                continue;
            }
            if (!line.startsWith(' ') && !line.trimmed().isEmpty()) {
                // Some files put BASE COUNT or CONTIG between features and sequence.
                if (line.startsWith("CONTIG"))
                    result.problems << makeProblem(number, true, "Contig records without a sequence are not supported");
                continue;
            }
            if (line.trimmed().isEmpty())
                continue;
            const bool continuation = line.startsWith(QString(21, ' ')) || (line.size() > 5 && line[5] == ' ');
            if (!continuation) {
                Pending next;
                next.feature.type = line.mid(5, 16).trimmed();
                next.location = line.mid(21).trimmed();
                if (next.feature.type.contains(' ')) {
                    // A key longer than 15 characters runs into the location.
                    const QStringList parts = line.trimmed().split(' ', Qt::SkipEmptyParts);
                    next.feature.type = parts.value(0);
                    next.location = parts.mid(1).join("");
                }
                next.line = number;
                pending << next;
                inQuote = false;
                continue;
            }
            if (pending.isEmpty())
                continue;
            Pending &current = pending.last();
            const QString content = line.trimmed();
            if (inQuote) {
                Qualifier &q = current.feature.qualifiers.last();
                // Translations and sequences wrap without spaces.
                const bool joined = q.key == "translation" || q.key.endsWith("sequence");
                QString piece = content;
                const bool closes = piece.count('"') % 2 == 1;
                if (closes && piece.endsWith('"'))
                    piece.chop(1);
                piece.replace("\"\"", "\"");
                q.value += (joined ? "" : " ") + piece;
                inQuote = !closes;
            } else if (content.startsWith('/')) {
                addQualifier(&current.feature, content.mid(1));
                inQuote = quoteOpen(content.mid(1));
            } else if (current.feature.qualifiers.isEmpty() &&
                       (parenDepth(current.location) > 0 || current.location.endsWith(','))) {
                current.location += content;
            } else {
                result.problems << makeProblem(number, false, "Skipped a line that is not part of a feature");
            }
            continue;
        }
        if (section == Section::Origin) {
            if (const QChar bad = appendBases(line, &sequence); !bad.isNull())
                result.problems << makeProblem(number, true, "\"%1\" is not a base", {QString(bad)});
        }
    }

    plasmid.header = header.join('\n');
    plasmid.sequence = sequence;
    if (section == Section::Before) {
        result.problems << makeProblem(1, true, "The file is empty");
        return result;
    }
    if (!originLine) {
        result.problems << makeProblem(int(lines.size()), true, "The record has no sequence (no ORIGIN section)");
        return result;
    }
    if (sequence.isEmpty())
        result.problems << makeProblem(originLine, true, "The sequence is empty");
    if (section != Section::Done)
        result.problems << makeProblem(int(lines.size()), false, "The record does not end with //");
    if (declaredLength >= 0 && declaredLength != sequence.size())
        result.problems << makeProblem(1, false, "LOCUS says %1 bp but the sequence has %2 bp",
                                       {QString::number(declaredLength), QString::number(sequence.size())});
    if (plasmid.name.isEmpty())
        plasmid.name = "Untitled";

    // Some exporters write a plasmid as linear yet keep its features that
    // run across the origin; those only make sense on a circle.
    if (!plasmid.circular) {
        for (const auto &item : pending) {
            QList<Range> ranges;
            int strand = 1;
            QString error;
            if (!parseLocation(item.location, sequence.size(), false, &ranges, &strand, &error) &&
                parseLocation(item.location, sequence.size(), true, &ranges, &strand, &error)) {
                plasmid.circular = true;
                result.problems << makeProblem(item.line, false,
                                                "A feature runs across the origin, so the sequence is read as circular");
                break;
            }
        }
    }
    for (auto &item : pending) {
        QString error;
        int strand = 1;
        // One location this reader can't follow loses that feature, not the file.
        if (!parseLocation(item.location, sequence.size(), plasmid.circular, &item.feature.ranges, &strand, &error)) {
            result.problems << makeProblem(item.line, false, "Left out a %1: %2", {item.feature.type, error});
            continue;
        }
        item.feature.strand = strand;
        item.feature.sourceLocation = QString(item.location).remove(QRegularExpression("\\s"));
        plasmid.features << item.feature;
    }
    return result;
}

ParseResult parseFasta(const QString &text) {
    ParseResult result;
    Plasmid &plasmid = result.plasmid;
    plasmid.format = "fasta";
    plasmid.circular = true;
    const QStringList lines = QString(text).replace("\r\n", "\n").split('\n');
    bool seenHeader = false;
    for (int i = 0; i < lines.size(); ++i) {
        const QString line = lines[i].trimmed();
        if (line.isEmpty() || line.startsWith(';'))
            continue;
        if (line.startsWith('>')) {
            if (seenHeader) {
                result.problems << makeProblem(i + 1, false, "The file holds more than one sequence; showing the first");
                break;
            }
            seenHeader = true;
            const QString title = line.mid(1).trimmed();
            plasmid.name = title.section(' ', 0, 0);
            plasmid.description = title.section(' ', 1).trimmed();
            if (title.contains(QRegularExpression("\\blinear\\b", QRegularExpression::CaseInsensitiveOption)))
                plasmid.circular = false;
            continue;
        }
        if (const QChar bad = appendBases(line, &plasmid.sequence, "*-"); !bad.isNull())
            result.problems << makeProblem(i + 1, true, "\"%1\" is not a base", {QString(bad)});
    }
    if (plasmid.name.isEmpty())
        plasmid.name = "Untitled";
    if (plasmid.sequence.isEmpty())
        result.problems << makeProblem(1, true, "The file holds no sequence");
    else if (plasmid.circular)
        result.problems << makeProblem(1, false, "FASTA has no topology; treating the sequence as circular");
    return result;
}

ParseResult parseSequence(const QByteArray &data) {
    if (isSnapGene(data))
        return parseSnapGene(data);
    const QString text = QString::fromUtf8(data);
    const QString start = text.trimmed();
    if (start.startsWith('>') || start.startsWith(';'))
        return parseFasta(text);
    if (start.startsWith("LOCUS"))
        return parseGenBank(text);
    // A GenBank release file opens with its own header before the first record.
    static const QRegularExpression locus("^LOCUS ", QRegularExpression::MultilineOption);
    if (const auto match = locus.match(text.left(100000)); match.hasMatch()) {
        ParseResult result = parseGenBank(text.mid(match.capturedStart()));
        const int skipped = int(text.left(match.capturedStart()).count('\n'));
        for (auto &problem : result.problems)
            if (problem.line > 0)
                problem.line += skipped;
        return result;
    }
    ParseResult result;
    result.problems << makeProblem(1, true, start.isEmpty() ? "The file is empty"
                                                            : "This is neither a GenBank nor a FASTA file");
    return result;
}

ParseResult loadSequenceFile(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        ParseResult result;
        result.problems << Problem{0, true, file.errorString(), nullptr, {}};
        return result;
    }
    ParseResult result = parseSequence(file.readAll());
    // A FASTA title is often a long description; the file name reads better.
    if ((result.plasmid.format == "fasta" || result.plasmid.format == "snapgene") &&
        (result.plasmid.name.isEmpty() || result.plasmid.name == "Untitled"))
        result.plasmid.name = QFileInfo(path).completeBaseName();
    return result;
}

QString writeGenBank(const Plasmid &plasmid) {
    QString out;
    QString name = plasmid.name;
    name.replace(QRegularExpression("\\s+"), "_");
    if (name.isEmpty())
        name = "Untitled";
    const QString date = QLocale(QLocale::English).toString(QDate::currentDate(), "dd-MMM-yyyy").toUpper();
    out += QStringLiteral("LOCUS       %1 %2 bp    %3 %4 %5 %6\n")
               .arg(name, -16)
               .arg(plasmid.length(), 11)
               .arg(plasmid.molecule, -7)
               .arg(plasmid.circular ? "circular" : "linear  ")
               .arg(plasmid.division.isEmpty() ? QStringLiteral("SYN") : plasmid.division)
               .arg(date);
    if (!plasmid.header.trimmed().isEmpty()) {
        out += plasmid.header;
        if (!out.endsWith('\n'))
            out += '\n';
    } else {
        const QString definition = plasmid.description.isEmpty() ? QStringLiteral(".") : plasmid.description;
        out += "DEFINITION  " + wrapped(definition, 67, QString(12, ' '), false) + "\n";
        out += "ACCESSION   .\nVERSION     .\nKEYWORDS    .\nSOURCE      synthetic DNA construct\n"
               "  ORGANISM  synthetic DNA construct\n";
    }
    out += "FEATURES             Location/Qualifiers\n";
    const QString indent(21, ' ');
    for (const auto &feature : plasmid.features) {
        out += QStringLiteral("     %1").arg(feature.type, -16) +
               wrapped(formatLocation(feature), 58, indent, true) + "\n";
        for (const auto &q : feature.qualifiers) {
            QString text = "/" + q.key;
            if (!q.flag) {
                QString value = q.value;
                if (q.quoted)
                    value = "\"" + value.replace("\"", "\"\"") + "\"";
                text += "=" + value;
            }
            const bool joined = q.key == "translation" || q.key.endsWith("sequence");
            out += indent + wrapped(text, 58, indent, joined) + "\n";
        }
    }
    out += "ORIGIN\n";
    const QByteArray lower = plasmid.sequence.toLower();
    for (int i = 0; i < lower.size(); i += 60) {
        QString line = QStringLiteral("%1").arg(i + 1, 9);
        for (int j = i; j < qMin<int>(i + 60, lower.size()); j += 10)
            line += " " + QString::fromLatin1(lower.mid(j, 10));
        out += line + "\n";
    }
    out += "//\n";
    return out;
}

bool saveGenBank(const Plasmid &plasmid, const QString &path, QString *error) {
    QSaveFile file(path);
    // A folder that cannot hold a temp file fails the save, rather than
    // truncating the GenBank file and rewriting it in place.
    file.setDirectWriteFallback(false);
    const QByteArray data = writeGenBank(plasmid).toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}
