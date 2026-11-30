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
    Q_PROPERTY(QColor foreground READ foreground WRITE setForeground NOTIFY accentChanged)
    Q_PROPERTY(QColor muted READ muted WRITE setMuted NOTIFY accentChanged)
    Q_PROPERTY(QColor panel READ panel WRITE setPanel NOTIFY accentChanged)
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
    QColor foreground() const { return m_foreground; }
    void setForeground(const QColor &color);
    QColor muted() const { return m_muted; }
    void setMuted(const QColor &color);
    QColor panel() const { return m_panel; }
    void setPanel(const QColor &color);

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
    QColor m_foreground = QColor("#e8e9eb");
    QColor m_muted = QColor("#8b919a");
    QColor m_panel = QColor("#121215");
};
