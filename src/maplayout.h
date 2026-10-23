#pragma once

#include <QColor>
#include <QFont>
#include <QList>
#include <QPainterPath>
#include <QRectF>
#include <QString>

#include "plasmid.h"

class QPainter;

struct MapSite {
    QString enzyme;
    int position = 0; // as Cut::position
};

struct MapOptions {
    bool linear = false;
    double rotation = 0; // degrees clockwise
    QList<MapSite> sites;
    // Everything below is drawn on screen only, never into an export.
    bool interactive = false;
    int selected = -1;
    int hovered = -1;
    int cursor = -1; // 0-based base under the cursor
    QList<Match> hits;
    QColor accent = QColor("#FFD60A");
};

struct LabelShape {
    QString text;
    QRectF rect;
    QFont font;
    QColor color;
    QPolygonF leader; // empty when the label sits on its feature
    int feature = -1; // -1 for a site label
};

struct FeatureShape {
    int feature = -1;
    QPainterPath path;
    QColor color;
    int lane = 0;
};

struct TickShape {
    QLineF line;
    QString text;
    QPointF textCenter;
};

// Everything the map draws, in canvas coordinates, so the screen, the SVG
// and the PNG paint one layout and clicks hit what was drawn.
struct MapLayout {
    QSizeF size;
    bool linear = false;
    int length = 0;
    double rotation = 0;
    // Circular geometry.
    QPointF center;
    double backbone = 0;
    double innerRadius = 0;
    // Linear geometry.
    double left = 0, right = 0, axisY = 0, lanesBottom = 0;
    int lanes = 1;

    QString title, subtitle;
    QFont titleFont, subtitleFont, tickFont;
    QPointF titleCenter, subtitleCenter;
    QList<FeatureShape> features;
    QList<QLineF> siteLines;
    QList<TickShape> ticks;
    QList<LabelShape> labels;

    int featureAt(const QPointF &point) const;
    // The 0-based base at a point near the backbone, or -1.
    int positionAt(const QPointF &point) const;
    // Point on the backbone for a base, for drawing the cursor and hits.
    QLineF markerAt(double position, double extent) const;
};

MapLayout layoutMap(const Plasmid &plasmid, const MapOptions &options);
void paintMap(QPainter *painter, const MapLayout &layout, const Plasmid &plasmid, const MapOptions &options);

QByteArray renderSvg(const Plasmid &plasmid, const MapOptions &options);
QImage renderPng(const Plasmid &plasmid, const MapOptions &options, int width);
// Picks SVG or PNG by the file's suffix and writes atomically.
bool exportMap(const Plasmid &plasmid, const MapOptions &options, const QString &path, int pngWidth,
               QString *error);
