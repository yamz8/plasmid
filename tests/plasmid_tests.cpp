#include <QDir>
#include <QFile>
#include <QImage>
#include <QLocalServer>
#include <QLocalSocket>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "enzymes.h"
#include "filepicker.h"
#include "maplayout.h"
#include "plasmid.h"
#include "theme.h"
#include "translator.h"

namespace {
// 40 bp, so positions are easy to count: ten bases per group.
const char *SmallRecord = R"(LOCUS       pTest                     40 bp    DNA     circular SYN 01-JAN-2026
DEFINITION  A small test plasmid.
ACCESSION   .
FEATURES             Location/Qualifiers
     source          1..40
                     /organism="synthetic DNA construct"
     CDS             complement(11..30)
                     /label=tetR
                     /codon_start=1
                     /note="a long note that wraps onto a second line, with
                     a ""quoted"" word"
                     /pseudo
     misc_feature    join(35..40,1..5)
                     /label="across the origin"
ORIGIN
        1 atgcatgcat ggatccgggg aaaacccctt gaattcaaaa
//
)";

class FakePicker : public FilePicker {
public:
    QUrl lastSave, lastExport;
    void openSequence(const QUrl &) override {}
    void saveSequence(const QUrl &url) override { lastSave = url; }
    void exportMap(const QUrl &url) override { lastExport = url; }
};

QString examplePath() { return QStringLiteral(EXAMPLES_DIR "/pUC19.gb"); }

void writeFile(const QString &path, const QByteArray &contents) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(contents);
}

// One SnapGene packet: a type byte, a big-endian length, the bytes.
QByteArray packet(char type, const QByteArray &body) {
    QByteArray bytes(1, type);
    const quint32 size = body.size();
    for (int shift : {24, 16, 8, 0})
        bytes += char((size >> shift) & 0xff);
    return bytes + body;
}

QByteArray snapGeneFile() {
    QByteArray cookie("SnapGene");
    cookie += QByteArray("\x00\x01\x00\x0f\x00\x0e", 6);
    const QByteArray features = R"(<?xml version="1.0"?><Features nextValidID="4">
<Feature name="wraps" type="misc_feature" directionality="1"><Segment range="35-5" color="#3366cc"/></Feature>
<Feature name="KanR" type="CDS" directionality="2"><Segment range="21-25" color="#ffffff"/><Segment range="11-20" color="#ffffff"/>
<Q name="label"><V text="ignored"/></Q><Q name="note"><V text="&lt;html&gt;&lt;body&gt;kanamycin &amp;amp; more&lt;/body&gt;&lt;/html&gt;"/></Q>
<Q name="codon_start"><V int="1"/></Q></Feature>
<Feature name="spliced" type="CDS" directionality="1"><Segment range="1-4"/><Segment range="5-8" type="gap"/><Segment range="9-12"/></Feature>
</Features>)";
    const QByteArray primers = R"(<?xml version="1.0"?><Primers><Primer name="fwd" sequence="GGATCC">
<BindingSite location="11-16" boundStrand="0"/><BindingSite location="11-16" boundStrand="0" simplified="1"/></Primer></Primers>)";
    const QByteArray notes = R"(<Notes><Description>&lt;html&gt;&lt;body&gt;A test vector&lt;/body&gt;&lt;/html&gt;</Description></Notes>)";
    return packet(0x09, cookie) + packet(0x00, "\x01" "atgcatgcatggatccggggaaaaccccttgaattcaaaa") +
           packet(0x0A, features) + packet(0x05, primers) + packet(0x06, notes) + packet(0x11, "skipped");
}

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
} // namespace

class PlasmidTests : public QObject {
    Q_OBJECT

private slots:
    void genBankParsesRecord()
    {
        const ParseResult result = parseGenBank(SmallRecord);
        QVERIFY(result.ok());
        const Plasmid &p = result.plasmid;
        QCOMPARE(p.name, QString("pTest"));
        QCOMPARE(p.length(), 40);
        QVERIFY(p.circular);
        QCOMPARE(p.description, QString("A small test plasmid."));
        QCOMPARE(p.sequence.left(10), QByteArray("ATGCATGCAT"));
        QCOMPARE(p.features.size(), 3);

        const Feature &cds = p.features[1];
        QCOMPARE(cds.type, QString("CDS"));
        QCOMPARE(cds.strand, -1);
        QCOMPARE(cds.start(), 11);
        QCOMPARE(cds.end(), 30);
        QCOMPARE(cds.length(), 20);
        QCOMPARE(cds.label(), QString("tetR"));
        QCOMPARE(cds.qualifier("note"), QString("a long note that wraps onto a second line, with a \"quoted\" word"));
        QCOMPARE(cds.qualifiers[1].quoted, false); // codon_start=1
        QCOMPARE(cds.qualifiers[3].flag, true);    // pseudo
    }

    void genBankJoinsAcrossOrigin()
    {
        const Feature wrap = parseGenBank(SmallRecord).plasmid.features[2];
        QCOMPARE(wrap.ranges, (QList<Range>{{34, 40}, {0, 5}}));
        QCOMPARE(wrap.strand, 1);
        QCOMPARE(wrap.start(), 35);
        QCOMPARE(wrap.end(), 5);
        QCOMPARE(wrap.length(), 11);
        QCOMPARE(formatLocation(wrap), QString("join(35..40,1..5)"));

        QList<Range> ranges;
        int strand = 0;
        QString error;
        QVERIFY(parseLocation("complement(join(35..40,1..5))", 40, true, &ranges, &strand, &error));
        QCOMPARE(ranges, (QList<Range>{{34, 40}, {0, 5}}));
        QCOMPARE(strand, -1);

        // Written in the reverse strand's order, stored in the top strand's.
        QVERIFY(parseLocation("join(complement(1..5),complement(35..40))", 40, true, &ranges, &strand, &error));
        QCOMPARE(ranges, (QList<Range>{{34, 40}, {0, 5}}));
        QCOMPARE(strand, -1);

        // The 35..5 shorthand wraps on a circle and is an error on a line.
        QVERIFY(parseLocation("35..5", 40, true, &ranges, &strand, &error));
        QCOMPARE(ranges, (QList<Range>{{34, 40}, {0, 5}}));
        QVERIFY(!parseLocation("35..5", 40, false, &ranges, &strand, &error));

        QVERIFY(parseLocation("<1..>12", 40, true, &ranges, &strand, &error));
        QCOMPARE(ranges, (QList<Range>{{0, 12}}));
        QVERIFY(parseLocation("7", 40, true, &ranges, &strand, &error));
        QCOMPARE(ranges, (QList<Range>{{6, 7}}));
    }

    void genBankRoundTrips()
    {
        const Plasmid original = parseGenBank(SmallRecord).plasmid;
        const ParseResult again = parseGenBank(writeGenBank(original));
        QVERIFY(again.ok());
        QCOMPARE(again.plasmid.sequence, original.sequence);
        QCOMPARE(again.plasmid.circular, true);
        QCOMPARE(again.plasmid.features, original.features);
        QVERIFY(writeGenBank(original).contains("DEFINITION  A small test plasmid."));

        // pUC19 survives a round trip whole, colors included.
        Plasmid puc = loadSequenceFile(examplePath()).plasmid;
        puc.features[1].setColor(QColor("#123456"));
        const Plasmid back = parseGenBank(writeGenBank(puc)).plasmid;
        QCOMPARE(back.features, puc.features);
        QCOMPARE(back.features[1].color(), QColor("#123456"));
    }

    void genBankReportsProblems()
    {
        QString broken = SmallRecord;
        broken.replace("complement(11..30)", "complement(11..90)");
        const ParseResult result = parseGenBank(broken);
        // A location that can't be read loses its feature, not the file.
        QVERIFY(result.ok());
        QCOMPARE(result.plasmid.features.size(), 2);
        QCOMPARE(result.problems.first().line, 7);
        QVERIFY(!result.problems.first().error);
        QVERIFY(result.problems.first().message.contains("outside"));
        QVERIFY(result.problems.first().source);

        // A linear record whose feature runs across the origin is a circle.
        QString wrapped = SmallRecord;
        wrapped.replace("circular SYN", "linear   SYN").replace("join(35..40,1..5)", "35..5");
        const ParseResult circle = parseGenBank(wrapped);
        QVERIFY(circle.ok());
        QVERIFY(circle.plasmid.circular);
        QCOMPARE(circle.plasmid.features[2].ranges, (QList<Range>{{34, 40}, {0, 5}}));

        QList<Range> ranges;
        int strand = 0;
        QString error;
        QVERIFY(parseLocation("one-of(12,15)..30", 40, true, &ranges, &strand, &error));
        QCOMPARE(ranges, (QList<Range>{{11, 30}}));

        QVERIFY(!parseGenBank("LOCUS       empty 0 bp DNA circular\n//\n").ok());
        QVERIFY(!parseSequence("hello").ok());
    }

    void genBankKeepsLocationText()
    {
        const char *record = R"(LOCUS       partial                   40 bp    DNA     circular SYN 01-JAN-2026
FEATURES             Location/Qualifiers
     gene            <1..>20
                     /gene="partial"
     CDS             order(1..5,10..15)
                     /gene="ordered"
     misc_feature    12^13
                     /note="between bases"
     misc_feature    one-of(8,12)..16
                     /note="uncertain end"
ORIGIN
        1 atgcatgcat ggatccgggg aaaacccctt gaattcaaaa
//
)";
        const Plasmid parsed = parseGenBank(record).plasmid;
        QCOMPARE(parsed.features.size(), 4);
        const QString written = writeGenBank(parsed);
        QVERIFY(written.contains("<1..>20"));
        QVERIFY(written.contains("order(1..5,10..15)"));
        QVERIFY(written.contains("12^13"));
        QVERIFY(written.contains("one-of(8,12)..16"));
        // The bases still parse, and a second save does not degrade them.
        const QString again = writeGenBank(parseGenBank(written).plasmid);
        QVERIFY(again.contains("<1..>20"));
        QVERIFY(again.contains("order(1..5,10..15)"));

        Plasmid edited = parsed;
        edited.features[0].ranges = {Range{0, 10}};
        edited.features[0].sourceLocation.clear();
        QVERIFY(!writeGenBank(edited).contains("<1..>20"));
    }

    void snapGeneParses()
    {
        const QByteArray data = snapGeneFile();
        QVERIFY(isSnapGene(data));
        const ParseResult result = parseSequence(data);
        QVERIFY(result.ok());
        const Plasmid &p = result.plasmid;
        QCOMPARE(p.format, QString("snapgene"));
        QVERIFY(p.circular);
        QCOMPARE(p.length(), 40);
        QCOMPARE(p.sequence.left(10), QByteArray("ATGCATGCAT"));
        QCOMPARE(p.description, QString("A test vector"));
        QCOMPARE(p.features.size(), 4);

        // A segment that ends before it starts runs across the origin.
        QCOMPARE(p.features[0].ranges, (QList<Range>{{34, 40}, {0, 5}}));
        QCOMPARE(p.features[0].color(), QColor("#3366cc"));
        // Touching segments, listed from the 5' end of a reverse feature,
        // are one stretch; white is no color at all.
        const Feature &kan = p.features[1];
        QCOMPARE(kan.ranges, (QList<Range>{{10, 25}}));
        QCOMPARE(kan.strand, -1);
        QCOMPARE(kan.label(), QString("KanR"));
        QCOMPARE(kan.qualifier("note"), QString("kanamycin & more"));
        QCOMPARE(kan.color(), Feature::defaultColor("CDS"));
        int labels = 0;
        for (const auto &q : kan.qualifiers)
            labels += q.key == "label";
        QCOMPARE(labels, 1);
        // Gaps are left out of the location.
        QCOMPARE(p.features[2].ranges, (QList<Range>{{0, 4}, {8, 12}}));
        // A primer's binding site is listed twice and read once.
        QCOMPARE(p.features[3].type, QString("primer_bind"));
        QCOMPARE(p.features[3].ranges, (QList<Range>{{10, 16}}));

        // Saved as GenBank, it reads back the same.
        const ParseResult again = parseGenBank(writeGenBank(p));
        QVERIFY(again.ok());
        QCOMPARE(again.plasmid.features, p.features);

        // A cut-short file says so instead of guessing.
        QVERIFY(!parseSnapGene(data.left(30)).ok());
        QTemporaryDir dir;
        writeFile(dir.filePath("pKan.dna"), data);
        QCOMPARE(loadSequenceFile(dir.filePath("pKan.dna")).plasmid.name, QString("pKan"));
    }

    void fastaParses()
    {
        const ParseResult result = parseFasta(">pFasta a description\nACGT acgt\nNNNN\n");
        QVERIFY(result.ok());
        QCOMPARE(result.plasmid.name, QString("pFasta"));
        QCOMPARE(result.plasmid.description, QString("a description"));
        QCOMPARE(result.plasmid.sequence, QByteArray("ACGTACGTNNNN"));
        QVERIFY(result.plasmid.circular);
        QVERIFY(!parseFasta(">bad\nACGTXZ\n").ok());
        QCOMPARE(parseSequence(">x\nACGT").plasmid.format, QString("fasta"));
    }

    void reverseComplement_data()
    {
        QTest::addColumn<QByteArray>("input");
        QTest::addColumn<QByteArray>("expected");
        QTest::newRow("plain") << QByteArray("GAATTCAAG") << QByteArray("CTTGAATTC");
        QTest::newRow("iupac") << QByteArray("ACGTRYKMBDHVN") << QByteArray("NBDHVKMRYACGT");
        QTest::newRow("lower") << QByteArray("aacg") << QByteArray("cgtt");
        QTest::newRow("palindrome") << QByteArray("GGATCC") << QByteArray("GGATCC");
    }

    void reverseComplement()
    {
        QFETCH(QByteArray, input);
        QFETCH(QByteArray, expected);
        QCOMPARE(::reverseComplement(input), expected);
        QCOMPARE(::reverseComplement(::reverseComplement(input)), input);
    }

    void sitesOnBothStrands()
    {
        // BsaI (GGTCTC, cuts 1/5 downstream) forward at base 6, and its
        // reverse complement GAGACC at base 27.
        const QByteArray sequence = "AAAAAGGTCTCAAAAAAAAAAAAAAAGAGACCAAAAAAAAAAAAAAAA";
        const Enzyme *bsa = findEnzyme("bsai");
        QVERIFY(bsa);
        const QList<Cut> cuts = findCuts(sequence, false, *bsa);
        QCOMPARE(cuts.size(), 2);
        QCOMPARE(cuts[0].position, 12); // after GGTCTC + 1 base
        QCOMPARE(cuts[0].strand, 1);
        QCOMPARE(cuts[0].siteStart, 6);
        QCOMPARE(cuts[1].position, 21); // 1 base before GAGACC's 5' end on the bottom strand
        QCOMPARE(cuts[1].strand, -1);
        QCOMPARE(cuts[1].siteStart, 27);

        // A palindrome is found once, not once per strand.
        const QList<Cut> eco = findCuts("AAGAATTCAA", false, *findEnzyme("EcoRI"));
        QCOMPARE(eco.size(), 1);
        QCOMPARE(eco[0].position, 3);

        // Two BsaI sites can cleave the same bond. They are still two sites,
        // or a double cutter would be drawn as a single cutter.
        const QList<Cut> sameBond = findCuts("GGTCTCAAAAAAGAGACCAAAAAA", true, *bsa);
        QCOMPARE(sameBond.size(), 2);
        QCOMPARE(sameBond[0].position, 7);
        QCOMPARE(sameBond[1].position, 7);
        QVERIFY(sameBond[0].siteStart != sameBond[1].siteStart);
    }

    void sitesWrapAroundOrigin()
    {
        // GAATTC split by the origin: ATTC at the start, GA at the end.
        const QByteArray sequence = "ATTCCCCCCCCCCCCCCCGA";
        const Enzyme &eco = *findEnzyme("EcoRI");
        const QList<Cut> circular = findCuts(sequence, true, eco);
        QCOMPARE(circular.size(), 1);
        QCOMPARE(circular[0].siteStart, 19);
        QCOMPARE(circular[0].position, 19); // G^AATTC: after the G at 19
        QVERIFY(findCuts(sequence, false, eco).isEmpty());

        // A reverse-strand type IIS site whose cut lands past the origin.
        // GAGACC starts on base 19 and runs past the origin; BsaI cuts the
        // top strand 5 bases before it, at 13.
        const QByteArray reverse = "GACCCCCCCCCCCCCCCCGA";
        const QList<Cut> bsa = findCuts(reverse, true, *findEnzyme("BsaI"));
        QCOMPARE(bsa.size(), 1);
        QCOMPARE(bsa[0].strand, -1);
        QCOMPARE(bsa[0].siteStart, 19);
        QCOMPARE(bsa[0].position, 13);
    }

    void motifSearchBothStrandsAndOrigin()
    {
        const QByteArray sequence = "CCAGGTTTTTTTTTTTACCTGG";
        // CCWGG is its own reverse complement: one hit per site.
        QCOMPARE(findMotif(sequence, "CCWGG", true).size(), 2);
        // A primer and its reverse complement.
        const QList<Match> hits = findMotif(sequence, "ACCTG", true);
        QCOMPARE(hits.size(), 2);
        QCOMPARE(hits[0].strand, -1); // CAGGT on the top strand at 1
        QCOMPARE(hits[0].start, 1);
        QCOMPARE(hits[1].strand, 1);
        QCOMPARE(hits[1].start, 16);
        // Across the origin only when circular.
        QCOMPARE(findMotif(sequence, "TGGCCA", true).size(), 1);
        QCOMPARE(findMotif(sequence, "TGGCCA", false).size(), 0);
        QVERIFY(!isValidMotif("ACGX"));
    }

    void motifFastPathMatchesTheFullSearch()
    {
        // Lowercase and U take the base-by-base search, so both paths
        // must agree on the same sequence.
        QRandomGenerator random(7);
        QByteArray sequence;
        for (int i = 0; i < 20000; ++i)
            sequence += "ACGT"[random.bounded(4)];
        for (bool circular : {true, false})
            for (const auto &enzyme : commonEnzymes()) {
                const QList<Match> fast = findMotif(sequence, enzyme.site, circular);
                const QList<Match> full = findMotif(sequence.toLower(), enzyme.site, circular);
                QCOMPARE(fast.size(), full.size());
                for (int i = 0; i < fast.size(); ++i) {
                    QCOMPARE(fast[i].start, full[i].start);
                    QCOMPARE(fast[i].strand, full[i].strand);
                }
            }
        QCOMPARE(findMotif("GAAUUC", "GAATTC", false).size(), 1);
    }

    void mapSkipsRepeatedAnnotation()
    {
        const char *record = R"(LOCUS       pDup                      60 bp    DNA     circular SYN 01-JAN-2026
FEATURES             Location/Qualifiers
     source          1..60
     gene            1..30
                     /gene="bla"
     CDS             1..30
                     /gene="bla"
                     /product="beta-lactamase"
     gene            35..50
                     /gene="orphan"
     mat_peptide     1..12
                     /gene="bla"
                     /product="signal"
     misc_binding    52..54
     misc_binding    56..58
     rep_origin      40..45
ORIGIN
        1 atgcatgcat ggatccgggg aaaacccctt gaattcaaaa atgcatgcat ggatccgggg
//
)";
        const Plasmid p = parseGenBank(record).plasmid;
        // The source and the gene its CDS draws again are left off the map.
        QCOMPARE(shownFeatures(p), (QList<bool>{false, false, true, true, true, true, true, true}));
        QCOMPARE(p.features[4].label(), QString("signal"));
        QStringList texts;
        for (const auto &label : layoutMap(p, MapOptions()).labels)
            texts << label.text;
        // Two features known only as misc_binding go unlabeled; the one
        // rep_origin keeps its type as its name.
        QVERIFY(!texts.contains("misc_binding"));
        QVERIFY(texts.contains("rep_origin"));
        QVERIFY(texts.contains("bla"));
        QCOMPARE(texts.count("bla"), 1);
    }

    void crowdedMapsStayOnThePage_data()
    {
        QTest::addColumn<bool>("linear");
        QTest::newRow("circular") << false;
        QTest::newRow("linear") << true;
    }

    void crowdedMapsStayOnThePage()
    {
        // A phage-sized record with hundreds of genes, like an NCBI genome.
        QFETCH(bool, linear);
        QRandomGenerator random(3);
        Plasmid p;
        p.name = "crowd";
        for (int i = 0; i < 50000; ++i)
            p.sequence += "ACGT"[random.bounded(4)];
        for (int i = 0; i < 600; ++i) {
            Feature feature;
            feature.type = "CDS";
            const int start = random.bounded(49000);
            feature.ranges << Range{start, start + 60 + random.bounded(900)};
            feature.strand = random.bounded(2) ? 1 : -1;
            feature.setLabel(QStringLiteral("gene%1").arg(i));
            p.features << feature;
        }
        MapOptions options;
        options.linear = linear;
        for (int i = 0; i < 200; ++i)
            options.sites << MapSite{QStringLiteral("Site%1").arg(i), random.bounded(50000)};
        const MapLayout layout = layoutMap(p, options);
        // Every feature is drawn, labeled or not.
        QCOMPARE(layout.features.size(), 600);
        // The labels that fit don't overlap, and the page stays a page.
        for (int i = 0; i < layout.labels.size(); ++i)
            for (int j = i + 1; j < layout.labels.size(); ++j)
                QVERIFY(!layout.labels[i].rect.intersects(layout.labels[j].rect));
        QVERIFY2(layout.size.height() < 2.2 * layout.size.width(),
                 qPrintable(QStringLiteral("%1 x %2").arg(layout.size.width()).arg(layout.size.height())));
        QVERIFY(layout.labels.size() > 40);
    }

    void svgRenderOutput()
    {
        const Plasmid puc = loadSequenceFile(examplePath()).plasmid;
        MapOptions options;
        for (const auto &cut : findCuts(puc.sequence, true, *findEnzyme("EcoRI")))
            options.sites << MapSite{"EcoRI", cut.position};
        const QByteArray svg = renderSvg(puc, options);
        QVERIFY(svg.startsWith("<?xml"));
        QVERIFY(svg.contains("<svg"));
        QVERIFY(svg.contains("viewBox"));
        QVERIFY(svg.contains("<title>pUC19</title>"));
        QVERIFY(svg.contains(">pUC19<"));
        QVERIFY(svg.contains(">AmpR<"));
        QVERIFY(svg.contains(">ori<"));
        QVERIFY(svg.contains("EcoRI (396)"));
        // The screen marks are never exported.
        options.selected = 9;
        options.interactive = true;
        options.accent = QColor("#ff00ff");
        QVERIFY(!renderSvg(puc, options).toLower().contains("#ff00ff"));

        const QImage png = renderPng(puc, options, 1200);
        QCOMPARE(png.width(), 1200);
        QCOMPARE(png.pixelColor(2, 2), QColor(Qt::white));

        QTemporaryDir dir;
        QString error;
        QVERIFY(exportMap(puc, options, dir.filePath("map.svg"), 1000, &error));
        QVERIFY(readFile(dir.filePath("map.svg")).contains("AmpR"));
        QVERIFY(!exportMap(puc, options, dir.filePath("map.pdf"), 1000, &error));
    }

    void labelsDoNotOverlap_data()
    {
        QTest::addColumn<bool>("linear");
        QTest::addColumn<double>("rotation");
        QTest::newRow("circular") << false << 0.0;
        QTest::newRow("rotated") << false << 137.0;
        QTest::newRow("linear") << true << 0.0;
    }

    void labelsDoNotOverlap()
    {
        QFETCH(bool, linear);
        QFETCH(double, rotation);
        const Plasmid puc = loadSequenceFile(examplePath()).plasmid;
        MapOptions options;
        options.linear = linear;
        options.rotation = rotation;
        // Every site of every enzyme, the most crowded map there is.
        for (const auto &enzyme : commonEnzymes())
            for (const auto &cut : findCuts(puc.sequence, true, enzyme))
                options.sites << MapSite{enzyme.name, cut.position};
        QCOMPARE(options.sites.size(), 29);
        // And a crowd of made-up ones packed into the cloning site.
        for (int i = 0; i < 30; ++i)
            options.sites << MapSite{QStringLiteral("Site%1").arg(i), 400 + 2 * i};
        const MapLayout layout = layoutMap(puc, options);
        for (int i = 0; i < layout.labels.size(); ++i)
            for (int j = i + 1; j < layout.labels.size(); ++j)
                QVERIFY2(!layout.labels[i].rect.intersects(layout.labels[j].rect),
                         qPrintable(layout.labels[i].text + " overlaps " + layout.labels[j].text));
        // Everything drawn fits on the canvas.
        const QRectF canvas(QPointF(0, 0), layout.size);
        for (const auto &label : layout.labels)
            QVERIFY(canvas.contains(label.rect));
    }

    void mapHitsWhatItDraws()
    {
        const Plasmid puc = loadSequenceFile(examplePath()).plasmid;
        const MapLayout layout = layoutMap(puc, MapOptions());
        // The middle of AmpR's arc is AmpR.
        const int ampR = 9;
        const QPointF middle = layout.markerAt((1626 + 2486) / 2.0, 0).p1();
        QCOMPARE(layout.featureAt(middle), ampR);
        QCOMPARE(layout.positionAt(middle), (1626 + 2486) / 2);
        QCOMPARE(layout.featureAt(QPointF(1, 1)), -1);
    }

    void backendEditsUndoAndRedo()
    {
        FakePicker picker;
        Backend backend(&picker);
        QVERIFY(backend.openFile(examplePath()));
        QVERIFY(!backend.dirty());
        const int count = backend.plasmid().features.size();

        const int added = backend.addFeature({{"label", "insert"}, {"type", "CDS"}, {"start", 2600},
                                              {"end", 20}, {"strand", -1}, {"color", "#d6609a"}});
        QCOMPARE(added, count);
        QVERIFY(backend.dirty());
        const Feature &feature = backend.plasmid().features[added];
        QCOMPARE(feature.ranges, (QList<Range>{{2599, 2686}, {0, 20}}));
        QCOMPARE(feature.strand, -1);
        QCOMPARE(feature.color(), QColor("#d6609a"));
        QCOMPARE(feature.label(), QString("insert"));

        QVERIFY(backend.updateFeature(added, {{"label", "renamed"}}));
        QCOMPARE(backend.plasmid().features[added].label(), QString("renamed"));
        // Unchanged positions keep the join as it was.
        QCOMPARE(backend.plasmid().features[added].ranges.size(), 2);

        backend.undo();
        QCOMPARE(backend.plasmid().features[added].label(), QString("insert"));
        backend.undo();
        QCOMPARE(backend.plasmid().features.size(), count);
        QVERIFY(!backend.dirty());
        backend.redo();
        QCOMPARE(backend.plasmid().features.size(), count + 1);
        QVERIFY(backend.dirty());

        QVERIFY(!backend.updateFeature(added, {{"start", 0}}));
        QVERIFY(!backend.error().isEmpty());

        backend.removeFeature(added);
        QCOMPARE(backend.plasmid().features.size(), count);
    }

    void backendCanChangeTopology()
    {
        Backend backend;
        QVERIFY(backend.openFile(examplePath()));
        QVERIFY(backend.circular());
        QVERIFY(!backend.dirty());
        const int sites = backend.siteCount();
        backend.setCircular(false);
        QVERIFY(!backend.circular());
        QVERIFY(backend.linear());
        QVERIFY(backend.dirty());
        QCOMPARE(backend.status(), QString("Read as linear"));
        backend.undo();
        QVERIFY(backend.circular());
        QVERIFY(!backend.dirty());
        QCOMPARE(backend.siteCount(), sites);
        backend.setCircular(true);
        QVERIFY(!backend.dirty());
    }

    void backendSaveKeepsTheSource()
    {
        QTemporaryDir dir;
        const QString source = dir.filePath("pUC19.gb");
        QVERIFY(QFile::copy(examplePath(), source));
        const QByteArray before = readFile(source);

        FakePicker picker;
        Backend backend(&picker);
        QVERIFY(backend.openFile(source));
        backend.updateFeature(9, {{"label", "bla"}});
        // The first save asks where, and suggests a new file beside the source.
        backend.save();
        QVERIFY(picker.lastSave.isValid());
        QVERIFY(picker.lastSave.toLocalFile() != source);
        QCOMPARE(QFileInfo(picker.lastSave.toLocalFile()).absolutePath(), dir.path());
        QCOMPARE(readFile(source), before);

        const QString copy = dir.filePath("pUC19-edited.gb");
        QVERIFY(backend.saveTo(copy));
        QVERIFY(!backend.dirty());
        QCOMPARE(readFile(source), before);
        QCOMPARE(loadSequenceFile(copy).plasmid.features[9].label(), QString("bla"));
        // No temporary file is left beside it.
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 2);

        // Later saves go to the chosen file without asking again.
        picker.lastSave.clear();
        backend.updateFeature(9, {{"label", "AmpR"}});
        backend.save();
        QVERIFY(!picker.lastSave.isValid());
        QCOMPARE(loadSequenceFile(copy).plasmid.features[9].label(), QString("AmpR"));
    }

    void backendRemembersRecentFiles()
    {
        QTemporaryDir dir;
        QStringList copies;
        for (int i = 0; i < 11; ++i) {
            copies << dir.filePath(QStringLiteral("copy%1.gb").arg(i));
            QVERIFY(QFile::copy(examplePath(), copies.last()));
        }
        Backend backend;
        backend.setRecentPath(dir.filePath("state/recent"));
        QVERIFY(backend.recentFiles().isEmpty());
        for (const QString &path : copies)
            QVERIFY(backend.openFile(path));
        // Newest first, and only the nine the window has keys for.
        QVariantList recent = backend.recentFiles();
        QCOMPARE(recent.size(), 9);
        QCOMPARE(recent.first().toMap().value("path").toString(), copies[10]);
        QCOMPARE(recent.last().toMap().value("path").toString(), copies[2]);

        // Opening one again moves it to the top instead of repeating it.
        QVERIFY(backend.openFile(copies[5]));
        recent = backend.recentFiles();
        QCOMPARE(recent.size(), 9);
        QCOMPARE(recent.first().toMap().value("path").toString(), copies[5]);
        QCOMPARE(recent[1].toMap().value("path").toString(), copies[10]);

        // A file that is gone drops off the list.
        QVERIFY(QFile::remove(copies[10]));
        QCOMPARE(backend.recentFiles()[1].toMap().value("path").toString(), copies[9]);
        QVERIFY(backend.openRecent(1));
        QCOMPARE(backend.fileName(), QString("copy9.gb"));
        QVERIFY(!backend.openRecent(20));
    }

    void backendOpensTheBundledExample()
    {
        QTemporaryDir dir;
        FakePicker picker;
        Backend backend(&picker);
        backend.setRecentPath(dir.filePath("recent"));
        QVERIFY(backend.openExample());
        QCOMPARE(backend.name(), QString("pUC19"));
        QCOMPARE(backend.length(), 2686);
        // It isn't a file of the user's, so it isn't remembered, and saving
        // starts somewhere real rather than inside the binary.
        QVERIFY(backend.recentFiles().isEmpty());
        QVERIFY(backend.fileName().isEmpty());
        backend.saveAs();
        QVERIFY(picker.lastSave.isLocalFile());
        QVERIFY(!picker.lastSave.toLocalFile().startsWith(':'));
        QCOMPARE(QFileInfo(picker.lastSave.toLocalFile()).fileName(), QString("pUC19-edited.gb"));
    }

    void backendMarksTheCursorOnceUsed()
    {
        Backend backend;
        QVERIFY(backend.openFile(examplePath()));
        QCOMPARE(backend.mapOptions().cursor, -1);
        // Setting it where it already is still counts as placing it.
        backend.setCursor(0);
        QCOMPARE(backend.mapOptions().cursor, 0);
        QVERIFY(backend.openFile(examplePath()));
        QCOMPARE(backend.mapOptions().cursor, -1);
        backend.search("GAATTC");
        QCOMPARE(backend.mapOptions().cursor, 395);
    }

    void backendListsCuttingEnzymesFirst()
    {
        Backend backend;
        QVERIFY(backend.openFile(examplePath()));
        int previous = 0;
        QStringList groups;
        for (const QVariant &value : backend.enzymes()) {
            const int count = value.toMap().value("count").toInt();
            const int rank = count == 1 ? 0 : count > 1 ? 1 : 2;
            QVERIFY(rank >= previous);
            previous = rank;
            const QString group = value.toMap().value("group").toString();
            if (groups.isEmpty() || groups.last() != group)
                groups << group;
        }
        QCOMPARE(groups, QStringList({"Cut once", "Cut more than once", "Don't cut"}));
        QCOMPARE(backend.enzymes().first().toMap().value("name").toString(), QString("AatII"));
    }

    void backendShowsSingleCutters()
    {
        Backend backend;
        QVERIFY(backend.openFile(examplePath()));
        QVERIFY(backend.singleCuttersOnly());
        QCOMPARE(backend.siteCount(), 17);
        for (const auto &site : backend.sites())
            QVERIFY(site.enzyme != "BspHI"); // cuts pUC19 three times
        backend.setEnzymeEnabled("EcoRI", false);
        QCOMPARE(backend.siteCount(), 16);
        backend.setSingleCuttersOnly(false);
        QVERIFY(backend.siteCount() > 17);
        backend.setAllEnzymesEnabled(false);
        QCOMPARE(backend.siteCount(), 0);
    }

    void backendSearchesBothStrands()
    {
        Backend backend;
        QVERIFY(backend.openFile(examplePath()));
        // M13 rev primer binds the top strand, so it is found on the bottom.
        QCOMPARE(backend.search("CAGGAAACAGCTATGAC"), 1);
        QCOMPARE(backend.hits().first().strand, -1);
        QCOMPARE(backend.cursor(), 464);
        QCOMPARE(backend.search("gtaaaacgacggccagt"), 1);
        QCOMPARE(backend.hits().first().strand, 1);
        QCOMPARE(backend.search("ACGX"), 0);
    }

    void themeFallsBack()
    {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QCOMPARE(theme.background(), QColor("#0e0e10"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsAccent()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        writeFile(dir.path() + "/theme/colors.toml",
                  "mode = \"light\"\n"
                  "accent = \"#112233\"\n"
                  "bg = #fafafa # paper\n"
                  "foreground = '#202020'\n"
                  "color1 = \"#aa0000\"\n");
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());

        // A bare accent, which some themes write, is still the accent.
        writeFile(dir.path() + "/theme/colors.toml", "accent = #abcdef\n");
        Theme bare(dir.path());
        QCOMPARE(bare.accent(), QColor("#abcdef"));
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads()
    {
        QTemporaryDir dir, hypr;
        const QString response = hypr.filePath("response.json"), command = hypr.filePath("hyprctl");
        const QString calls = hypr.filePath("calls");
        writeFile(command, "#!/bin/sh\necho call >> '" + calls.toUtf8() + "'\ncat '" + response.toUtf8() + "'\n");
        QVERIFY(QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        writeFile(response, "{\"int\":4}");
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(theme.radius(), 4);

        writeFile(response, "{\"int\":10}");
        QTest::qWait(300);
        QCOMPARE(theme.radius(), 4);
        // A partial line is not a reload.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(theme.radius(), 4);
        hyprland->write("oaded>>\n");
        hyprland->flush();
        QTRY_COMPARE(theme.radius(), 10);
    }

    void translatorFallsBackToEnglish()
    {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile()
    {
        QTemporaryDir dir;
        writeFile(dir.path() + "/language", "pt-BR\n");
        writeFile(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})");
        writeFile(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})");

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorPicksPluralForms()
    {
        QTemporaryDir dir;
        writeFile(dir.path() + "/language", "ru\n");
        writeFile(dir.path() + "/en.json", R"({"%n sites": {"one": "%n site", "other": "%n sites"}})");
        writeFile(dir.path() + "/ru.json", R"({"%n sites": {"one": "%n сайт", "few": "%n сайта", "many": "%n сайтов", "other": "%n сайта"}})");

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n sites", nullptr, 21), QString("%n сайт"));
        QCOMPARE(translator.translate("Main", "%n sites", nullptr, 22), QString("%n сайта"));
        QCOMPARE(translator.translate("Main", "%n sites", nullptr, 25), QString("%n сайтов"));
        QCOMPARE(Translator::pluralCategory("ar", 11), QString("many"));
        QCOMPARE(Translator::pluralCategory("ja", 1), QString("other"));
    }

    void bundledCatalogsAreValid()
    {
        // Every shipped catalog parses, and keeps each %1 of its English key.
        const QDir catalogs(QStringLiteral(EXAMPLES_DIR "/../src/i18n"));
        const QStringList files = catalogs.entryList({"*.json"}, QDir::Files);
        QVERIFY(files.contains("en.json"));
        for (const auto &name : files) {
            QJsonParseError error;
            const QJsonDocument document = QJsonDocument::fromJson(readFile(catalogs.filePath(name)), &error);
            QVERIFY2(error.error == QJsonParseError::NoError, qPrintable(name + ": " + error.errorString()));
            const QJsonObject object = document.object();
            for (auto it = object.begin(); it != object.end(); ++it) {
                if (!it.value().isString())
                    continue;
                for (const char *marker : {"%1", "%2"})
                    if (it.key().contains(marker))
                        QVERIFY2(it.value().toString().contains(marker), qPrintable(name + ": " + it.key()));
            }
        }
    }
};

QTEST_MAIN(PlasmidTests)
#include "plasmid_tests.moc"
