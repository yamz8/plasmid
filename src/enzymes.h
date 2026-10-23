#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

struct Enzyme {
    QString name;
    QByteArray site;
    // Where each strand is cut, counted from the 5' end of the site on the
    // top strand: EcoRI (G^AATT_C) cuts the top after 1 and the bottom after 5.
    int topCut = 0;
    int bottomCut = 0;
};

struct Cut {
    // The cut falls after this many bases of the top strand, so EcoRI on
    // GAATTC at 1 reports 1; a cut at the origin of a circle reports the length.
    int position = 0;
    int siteStart = 0; // 1-based first base of the recognition site
    int strand = 1;
};

const QList<Enzyme> &commonEnzymes();
const Enzyme *findEnzyme(const QString &name);
QList<Cut> findCuts(const QByteArray &sequence, bool circular, const Enzyme &enzyme);
