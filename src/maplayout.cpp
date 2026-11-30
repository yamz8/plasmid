#include "maplayout.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QHash>
#include <QImage>
#include <QLocale>
#include <QPainter>
#include <QPainterPathStroker>
#include <QSaveFile>
#include <QSvgGenerator>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace {
constexpr double Backbone = 300;  // circular backbone radius
constexpr double LaneGap = 22;    // between feature lanes, inward
constexpr double Band = 14;       // feature arc thickness
constexpr double PrimerBand = 5;  // primers are thin, with a barb at the 3' end
constexpr double LabelRadius = Backbone + 56;
constexpr double ElbowRadius = Backbone + 36;
constexpr double LabelGap = 2;
constexpr double LinearWidth = 1000;
constexpr double RowHeight = 18;
// Rows of labels a linear map stacks above and below itself, before it
// leaves the less important ones off.
constexpr int MaxSiteRows = 10;
constexpr int MaxFeatureRows = 14;

QFont font(int pixels, bool bold = false) {
    // Helvetica is named in the SVG, and every system has it or a
    // metric-compatible stand-in (Arial, Liberation Sans, Nimbus Sans), so a
    // figure keeps its spacing wherever it is opened.
    QFont f("Helvetica");
    f.setFamilies({"Helvetica", "Arial", "Liberation Sans", "Nimbus Sans", "DejaVu Sans"});
    f.setStyleHint(QFont::SansSerif);
    f.setPixelSize(pixels);
    f.setBold(bold);
    return f;
}

// A label in its feature's hue, darkened until it reads on white with the
// 4.5:1 contrast WCAG asks of text, however pale the feature is drawn.
QColor labelColor(const QColor &color) {
    auto luminance = [](const QColor &c) {
        auto channel = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
        return 0.2126 * channel(c.redF()) + 0.7152 * channel(c.greenF()) + 0.0722 * channel(c.blueF());
    };
    QColor label = color.darker(150);
    for (int i = 0; i < 20 && 1.05 / (luminance(label) + 0.05) < 4.5; ++i)
        label = label.darker(115);
    return label;
}

QPointF polar(double radius, double angle) {
    return {radius * std::sin(angle), -radius * std::cos(angle)};
}

double niceStep(double raw) {
    const double magnitude = std::pow(10.0, std::floor(std::log10(qMax(1.0, raw))));
    for (double factor : {1.0, 2.0, 2.5, 5.0, 10.0})
        if (factor * magnitude >= raw)
            return qMax(1.0, factor * magnitude);
    return 10 * magnitude;
}

// A feature's stretches, with parts that touch (including across the
// origin) merged into one; end may pass the length when it wraps.
struct Segment {
    double start, end;
};

QList<Segment> segmentsOf(const Feature &feature, int length) {
    QList<Segment> segments;
    for (const auto &range : feature.ranges) {
        if (!segments.isEmpty() && std::fmod(segments.last().end, length) == range.start &&
            segments.last().end - segments.last().start < length) {
            segments.last().end += range.end - range.start;
            continue;
        }
        double start = range.start;
        if (!segments.isEmpty() && range.start < std::fmod(segments.last().start, length))
            start += length; // keeps a join's parts in order around the circle
        segments << Segment{start, start + range.end - range.start};
    }
    return segments;
}

bool overlaps(const Segment &a, const Segment &b, int length, bool circular) {
    for (int shift : {-1, 0, 1}) {
        if (!circular && shift)
            continue;
        const double s = b.start + shift * length, e = b.end + shift * length;
        if (a.start < e && s < a.end)
            return true;
    }
    return false;
}

// Lane per feature: the longest take the backbone, the rest step aside
// when they would overlap.
QList<int> assignLanes(const Plasmid &plasmid, bool circular, int *laneCount) {
    const int length = plasmid.length();
    QList<int> order, lanes(plasmid.features.size(), -1);
    const QList<bool> shown = shownFeatures(plasmid);
    for (int i = 0; i < plasmid.features.size(); ++i)
        if (shown[i])
            order << i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        return plasmid.features[a].length() > plasmid.features[b].length();
    });
    QList<QList<Segment>> occupied;
    for (int index : order) {
        auto segments = segmentsOf(plasmid.features[index], length);
        if (!circular) {
            // A wrapped feature lies at both ends of the line.
            QList<Segment> pieces;
            for (const auto &s : segments) {
                if (s.end > length && s.start < length)
                    pieces << Segment{s.start, double(length)} << Segment{0, s.end - length};
                else if (s.start >= length)
                    pieces << Segment{s.start - length, s.end - length};
                else
                    pieces << s;
            }
            segments = pieces;
        }
        int lane = 0;
        for (;; ++lane) {
            if (lane == occupied.size())
                occupied.append(QList<Segment>());
            bool free = true;
            for (const auto &s : segments)
                for (const auto &o : occupied[lane])
                    free = free && !overlaps(s, o, length, circular);
            if (free)
                break;
        }
        occupied[lane] << segments;
        lanes[index] = lane;
    }
    *laneCount = qMax(1, int(occupied.size()));
    return lanes;
}

bool isPrimer(const Feature &feature) {
    return feature.type == "primer_bind";
}

// A feature's band around the circle, with an arrowhead at its 3' end. A
// primer is a thin band whose head is a single barb on the outer side, as
// primers are usually drawn, so a few short primers don't read as a pile of
// full arrowheads.
QPainterPath arcBand(double a1, double a2, double radius, int arrow, bool primer = false) {
    const double half = (primer ? PrimerBand : Band) / 2;
    const double minimum = (arrow ? (primer ? 12.0 : 8.0) : 3.0) / radius;
    if (a2 - a1 < minimum) {
        const double middle = (a1 + a2) / 2;
        a1 = middle - minimum / 2;
        a2 = middle + minimum / 2;
    }
    const double head = arrow ? qMin((primer ? 5.0 : 12.0) / radius, (a2 - a1) * (primer ? 0.4 : 0.6)) : 0;
    const double from = arrow < 0 ? a1 + head : a1, to = arrow > 0 ? a2 - head : a2;
    // A full head comes to a point on the middle of the band; a primer's
    // barb points from the outer edge back to the inner one.
    const double tip = primer ? radius - half : radius;
    const int steps = qMax(2, int(std::ceil((to - from) / 0.01)));
    QPolygonF polygon;
    if (arrow < 0) {
        polygon << polar(tip, a1);
        if (primer)
            polygon << polar(radius + half + 3, from);
    }
    for (int i = 0; i <= steps; ++i)
        polygon << polar(radius + half, from + (to - from) * i / steps);
    if (arrow > 0) {
        if (primer)
            polygon << polar(radius + half + 3, to);
        polygon << polar(tip, a2);
    }
    for (int i = steps; i >= 0; --i)
        polygon << polar(radius - half, from + (to - from) * i / steps);
    QPainterPath path;
    path.addPolygon(polygon);
    path.closeSubpath();
    return path;
}

QPainterPath lineBand(double x1, double x2, double y, int arrow, bool primer = false) {
    const double half = primer ? PrimerBand / 2 : Band / 2 + 1;
    const double minimum = arrow ? (primer ? 12 : 8) : 3;
    if (x2 - x1 < minimum) {
        const double middle = (x1 + x2) / 2;
        x1 = middle - minimum / 2;
        x2 = middle + minimum / 2;
    }
    const double head = arrow ? qMin(primer ? 5.0 : 10.0, (x2 - x1) * (primer ? 0.4 : 0.6)) : 0;
    QPolygonF polygon;
    if (primer && arrow > 0)
        polygon << QPointF(x1, y - half) << QPointF(x2 - head, y - half) << QPointF(x2 - head, y - half - 3)
                << QPointF(x2, y + half) << QPointF(x1, y + half);
    else if (primer && arrow < 0)
        polygon << QPointF(x1, y + half) << QPointF(x1 + head, y - half - 3) << QPointF(x1 + head, y - half)
                << QPointF(x2, y - half) << QPointF(x2, y + half);
    else if (arrow > 0)
        polygon << QPointF(x1, y - half) << QPointF(x2 - head, y - half) << QPointF(x2, y)
                << QPointF(x2 - head, y + half) << QPointF(x1, y + half);
    else if (arrow < 0)
        polygon << QPointF(x1, y) << QPointF(x1 + head, y - half) << QPointF(x2, y - half)
                << QPointF(x2, y + half) << QPointF(x1 + head, y + half);
    else
        polygon << QPointF(x1, y - half) << QPointF(x2, y - half) << QPointF(x2, y + half) << QPointF(x1, y + half);
    QPainterPath path;
    path.addPolygon(polygon);
    path.closeSubpath();
    return path;
}

struct PendingLabel {
    QString text;
    QFont font;
    QColor color;
    int feature;
    double angle;        // circular anchor
    double anchorRadius; // circular anchor
    QPointF anchor;      // linear anchor
    double width;
    int rank = 0;      // as labelRank, 1 for a site
    double weight = 0; // the feature's length, so longer ones win room
};

// Spreads labels along one axis so none overlap, keeping each as near its
// anchor as it can: overlapping runs merge and center on their anchors.
// Takes and returns label centers, in order.
QList<double> spread(const QList<double> &centers, const QList<double> &sizes, double gap) {
    struct Group {
        int first, count;
        double start, extent;
    };
    // Where each label's center sits from its group's start.
    auto offsetOf = [&](int first, int j) {
        double offset = 0;
        for (int k = first; k < first + j; ++k)
            offset += sizes[k] + gap;
        return offset + sizes[first + j] / 2;
    };
    QList<Group> groups;
    for (int i = 0; i < centers.size(); ++i) {
        groups << Group{i, 1, centers[i] - sizes[i] / 2, sizes[i]};
        while (groups.size() > 1) {
            Group &previous = groups[groups.size() - 2];
            const Group &last = groups.last();
            if (previous.start + previous.extent + gap <= last.start)
                break;
            const int count = previous.count + last.count;
            double sum = 0;
            for (int j = 0; j < count; ++j)
                sum += centers[previous.first + j] - offsetOf(previous.first, j);
            previous.count = count;
            previous.start = sum / count;
            previous.extent = offsetOf(previous.first, count - 1) + sizes[previous.first + count - 1] / 2;
            groups.removeLast();
        }
    }
    QList<double> result;
    for (const auto &group : groups)
        for (int j = 0; j < group.count; ++j)
            result << group.start + offsetOf(group.first, j);
    return result;
}

// Labels in the order they get room: named features, then sites, then
// features known only by their type, the longer before the shorter.
QList<int> labelOrder(const QList<int> &ranks, const QList<double> &sizes) {
    QList<int> order(ranks.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        return ranks[a] != ranks[b] ? ranks[a] < ranks[b] : sizes[a] > sizes[b];
    });
    return order;
}

int labelRank(const Feature &feature) {
    return feature.label() == feature.type ? 2 : 0;
}

// The text each feature is labeled with on the map, or nothing. A label
// that is only the feature's type names it when it is the one such
// feature, but a dozen "misc_binding" labels say nothing; and a label
// longer than a short phrase is cut, since the panel shows it whole.
QStringList mapLabels(const Plasmid &plasmid, const QFont &font) {
    const QList<bool> shown = shownFeatures(plasmid);
    QHash<QString, int> typeOnly;
    for (int i = 0; i < plasmid.features.size(); ++i)
        if (shown[i] && labelRank(plasmid.features[i]) == 2)
            ++typeOnly[plasmid.features[i].type];
    const QFontMetricsF metrics(font);
    QStringList labels;
    for (int i = 0; i < plasmid.features.size(); ++i) {
        const Feature &feature = plasmid.features[i];
        const bool repeated = labelRank(feature) == 2 && typeOnly.value(feature.type) > 1;
        labels << (repeated ? QString() : metrics.elidedText(feature.label(), Qt::ElideRight, 300));
    }
    return labels;
}

// One label per cut position, so enzymes that cut at the same base share it.
QList<std::pair<QString, int>> siteLabels(const QList<MapSite> &sites) {
    QList<std::pair<QString, int>> labels;
    QList<MapSite> sorted = sites;
    std::stable_sort(sorted.begin(), sorted.end(), [](const MapSite &a, const MapSite &b) { return a.position < b.position; });
    for (const auto &site : sorted) {
        if (!labels.isEmpty() && labels.last().second == site.position)
            labels.last().first += ", " + site.enzyme;
        else
            labels << std::pair{site.enzyme, site.position};
    }
    for (auto &label : labels)
        label.first = QStringLiteral("%1 (%2)").arg(label.first, QLocale().toString(label.second));
    return labels;
}

QString lengthText(int length) {
    return QCoreApplication::translate("MapLayout", "%1 bp").arg(QLocale().toString(length));
}

void layoutCircular(MapLayout &layout, const Plasmid &plasmid, const MapOptions &options) {
    const int length = plasmid.length();
    const double rotation = qDegreesToRadians(options.rotation);
    auto angleOf = [&](double position) { return 2 * M_PI * position / length + rotation; };
    int laneCount = 1;
    const QList<int> lanes = assignLanes(plasmid, true, &laneCount);
    layout.lanes = laneCount;
    layout.backbone = Backbone;
    layout.innerRadius = Backbone - (laneCount - 1) * LaneGap - Band / 2 - 8;

    QList<PendingLabel> pending;
    const QFont featureFont = font(15, true), siteFont = font(13);
    const QStringList texts = mapLabels(plasmid, featureFont);
    for (int i = 0; i < plasmid.features.size(); ++i) {
        const Feature &feature = plasmid.features[i];
        if (lanes[i] < 0)
            continue;
        const auto segments = segmentsOf(feature, length);
        const double radius = Backbone - lanes[i] * LaneGap;
        FeatureShape shape;
        shape.feature = i;
        shape.color = feature.color();
        shape.lane = lanes[i];
        for (int s = 0; s < segments.size(); ++s) {
            int arrow = 0;
            if (feature.strand > 0 && s == segments.size() - 1)
                arrow = 1;
            else if (feature.strand < 0 && s == 0)
                arrow = -1;
            shape.path.addPath(arcBand(angleOf(segments[s].start), angleOf(segments[s].end), radius, arrow,
                                       isPrimer(feature)));
        }
        layout.features << shape;
        const double middle = (segments.first().start + segments.last().end) / 2;
        const QString text = texts[i];
        if (text.isEmpty())
            continue;
        pending << PendingLabel{text, featureFont, labelColor(feature.color()), i, angleOf(middle),
                                radius + (isPrimer(feature) ? PrimerBand : Band) / 2, {},
                                QFontMetricsF(featureFont).horizontalAdvance(text), labelRank(feature),
                                double(feature.length())};
    }
    for (const auto &[text, position] : siteLabels(options.sites)) {
        const double angle = angleOf(position);
        layout.siteLines << QLineF(polar(Backbone - 4, angle), polar(Backbone + 18, angle));
        pending << PendingLabel{text, siteFont, QColor("#4b5058"), -1, angle, Backbone + 18, {},
                                QFontMetricsF(siteFont).horizontalAdvance(text), 1, 0};
    }

    // Labels go out to the side their anchor faces and spread vertically.
    const double spacing = QFontMetricsF(featureFont).height() + LabelGap;
    for (int side : {1, -1}) {
        QList<PendingLabel> group;
        for (const auto &label : pending) {
            const double a = std::fmod(std::fmod(label.angle, 2 * M_PI) + 2 * M_PI, 2 * M_PI);
            if ((a <= M_PI) == (side > 0))
                group << label;
        }
        // A side holds as many labels as stack in a little more than the
        // circle's height; the rest are left off rather than run off the page.
        const int room = int((2 * LabelRadius + 200) / spacing);
        if (group.size() > room) {
            QList<int> ranks;
            QList<double> weights;
            for (const auto &label : group) {
                ranks << label.rank;
                weights << label.weight;
            }
            const QList<int> order = labelOrder(ranks, weights);
            QList<PendingLabel> kept;
            for (int i = 0; i < room; ++i)
                kept << group[order[i]];
            group = kept;
        }
        std::stable_sort(group.begin(), group.end(), [](const PendingLabel &a, const PendingLabel &b) {
            return polar(LabelRadius, a.angle).y() < polar(LabelRadius, b.angle).y();
        });
        QList<double> desired, sizes;
        for (const auto &label : group) {
            desired << polar(LabelRadius, label.angle).y();
            sizes << spacing;
        }
        QList<double> centers = spread(desired, sizes, 0);
        // Keep the column on the page: crowds near the top or bottom of the
        // circle are pushed back inside, which keeps them apart since every
        // label is the same height.
        const double limit = (room * spacing) / 2;
        for (int i = 0; i < centers.size(); ++i)
            centers[i] = qMin(centers[i], limit - (centers.size() - 1 - i) * spacing - spacing / 2);
        for (int i = 0; i < centers.size(); ++i)
            centers[i] = qMax(centers[i], -limit + i * spacing + spacing / 2);
        for (int i = 0; i < group.size(); ++i) {
            const auto &label = group[i];
            const double y = centers[i];
            // Hug the circle, but never come back inside the label's own
            // elbow, so a label pushed far from its anchor does not send its
            // leader across its neighbors'.
            const QPointF elbow = polar(ElbowRadius, label.angle);
            const double x = std::max({14.0, std::sqrt(qMax(0.0, LabelRadius * LabelRadius - y * y)),
                                   std::abs(elbow.x()) + 8});
            LabelShape shape;
            shape.text = label.text;
            shape.font = label.font;
            shape.color = label.color;
            shape.feature = label.feature;
            shape.rect = side > 0 ? QRectF(x + 4, y - spacing / 2, label.width, spacing)
                                  : QRectF(-x - 4 - label.width, y - spacing / 2, label.width, spacing);
            shape.leader << polar(label.anchorRadius, label.angle) << elbow << QPointF(side * x, y);
            layout.labels << shape;
        }
    }

    // Ticks inside the innermost lane, labeled at round positions.
    const double step = niceStep(length / 12.0);
    const double minor = step / 5 >= 1 ? step / 5 : step;
    layout.tickFont = font(12);
    for (double p = 0; p < length; p += minor) {
        const bool major = std::fmod(p, step) < 0.5;
        const double a = angleOf(p);
        TickShape tick;
        tick.line = QLineF(polar(layout.innerRadius, a), polar(layout.innerRadius - (major ? 7 : 3), a));
        if (major && p > 0 && length - p > step / 3) {
            tick.text = QLocale().toString(int(p));
            tick.textCenter = polar(layout.innerRadius - 20, a);
        }
        layout.ticks << tick;
    }

    layout.title = plasmid.name;
    layout.subtitle = lengthText(length);
    layout.titleFont = font(30, true);
    // A long name shrinks to fit inside the ring.
    const double room = 2 * (layout.innerRadius - 36) * 0.9;
    while (layout.titleFont.pixelSize() > 14 && QFontMetricsF(layout.titleFont).horizontalAdvance(layout.title) > room)
        layout.titleFont.setPixelSize(layout.titleFont.pixelSize() - 1);
    layout.subtitleFont = font(18);
    layout.titleCenter = {0, -12};
    layout.subtitleCenter = {0, 22};
}

// Rows for labels that start at their anchor and hang off a straight
// leader: each takes the lowest row where it neither overlaps a label nor
// sits on a leader, and no leader runs through it, so leaders never cross
// text. Labels are placed in the order given, most important first, and
// one that finds no row under maxRows gets -1 and is left out.
QList<int> staircase(const QList<double> &anchors, const QList<double> &widths, const QList<int> &order,
                     int maxRows) {
    QList<int> rows(anchors.size(), -1);
    // Placed labels by row, so a label checks only the rows it passes.
    QList<QList<int>> byRow(maxRows);
    for (int index : order) {
        const double x = anchors[index], left = x - 2, right = x + widths[index] + 8;
        for (int row = 0; row < maxRows && rows[index] < 0; ++row) {
            bool free = true;
            for (int r = 0; r < maxRows && free; ++r)
                for (int other : byRow[r]) {
                    const double ox = anchors[other], oright = ox + widths[other] + 8;
                    // Text beside text, another leader through this text,
                    // or this leader through another label.
                    if ((r == row && ox - 2 < right && left < oright) || (r > row && ox >= left && ox <= right) ||
                        (r < row && x >= ox - 2 && x <= oright)) {
                        free = false;
                        break;
                    }
                }
            if (free) {
                rows[index] = row;
                byRow[row] << index;
            }
        }
    }
    return rows;
}

void layoutLinear(MapLayout &layout, const Plasmid &plasmid, const MapOptions &options) {
    const int length = plasmid.length();
    layout.left = 0;
    layout.right = LinearWidth;
    auto xOf = [&](double position) { return layout.left + (layout.right - layout.left) * position / length; };
    const QFont featureFont = font(15, true), siteFont = font(13);
    const QFontMetricsF featureMetrics(featureFont), siteMetrics(siteFont);

    layout.title = plasmid.name;
    layout.subtitle = lengthText(length);
    layout.titleFont = font(26, true);
    layout.subtitleFont = font(16);
    layout.titleCenter = {LinearWidth / 2, 0};
    layout.subtitleCenter = {LinearWidth / 2, 28};

    // Site labels stack in rows above the backbone.
    const auto sites = siteLabels(options.sites);
    QList<double> siteAnchors, siteWidths;
    for (const auto &[text, position] : sites) {
        siteAnchors << xOf(position);
        siteWidths << siteMetrics.horizontalAdvance(text);
    }
    // Right to left, so the leftmost site of a crowd keeps its label low.
    QList<int> siteOrder(sites.size());
    std::iota(siteOrder.begin(), siteOrder.end(), 0);
    std::reverse(siteOrder.begin(), siteOrder.end());
    const QList<int> siteRows = staircase(siteAnchors, siteWidths, siteOrder, MaxSiteRows);
    int siteRowCount = 0;
    for (int row : siteRows)
        siteRowCount = qMax(siteRowCount, row + 1);
    layout.axisY = 70 + siteRowCount * RowHeight + 22;
    for (int i = 0; i < sites.size(); ++i) {
        const double x = siteAnchors[i];
        layout.siteLines << QLineF(x, layout.axisY + 4, x, layout.axisY - 14);
        if (siteRows[i] < 0)
            continue;
        const QRectF rect(x + 3, layout.axisY - 32 - siteRows[i] * RowHeight - RowHeight / 2, siteWidths[i], RowHeight);
        LabelShape label{sites[i].first, rect, siteFont, QColor("#4b5058"), {}, -1};
        label.leader << QPointF(x, layout.axisY - 14) << QPointF(x, rect.center().y() + 5);
        layout.labels << label;
    }

    int laneCount = 1;
    const QList<int> lanes = assignLanes(plasmid, false, &laneCount);
    layout.lanes = laneCount;
    // Positions are ticked on the backbone itself, so lanes start below the
    // numbers.
    auto laneY = [&](int lane) { return layout.axisY + 46 + lane * 28; };
    layout.lanesBottom = laneY(laneCount - 1) + Band;

    QList<double> outsideAnchors, outsideWidths;
    QList<LabelShape> outside;
    QList<double> outsideTops;
    QList<int> outsideRanks;
    const QStringList texts = mapLabels(plasmid, featureFont);
    for (int i = 0; i < plasmid.features.size(); ++i) {
        const Feature &feature = plasmid.features[i];
        if (lanes[i] < 0)
            continue;
        FeatureShape shape;
        shape.feature = i;
        shape.color = feature.color();
        shape.lane = lanes[i];
        const double y = laneY(lanes[i]);
        const auto segments = segmentsOf(feature, length);
        QRectF widest;
        for (int s = 0; s < segments.size(); ++s) {
            const int arrow = feature.strand > 0 && s == segments.size() - 1 ? 1
                              : feature.strand < 0 && s == 0                 ? -1
                                                                             : 0;
            // A circle's wrapped feature shows at both ends of the line.
            QList<std::pair<Segment, int>> pieces;
            const Segment seg = segments[s];
            if (seg.start >= length)
                pieces << std::pair{Segment{seg.start - length, seg.end - length}, arrow};
            else if (seg.end > length)
                pieces << std::pair{Segment{seg.start, double(length)}, arrow < 0 ? arrow : 0}
                       << std::pair{Segment{0, seg.end - length}, arrow > 0 ? arrow : 0};
            else
                pieces << std::pair{seg, arrow};
            for (const auto &[piece, pieceArrow] : pieces) {
                const QPainterPath band = lineBand(xOf(piece.start), xOf(piece.end), y, pieceArrow, isPrimer(feature));
                shape.path.addPath(band);
                if (band.boundingRect().width() > widest.width())
                    widest = band.boundingRect();
            }
        }
        layout.features << shape;
        const QString text = texts[i];
        if (text.isEmpty())
            continue;
        const double width = featureMetrics.horizontalAdvance(text);
        const QColor color = feature.color();
        if (!isPrimer(feature) && width + 14 < widest.width()) {
            // Fits on the feature: white or dark text, whichever reads.
            const bool dark = color.lightnessF() > 0.62;
            layout.labels << LabelShape{text, QRectF(widest.center().x() - width / 2, y - RowHeight / 2, width, RowHeight),
                                        featureFont, dark ? QColor("#1d2024") : QColor("white"), {}, i};
        } else {
            outsideAnchors << widest.center().x();
            outsideWidths << width;
            outsideTops << widest.bottom();
            outsideRanks << labelRank(feature);
            outside << LabelShape{text, {}, featureFont, labelColor(color), {}, i};
        }
    }
    // Named features first, then the rest in the room left; each set right
    // to left, so a crowd steps down and away from its leaders.
    QList<int> order(outside.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int x, int y) {
        return outsideRanks[x] != outsideRanks[y] ? outsideRanks[x] < outsideRanks[y]
                                                  : outsideAnchors[x] > outsideAnchors[y];
    });
    const QList<int> rows = staircase(outsideAnchors, outsideWidths, order, MaxFeatureRows);
    for (int i = 0; i < outside.size(); ++i) {
        if (rows[i] < 0)
            continue;
        const double x = outsideAnchors[i];
        outside[i].rect = QRectF(x + 3, layout.lanesBottom + 12 + rows[i] * RowHeight, outsideWidths[i], RowHeight);
        outside[i].leader << QPointF(x, outsideTops[i]) << QPointF(x, outside[i].rect.center().y() - 5);
        layout.labels << outside[i];
    }

    const double rulerY = layout.axisY + 2;
    layout.tickFont = font(12);
    const double step = niceStep(length / 10.0);
    const double minor = step / 5 >= 1 ? step / 5 : step;
    for (double p = 0; p <= length; p += minor) {
        const bool major = std::fmod(p, step) < 0.5;
        TickShape tick;
        tick.line = QLineF(xOf(p), rulerY, xOf(p), rulerY + (major ? 7 : 3));
        if (major) {
            tick.text = QLocale().toString(qMax(1, int(p)));
            tick.textCenter = {xOf(p), rulerY + 20};
        }
        layout.ticks << tick;
    }
}

QRectF textRect(const QFont &f, const QString &text, const QPointF &center) {
    const QFontMetricsF metrics(f);
    const double width = metrics.horizontalAdvance(text);
    return QRectF(center.x() - width / 2, center.y() - metrics.height() / 2, width, metrics.height());
}

void translate(MapLayout &layout, const QPointF &offset) {
    layout.center += offset;
    layout.left += offset.x();
    layout.right += offset.x();
    layout.axisY += offset.y();
    layout.lanesBottom += offset.y();
    layout.titleCenter += offset;
    layout.subtitleCenter += offset;
    for (auto &shape : layout.features)
        shape.path.translate(offset);
    for (auto &line : layout.siteLines)
        line.translate(offset);
    for (auto &tick : layout.ticks) {
        tick.line.translate(offset);
        tick.textCenter += offset;
    }
    for (auto &label : layout.labels) {
        label.rect.translate(offset);
        label.leader.translate(offset);
    }
}
} // namespace

MapLayout layoutMap(const Plasmid &plasmid, const MapOptions &options) {
    MapLayout layout;
    layout.length = plasmid.length();
    layout.rotation = options.rotation;
    layout.linear = options.linear || !plasmid.circular;
    if (layout.length == 0) {
        layout.size = {1000, 1000};
        return layout;
    }
    if (layout.linear)
        layoutLinear(layout, plasmid, options);
    else
        layoutCircular(layout, plasmid, options);

    // The canvas is whatever the drawing covers, plus a margin; a circle
    // always keeps room for its labels so rotating does not resize it much.
    QRectF bounds = layout.linear ? QRectF(layout.left, -20, layout.right - layout.left, 40)
                                  : QRectF(-LabelRadius - 40, -LabelRadius - 20, 2 * LabelRadius + 80,
                                           2 * LabelRadius + 40);
    for (const auto &shape : layout.features)
        bounds |= shape.path.boundingRect();
    for (const auto &label : layout.labels)
        bounds |= label.rect;
    for (const auto &tick : layout.ticks)
        if (!tick.text.isEmpty())
            bounds |= textRect(layout.tickFont, tick.text, tick.textCenter);
    bounds |= textRect(layout.titleFont, layout.title, layout.titleCenter);
    const double margin = 28;
    translate(layout, QPointF(margin, margin) - bounds.topLeft());
    layout.size = bounds.size() + QSizeF(2 * margin, 2 * margin);
    return layout;
}

int MapLayout::featureAt(const QPointF &point) const {
    for (const auto &label : labels)
        if (label.feature >= 0 && label.rect.adjusted(-3, -2, 3, 2).contains(point))
            return label.feature;
    // Small features are hard to hit, so allow a few pixels around each.
    QPainterPathStroker stroker;
    stroker.setWidth(6);
    for (int i = features.size() - 1; i >= 0; --i)
        if (features[i].path.contains(point) || stroker.createStroke(features[i].path).contains(point))
            return features[i].feature;
    return -1;
}

int MapLayout::positionAt(const QPointF &point) const {
    if (length <= 0)
        return -1;
    if (linear) {
        if (point.x() < left - 4 || point.x() > right + 4 || point.y() < axisY - 24 || point.y() > lanesBottom + 6)
            return -1;
        return qBound(0, int((point.x() - left) / (right - left) * length), length - 1);
    }
    const QPointF v = point - center;
    const double radius = std::hypot(v.x(), v.y());
    if (radius < innerRadius - 12 || radius > backbone + 26)
        return -1;
    double angle = std::atan2(v.x(), -v.y()) - qDegreesToRadians(rotation);
    angle = std::fmod(std::fmod(angle, 2 * M_PI) + 2 * M_PI, 2 * M_PI);
    return qBound(0, int(angle / (2 * M_PI) * length), length - 1);
}

QLineF MapLayout::markerAt(double position, double extent) const {
    if (linear) {
        const double x = left + (right - left) * position / length;
        return QLineF(x, axisY - extent, x, axisY + extent);
    }
    const double angle = 2 * M_PI * position / length + qDegreesToRadians(rotation);
    return QLineF(center + polar(backbone - extent, angle), center + polar(backbone + extent, angle));
}

void paintMap(QPainter *painter, const MapLayout &layout, const Plasmid &plasmid, const MapOptions &options) {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setRenderHint(QPainter::TextAntialiasing);
    painter->fillRect(QRectF(QPointF(0, 0), layout.size), Qt::white);
    if (layout.length == 0) {
        painter->restore();
        return;
    }
    const QColor ink("#1d2024"), muted("#6b7079"), rule("#9aa0a8");

    // Backbone.
    painter->setBrush(Qt::NoBrush);
    if (layout.linear) {
        painter->setPen(QPen(ink, 2.5, Qt::SolidLine, Qt::FlatCap));
        painter->drawLine(QLineF(layout.left, layout.axisY, layout.right, layout.axisY));
    } else {
        painter->setPen(QPen(ink, 2.5));
        painter->drawEllipse(layout.center, layout.backbone, layout.backbone);
        painter->setPen(QPen(rule, 1));
        painter->drawEllipse(layout.center, layout.innerRadius, layout.innerRadius);
    }

    // Ticks.
    painter->setFont(layout.tickFont);
    for (const auto &tick : layout.ticks) {
        painter->setPen(QPen(rule, 1));
        painter->drawLine(tick.line);
        if (!tick.text.isEmpty()) {
            painter->setPen(muted);
            painter->drawText(textRect(layout.tickFont, tick.text, tick.textCenter), Qt::AlignCenter, tick.text);
        }
    }

    // Sites.
    painter->setPen(QPen(QColor("#5c626b"), 1.2));
    for (const auto &line : layout.siteLines)
        painter->drawLine(line);

    // Features.
    for (const auto &shape : layout.features) {
        const bool hovered = options.interactive && shape.feature == options.hovered && shape.feature != options.selected;
        painter->setPen(QPen(shape.color.darker(125), 1));
        painter->setBrush(hovered ? shape.color.lighter(115) : shape.color);
        painter->drawPath(shape.path);
        if (hovered) {
            painter->setBrush(Qt::NoBrush);
            painter->setPen(QPen(options.accent, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->drawPath(shape.path);
        }
    }
    if (options.interactive)
        for (const auto &shape : layout.features)
            if (shape.feature == options.selected) {
                painter->setBrush(Qt::NoBrush);
                painter->setPen(QPen(ink, 5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter->drawPath(shape.path);
                painter->setPen(QPen(options.accent, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter->drawPath(shape.path);
            }

    // Labels and their leaders.
    for (const auto &label : layout.labels) {
        if (!label.leader.isEmpty()) {
            painter->setPen(QPen(rule, 0.9));
            painter->setBrush(Qt::NoBrush);
            painter->drawPolyline(label.leader);
        }
        const bool selected = options.interactive && label.feature >= 0 && label.feature == options.selected;
        if (selected) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(options.accent);
            painter->drawRoundedRect(label.rect.adjusted(-4, -1, 4, 1), 3, 3);
        }
        painter->setFont(label.font);
        painter->setPen(selected ? ink : label.color);
        painter->drawText(label.rect, Qt::AlignVCenter | Qt::AlignLeft, label.text);
    }

    // Title.
    painter->setPen(ink);
    painter->setFont(layout.titleFont);
    painter->drawText(textRect(layout.titleFont, layout.title, layout.titleCenter), Qt::AlignCenter, layout.title);
    painter->setPen(muted);
    painter->setFont(layout.subtitleFont);
    painter->drawText(textRect(layout.subtitleFont, layout.subtitle, layout.subtitleCenter), Qt::AlignCenter,
                      layout.subtitle);

    // Screen-only marks: search hits and the cursor.
    if (options.interactive) {
        for (const auto &hit : options.hits) {
            const QLineF line = layout.markerAt(hit.start + hit.length / 2.0, 20);
            painter->setPen(QPen(ink, 6, Qt::SolidLine, Qt::RoundCap));
            painter->drawLine(line);
            painter->setPen(QPen(options.accent, 4, Qt::SolidLine, Qt::RoundCap));
            painter->drawLine(line);
        }
        if (options.cursor >= 0 && options.cursor < plasmid.length()) {
            // A thin needle across the backbone, outlined so a light accent
            // still shows on white.
            const QLineF line = layout.markerAt(options.cursor + 0.5, 12);
            painter->setPen(QPen(ink, 3, Qt::SolidLine, Qt::RoundCap));
            painter->drawLine(line);
            painter->setPen(QPen(options.accent, 1.5, Qt::SolidLine, Qt::RoundCap));
            painter->drawLine(line);
        }
    }
    painter->restore();
}

QByteArray renderSvg(const Plasmid &plasmid, const MapOptions &options) {
    MapOptions exported = options;
    exported.interactive = false;
    const MapLayout layout = layoutMap(plasmid, exported);
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    QSvgGenerator generator;
    generator.setOutputDevice(&buffer);
    generator.setSize(layout.size.toSize());
    generator.setViewBox(QRectF(QPointF(0, 0), layout.size));
    generator.setResolution(96);
    generator.setTitle(plasmid.name);
    generator.setDescription(QStringLiteral("%1, %2 bp").arg(plasmid.name).arg(plasmid.length()));
    QPainter painter(&generator);
    paintMap(&painter, layout, plasmid, exported);
    painter.end();
    return buffer.data();
}

QImage renderPng(const Plasmid &plasmid, const MapOptions &options, int width) {
    MapOptions exported = options;
    exported.interactive = false;
    const MapLayout layout = layoutMap(plasmid, exported);
    const double scale = width / layout.size.width();
    QImage image(QSize(width, int(std::ceil(layout.size.height() * scale))), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.scale(scale, scale);
    paintMap(&painter, layout, plasmid, exported);
    painter.end();
    return image;
}

bool exportMap(const Plasmid &plasmid, const MapOptions &options, const QString &path, int pngWidth,
               QString *error) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix != "svg" && suffix != "png") {
        if (error)
            *error = QStringLiteral("Export to a file ending in .svg or .png");
        return false;
    }
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    bool written;
    if (suffix == "svg") {
        const QByteArray svg = renderSvg(plasmid, options);
        written = file.write(svg) == svg.size();
    } else {
        written = renderPng(plasmid, options, pngWidth).save(&file, "PNG");
    }
    if (!written || !file.commit()) {
        if (error)
            *error = file.errorString().isEmpty() ? QStringLiteral("Could not write the image") : file.errorString();
        return false;
    }
    return true;
}
