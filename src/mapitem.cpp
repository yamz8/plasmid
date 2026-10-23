#include "mapitem.h"

#include <QCursor>
#include <QPainter>

#include "backend.h"

MapItem::MapItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAcceptHoverEvents(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setAntialiasing(true);
}

void MapItem::setBackend(Backend *backend) {
    if (m_backend == backend)
        return;
    if (m_backend)
        disconnect(m_backend, nullptr, this, nullptr);
    m_backend = backend;
    if (m_backend)
        connect(m_backend, &Backend::mapChanged, this, &MapItem::relayout);
    relayout();
    emit backendChanged();
}

void MapItem::setAccent(const QColor &accent) {
    if (m_accent == accent)
        return;
    m_accent = accent;
    update();
    emit accentChanged();
}

void MapItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) {
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    relayout();
}

void MapItem::relayout() {
    if (!m_backend || !m_backend->hasSequence()) {
        m_layout = MapLayout();
        update();
        return;
    }
    m_layout = layoutMap(m_backend->plasmid(), m_backend->mapOptions());
    // Fit the canvas, scaled as a whole, so the labels keep the exported
    // proportions at any window size.
    const QSizeF size = m_layout.size;
    m_scale = qMin(width() / size.width(), height() / size.height());
    m_offset = QPointF((width() - size.width() * m_scale) / 2, (height() - size.height() * m_scale) / 2);
    if (m_hovered >= m_backend->plasmid().features.size())
        m_hovered = -1;
    update();
}

QPointF MapItem::toCanvas(const QPointF &point) const {
    return (point - m_offset) / m_scale;
}

void MapItem::paint(QPainter *painter) {
    if (!m_backend || !m_backend->hasSequence() || m_scale <= 0)
        return;
    MapOptions options = m_backend->mapOptions();
    options.interactive = true;
    options.hovered = m_hovered;
    options.accent = m_accent;
    painter->translate(m_offset);
    painter->scale(m_scale, m_scale);
    paintMap(painter, m_layout, m_backend->plasmid(), options);
}

void MapItem::track(const QPointF &point) {
    const QPointF canvas = toCanvas(point);
    const int hovered = m_backend && m_backend->hasSequence() ? m_layout.featureAt(canvas) : -1;
    const int position = m_backend && m_backend->hasSequence() ? m_layout.positionAt(canvas) : -1;
    if (hovered != m_hovered) {
        m_hovered = hovered;
        setCursor(QCursor(hovered >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor));
        update();
        emit hoveredChanged();
    }
    if (position != m_pointerPosition) {
        m_pointerPosition = position;
        emit pointerPositionChanged();
    }
}

void MapItem::hoverMoveEvent(QHoverEvent *event) {
    track(event->position());
}

void MapItem::hoverLeaveEvent(QHoverEvent *) {
    if (m_hovered != -1) {
        m_hovered = -1;
        update();
        emit hoveredChanged();
    }
    if (m_pointerPosition != -1) {
        m_pointerPosition = -1;
        emit pointerPositionChanged();
    }
}

void MapItem::mousePressEvent(QMouseEvent *event) {
    if (!m_backend || !m_backend->hasSequence())
        return;
    track(event->position());
    // A click on a feature selects it; on the backbone it moves the cursor.
    if (m_hovered >= 0) {
        m_backend->select(m_hovered);
    } else {
        m_backend->select(-1);
        if (m_pointerPosition >= 0)
            m_backend->setCursor(m_pointerPosition);
    }
    event->accept();
}

void MapItem::mouseDoubleClickEvent(QMouseEvent *event) {
    track(event->position());
    if (m_hovered >= 0)
        emit activated(m_hovered);
    event->accept();
}

void MapItem::wheelEvent(QWheelEvent *event) {
    if (!m_backend || m_backend->linear()) {
        event->ignore();
        return;
    }
    m_backend->rotate(-event->angleDelta().y() / 120.0 * 5);
    event->accept();
}
