#include "plasmid.h"

#include <QRegularExpression>
#include <QXmlStreamReader>

#include <algorithm>

// SnapGene's .dna files are a run of packets: a type byte, a 32-bit
// big-endian length, and that many bytes. The ones a map needs are the
// cookie (9), the sequence (0), features (10), primers (5) and notes (6);
// the layout follows the notes Biopython's SnapGene reader keeps.

namespace {
quint32 bigEndian(const QByteArray &data, qsizetype at) {
    const auto *bytes = reinterpret_cast<const uchar *>(data.constData() + at);
    return quint32(bytes[0]) << 24 | quint32(bytes[1]) << 16 | quint32(bytes[2]) << 8 | quint32(bytes[3]);
}

// Qualifier and note text is often a scrap of HTML.
QString plainText(const QString &text) {
    static const QRegularExpression tag("<[^>]*>");
    QString plain = QString(text).replace(QRegularExpression("<br\\s*/?>", QRegularExpression::CaseInsensitiveOption), " ");
    plain.remove(tag);
    plain.replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"").replace("&nbsp;", " ").replace("&amp;", "&");
    return plain.simplified();
}

struct Segment {
    int start = 0, end = 0; // 1-based, end before start when it wraps
};

// Ranges for a feature's segments, in top-strand order.
bool rangesOf(QList<Segment> segments, int length, bool circular, int strand, QList<Range> *ranges, QString *error) {
    // A reverse feature may list its segments from its own 5' end.
    if (strand < 0 && segments.size() > 1 && segments.first().start > segments.last().start)
        std::reverse(segments.begin(), segments.end());
    // SnapGene splits a feature where its color changes; touching segments
    // are one stretch of DNA.
    QList<Segment> merged;
    for (const auto &segment : segments) {
        if (!merged.isEmpty() && merged.last().start <= merged.last().end && segment.start == merged.last().end + 1)
            merged.last().end = segment.end;
        else
            merged << segment;
    }
    QStringList parts;
    for (const auto &segment : merged)
        parts << QStringLiteral("%1..%2").arg(segment.start).arg(segment.end);
    int ignored = 1;
    return parseLocation(parts.size() == 1 ? parts.first() : "join(" + parts.join(',') + ")", length, circular,
                         ranges, &ignored, error);
}

void readFeatures(const QByteArray &xml, Plasmid *plasmid, QList<Problem> *problems) {
    QXmlStreamReader reader(xml);
    Feature feature;
    QList<Segment> segments;
    QString color, qualifier;
    while (!reader.atEnd()) {
        reader.readNext();
        const auto name = reader.name();
        const auto attributes = reader.attributes();
        if (reader.isStartElement() && name == u"Feature") {
            feature = Feature();
            segments.clear();
            color.clear();
            feature.type = attributes.value("type").toString();
            if (feature.type.isEmpty())
                feature.type = "misc_feature";
            const int direction = attributes.value("directionality").toInt();
            feature.strand = direction == 1 ? 1 : direction == 2 ? -1 : 0;
            if (const QString label = attributes.value("name").toString(); !label.isEmpty())
                feature.setLabel(label);
        } else if (reader.isStartElement() && name == u"Segment") {
            // Gaps are the introns between a feature's segments.
            if (attributes.value("type") == u"gap")
                continue;
            const QStringList range = attributes.value("range").toString().split('-');
            if (range.size() == 2)
                segments << Segment{range[0].toInt(), range[1].toInt()};
            if (color.isEmpty())
                color = attributes.value("color").toString();
        } else if (reader.isStartElement() && name == u"Q") {
            qualifier = attributes.value("name").toString();
            // The feature's name is its label already.
            if (qualifier == u"label" && !feature.qualifier("label").isEmpty())
                qualifier.clear();
        } else if (reader.isStartElement() && name == u"V" && !qualifier.isEmpty()) {
            Qualifier q{qualifier, {}, true, false};
            if (attributes.hasAttribute("text")) {
                q.value = plainText(attributes.value("text").toString());
            } else if (attributes.hasAttribute("int")) {
                q.value = attributes.value("int").toString();
                q.quoted = false;
            } else {
                q.value = attributes.value("predef").toString();
            }
            feature.qualifiers << q;
        } else if (reader.isEndElement() && name == u"Feature") {
            QString error;
            if (segments.isEmpty() || !rangesOf(segments, plasmid->length(), plasmid->circular, feature.strand,
                                                &feature.ranges, &error)) {
                problems->append(Problem{0, false, QStringLiteral("Left out the %1 \"%2\": %3")
                                                       .arg(feature.type, feature.label(),
                                                            error.isEmpty() ? QStringLiteral("it has no location")
                                                                            : error)});
                continue;
            }
            // White is SnapGene's color for none, and would vanish on a
            // white map; such a feature takes its type's color.
            if (const QColor c(color); c.isValid() && c.lightnessF() < 0.94)
                feature.setColor(c);
            plasmid->features << feature;
        }
    }
}

void readPrimers(const QByteArray &xml, Plasmid *plasmid) {
    QXmlStreamReader reader(xml);
    QString name;
    while (!reader.atEnd()) {
        reader.readNext();
        if (!reader.isStartElement())
            continue;
        const auto attributes = reader.attributes();
        if (reader.name() == u"Primer") {
            name = attributes.value("name").toString();
        } else if (reader.name() == u"BindingSite" && attributes.value("simplified") != u"1") {
            // Each site is listed twice, once simplified; the full one counts.
            const QStringList range = attributes.value("location").toString().split('-');
            if (range.size() != 2)
                continue;
            Feature primer;
            primer.type = "primer_bind";
            primer.strand = attributes.value("boundStrand") == u"1" ? -1 : 1;
            primer.setLabel(name);
            QString error;
            if (rangesOf({Segment{range[0].toInt(), range[1].toInt()}}, plasmid->length(), plasmid->circular,
                         primer.strand, &primer.ranges, &error))
                plasmid->features << primer;
        }
    }
}

QString readDescription(const QByteArray &xml) {
    QXmlStreamReader reader(xml);
    while (!reader.atEnd())
        if (reader.readNext() == QXmlStreamReader::StartElement && reader.name() == u"Description")
            return plainText(reader.readElementText(QXmlStreamReader::IncludeChildElements));
    return {};
}
} // namespace

bool isSnapGene(const QByteArray &data) {
    return data.size() >= 13 && data[0] == 0x09 && data.mid(5, 8) == "SnapGene";
}

ParseResult parseSnapGene(const QByteArray &data) {
    ParseResult result;
    Plasmid &plasmid = result.plasmid;
    plasmid.format = "snapgene";
    plasmid.name = "Untitled";
    QByteArray features, primers, notes;
    bool seenSequence = false;
    for (qsizetype at = 0; at < data.size();) {
        if (at + 5 > data.size()) {
            result.problems << Problem{0, false, "The file ends in the middle of a packet"};
            break;
        }
        const char type = data[at];
        const quint32 size = bigEndian(data, at + 1);
        if (size > quint32(data.size() - at - 5)) {
            result.problems << Problem{0, !seenSequence, "The file is cut short"};
            break;
        }
        const QByteArray body = data.mid(at + 5, size);
        at += 5 + size;
        if (type == 0x00 && !seenSequence && !body.isEmpty()) {
            seenSequence = true;
            plasmid.circular = body[0] & 0x01;
            QChar bad;
            for (char c : body.mid(1)) {
                if (isBase(c))
                    plasmid.sequence += QChar::fromLatin1(c).toUpper().toLatin1();
                else if (bad.isNull())
                    bad = QChar::fromLatin1(c);
            }
            if (!bad.isNull())
                result.problems << Problem{0, true, QStringLiteral("\"%1\" is not a base").arg(bad)};
        } else if (type == 0x0A) {
            features = body;
        } else if (type == 0x05) {
            primers = body;
        } else if (type == 0x06) {
            notes = body;
        }
    }
    if (!seenSequence || plasmid.sequence.isEmpty()) {
        result.problems << Problem{0, true, "The SnapGene file holds no DNA sequence"};
        return result;
    }
    // Features are read after the sequence, whichever comes first, since
    // their locations are checked against its length.
    readFeatures(features, &plasmid, &result.problems);
    readPrimers(primers, &plasmid);
    plasmid.description = readDescription(notes);
    return result;
}
