#pragma once

#include <QByteArray>
#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>

// One stretch of a feature on the top strand: 0-based, end exclusive.
struct Range {
    int start = 0;
    int end = 0;
    bool operator==(const Range &other) const { return start == other.start && end == other.end; }
};

struct Qualifier {
    QString key;
    QString value;
    // Numbers such as /codon_start=1 are written without quotes, and a flag
    // such as /pseudo has no value at all; both are kept as they were read.
    bool quoted = true;
    bool flag = false;
    bool operator==(const Qualifier &other) const {
        return key == other.key && value == other.value && quoted == other.quoted && flag == other.flag;
    }
};

struct Feature {
    QString type;
    // In top-strand order, as GenBank writes them, so a feature that joins
    // across the origin reads (2500..2686, 1..100).
    QList<Range> ranges;
    // 1 forward, -1 reverse (complement), 0 for no direction.
    int strand = 1;
    QList<Qualifier> qualifiers;

    QString label() const;
    void setLabel(const QString &label);
    QColor color() const;
    void setColor(const QColor &color);
    QString qualifier(const QString &key) const;
    void setQualifier(const QString &key, const QString &value);
    void removeQualifier(const QString &key);

    // 1-based positions of the first and last base, as a person reads them.
    int start() const { return ranges.isEmpty() ? 0 : ranges.first().start + 1; }
    int end() const { return ranges.isEmpty() ? 0 : ranges.last().end; }
    int length() const;
    // The location text as the file wrote it, kept so a save does not turn
    // `<1..>200` into `1..200` or `order()` into `join()`. Cleared when the
    // range is edited, and then formatLocation() writes a new one.
    QString sourceLocation;
    bool operator==(const Feature &other) const {
        return type == other.type && ranges == other.ranges && strand == other.strand &&
               qualifiers == other.qualifiers;
    }

    static QColor defaultColor(const QString &type);
};

struct Problem {
    int line = 0;
    bool error = true;
    // English, for the command line and the tests. source is the same text
    // as a translation key, with args still separate, so the window can
    // translate it again when the language changes.
    QString message;
    const char *source = nullptr;
    QStringList args;
};

// Fills message from source and args. A Qt error string (no source) is stored as-is.
inline Problem makeProblem(int line, bool error, const char *source, const QStringList &args = {}) {
    Problem problem;
    problem.line = line;
    problem.error = error;
    problem.source = source;
    problem.args = args;
    problem.message = QString::fromUtf8(source);
    for (const QString &arg : args)
        problem.message = problem.message.arg(arg);
    return problem;
}

struct Plasmid {
    QString name;
    QString description;
    QByteArray sequence;
    bool circular = true;
    QString format; // "genbank", "fasta" or "snapgene"
    // The GenBank lines between LOCUS and FEATURES, kept verbatim on save.
    QString header;
    QString molecule = "DNA";
    QString division = "SYN";
    QList<Feature> features;

    int length() const { return sequence.size(); }
};

struct ParseResult {
    Plasmid plasmid;
    QList<Problem> problems;
    bool ok() const {
        for (const auto &problem : problems)
            if (problem.error)
                return false;
        return true;
    }
};

ParseResult parseGenBank(const QString &text);
ParseResult parseFasta(const QString &text);
// SnapGene's binary .dna files, read for their sequence, features and primers.
bool isSnapGene(const QByteArray &data);
ParseResult parseSnapGene(const QByteArray &data);
// Picks the format from the content, so a FASTA file named .gb still opens.
ParseResult parseSequence(const QByteArray &data);
ParseResult loadSequenceFile(const QString &path);

QString formatLocation(const Feature &feature);
bool parseLocation(const QString &text, int length, bool circular, QList<Range> *ranges, int *strand,
                   QString *error);

QString writeGenBank(const Plasmid &plasmid);
// Writes beside the target and renames over it, so a failed save leaves the
// old file whole.
bool saveGenBank(const Plasmid &plasmid, const QString &path, QString *error);

// Which features a map shows, by index: not the source feature that spans
// the whole record, nor a gene that a CDS or RNA of the same name already
// draws, as NCBI records annotate every gene twice or three times.
QList<bool> shownFeatures(const Plasmid &plasmid);

QByteArray reverseComplement(const QByteArray &sequence);

struct Match {
    int start = 0; // 0-based on the top strand
    int length = 0;
    int strand = 1;
};
// IUPAC-aware search of both strands, wrapping past the origin when circular.
QList<Match> findMotif(const QByteArray &sequence, const QByteArray &motif, bool circular);
bool isValidMotif(const QByteArray &motif);
// A base or IUPAC code, in either case.
bool isBase(char c);
