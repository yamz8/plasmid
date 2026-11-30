#include "enzymes.h"

#include "plasmid.h"

#include <algorithm>

const QList<Enzyme> &commonEnzymes() {
    // The enzymes most cloning work reaches for, with REBASE cut positions.
    static const QList<Enzyme> enzymes{
        {"AatII", "GACGTC", 5, 1},   {"AflII", "CTTAAG", 1, 5},    {"AgeI", "ACCGGT", 1, 5},
        {"ApaI", "GGGCCC", 5, 1},    {"AscI", "GGCGCGCC", 2, 6},   {"AvrII", "CCTAGG", 1, 5},
        {"BamHI", "GGATCC", 1, 5},   {"BglII", "AGATCT", 1, 5},    {"BsaI", "GGTCTC", 7, 11},
        {"BsmBI", "CGTCTC", 7, 11},  {"BspHI", "TCATGA", 1, 5},    {"BsrGI", "TGTACA", 1, 5},
        {"ClaI", "ATCGAT", 2, 4},    {"DraI", "TTTAAA", 3, 3},     {"EcoRI", "GAATTC", 1, 5},
        {"EcoRV", "GATATC", 3, 3},   {"FseI", "GGCCGGCC", 6, 2},   {"HindIII", "AAGCTT", 1, 5},
        {"HpaI", "GTTAAC", 3, 3},    {"KpnI", "GGTACC", 5, 1},     {"MfeI", "CAATTG", 1, 5},
        {"MluI", "ACGCGT", 1, 5},    {"NarI", "GGCGCC", 2, 4},     {"NcoI", "CCATGG", 1, 5},
        {"NdeI", "CATATG", 2, 4},    {"NheI", "GCTAGC", 1, 5},     {"NotI", "GCGGCCGC", 2, 6},
        {"NsiI", "ATGCAT", 5, 1},    {"PacI", "TTAATTAA", 5, 3},   {"PstI", "CTGCAG", 5, 1},
        {"PvuI", "CGATCG", 4, 2},    {"PvuII", "CAGCTG", 3, 3},    {"SacI", "GAGCTC", 5, 1},
        {"SacII", "CCGCGG", 4, 2},   {"SalI", "GTCGAC", 1, 5},     {"SapI", "GCTCTTC", 8, 11},
        {"SbfI", "CCTGCAGG", 6, 2},  {"ScaI", "AGTACT", 3, 3},     {"SmaI", "CCCGGG", 3, 3},
        {"SpeI", "ACTAGT", 1, 5},    {"SphI", "GCATGC", 5, 1},     {"StuI", "AGGCCT", 3, 3},
        {"XbaI", "TCTAGA", 1, 5},    {"XhoI", "CTCGAG", 1, 5},
    };
    return enzymes;
}

const Enzyme *findEnzyme(const QString &name) {
    for (const auto &enzyme : commonEnzymes())
        if (enzyme.name.compare(name, Qt::CaseInsensitive) == 0)
            return &enzyme;
    return nullptr;
}

QList<Cut> findCuts(const QByteArray &sequence, bool circular, const Enzyme &enzyme) {
    const int length = sequence.size();
    const int size = enzyme.site.size();
    QList<Cut> cuts;
    for (const auto &match : findMotif(sequence, enzyme.site, circular)) {
        // A site read on the bottom strand is the top strand's site mirrored,
        // so its bottom cut lands on the top strand.
        int position = match.strand > 0 ? match.start + enzyme.topCut : match.start + size - enzyme.bottomCut;
        if (circular) {
            position = ((position % length) + length) % length;
            if (position == 0)
                position = length;
        } else if (position <= 0 || position >= length) {
            // Type IIS enzymes cut outside their site, which can fall off the
            // end of a linear sequence.
            continue;
        }
        cuts << Cut{position, match.start + 1, match.strand};
    }
    std::sort(cuts.begin(), cuts.end(), [](const Cut &a, const Cut &b) { return a.position < b.position; });
    // Two recognition sites can cleave the same bond. They are still two
    // sites: collapsing them made a double cutter look like a single cutter.
    cuts.erase(std::unique(cuts.begin(), cuts.end(),
                           [](const Cut &a, const Cut &b) {
                               return a.position == b.position && a.siteStart == b.siteStart && a.strand == b.strand;
                           }),
               cuts.end());
    return cuts;
}
