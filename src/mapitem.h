#pragma once

#include <QPointer>
#include <QQuickPaintedItem>

#include "maplayout.h"

#include "backend.h"

// The map on screen: the export's own layout and painter, scaled to fit,
// with hover, selection and the cursor drawn over it.
class MapItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Backend *document READ backend WRITE setBackend NOTIFY backendChanged)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY accentChanged)
    Q_PROPERTY(int hovered READ hovered NOTIFY hoveredChanged)
    // The base under the pointer, or -1 when it is off the map.
    Q_PROPERTY(int pointerPosition READ pointerPosition NOTIFY pointerPositionChanged)

public:
    explicit MapItem(QQuickItem *parent = nullptr);

    Backend *backend() const { return m_backend; }
    void setBackend(Backend *backend);
    QColor accent() const { return m_accent; }
    void setAccent(const QColor &accent);
    int hovered() const { return m_hovered; }
    int pointerPosition() const { return m_pointerPosition; }

    void paint(QPainter *painter) override;

signals:
    void backendChanged();
    void accentChanged();
    void hoveredChanged();
    void pointerPositionChanged();
    void activated(int feature);

protected:
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    void relayout();
    QPointF toCanvas(const QPointF &point) const;
    void track(const QPointF &point);

    QPointer<Backend> m_backend;
    QColor m_accent = QColor("#FFD60A");
    MapLayout m_layout;
    double m_scale = 1;
    QPointF m_offset;
    int m_hovered = -1;
    int m_pointerPosition = -1;
};
