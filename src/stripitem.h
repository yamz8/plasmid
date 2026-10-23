#pragma once

#include <QPointer>
#include <QQuickPaintedItem>

#include "backend.h"

// Both strands around the cursor, with positions, features and search hits.
class StripItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Backend *document READ backend WRITE setBackend NOTIFY backendChanged)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY accentChanged)
    Q_PROPERTY(QColor accentForeground READ accentForeground WRITE setAccentForeground NOTIFY accentChanged)
    // Tall enough for the strands and every feature lane it draws.
    Q_PROPERTY(int preferredHeight READ preferredHeight CONSTANT)

public:
    explicit StripItem(QQuickItem *parent = nullptr);

    Backend *backend() const { return m_backend; }
    void setBackend(Backend *backend);
    QColor accent() const { return m_accent; }
    void setAccent(const QColor &color);
    QColor accentForeground() const { return m_accentForeground; }
    void setAccentForeground(const QColor &color);

    int preferredHeight() const;

    void paint(QPainter *painter) override;

signals:
    void backendChanged();
    void accentChanged();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    // The first base shown and how many fit.
    int firstBase() const;
    int visibleBases() const;
    double charWidth() const;

    QPointer<Backend> m_backend;
    QColor m_accent = QColor("#FFD60A");
    QColor m_accentForeground = Qt::black;
};
