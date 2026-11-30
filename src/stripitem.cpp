#include "stripitem.h"

#include <QFontMetricsF>
#include <QLocale>
#include <QPainter>

#include "backend.h"

namespace {
constexpr double Margin = 34; // room for the 5' and 3' marks
constexpr double RulerY = 4, TopY = 24, BottomY = 46, FeaturesY = 72, LaneHeight = 16;
constexpr int MaxLanes = 3;

QFont sequenceFont() {
    QFont font("monospace");
    font.setStyleHint(QFont::TypeWriter);
    font.setPixelSize(15);
    return font;
}
} // namespace

StripItem::StripItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAcceptedMouseButtons(Qt::LeftButton);
    setAntialiasing(true);
}

void StripItem::setBackend(Backend *backend) {
    if (m_backend == backend)
        return;
    if (m_backend)
        disconnect(m_backend, nullptr, this, nullptr);
    m_backend = backend;
    if (m_backend)
        connect(m_backend, &Backend::mapChanged, this, [this] { update(); });
    update();
    emit backendChanged();
}

void StripItem::setAccent(const QColor &color) {
    m_accent = color;
    update();
    emit accentChanged();
}

void StripItem::setAccentForeground(const QColor &color) {
    m_accentForeground = color;
    update();
    emit accentChanged();
}

void StripItem::setForeground(const QColor &color) {
    m_foreground = color;
    update();
    emit accentChanged();
}

void StripItem::setMuted(const QColor &color) {
    m_muted = color;
    update();
    emit accentChanged();
}

void StripItem::setPanel(const QColor &color) {
    m_panel = color;
    update();
    emit accentChanged();
}

int StripItem::preferredHeight() const {
    return int(FeaturesY + MaxLanes * LaneHeight + 6);
}

double StripItem::charWidth() const {
    return QFontMetricsF(sequenceFont()).horizontalAdvance('A');
}

int StripItem::visibleBases() const {
    const int fit = int((width() - 2 * Margin) / charWidth());
    return m_backend ? qMax(1, qMin(fit, m_backend->length())) : 0;
}

int StripItem::firstBase() const {
    const int length = m_backend->length(), count = visibleBases();
    const int first = m_backend->cursor() - count / 2;
    if (m_backend->circular())
        return ((first % length) + length) % length;
    return qBound(0, first, qMax(0, length - count));
}

void StripItem::paint(QPainter *painter) {
    if (!m_backend || !m_backend->hasSequence())
        return;
    const Plasmid &plasmid = m_backend->plasmid();
    const QByteArray &sequence = plasmid.sequence;
    const int length = sequence.size(), count = visibleBases(), first = firstBase();
    const double cw = charWidth();
    const QFont font = sequenceFont();
    const QFontMetricsF metrics(font);
    // Center the run of bases in the strip.
    const double left = (width() - count * cw) / 2;
    auto baseAt = [&](int i) { return (first + i) % length; };
    // Offset of a sequence position within the visible window, or -1.
    auto slotOf = [&](int position) {
        const int offset = ((position - first) % length + length) % length;
        return offset < count ? offset : -1;
    };

    painter->setRenderHint(QPainter::Antialiasing);
    QFont small = font;
    small.setPixelSize(11);

    // Search hits, on the strand they were found on.
    for (int h = 0; h < m_backend->hits().size(); ++h) {
        const Match &hit = m_backend->hits()[h];
        const bool current = h == m_backend->currentHit();
        for (int k = 0; k < hit.length; ++k) {
            const int slot = slotOf(hit.start + k);
            if (slot < 0)
                continue;
            QColor color = m_accent;
            color.setAlphaF(current ? 1.0 : 0.45);
            painter->fillRect(QRectF(left + slot * cw, hit.strand > 0 ? TopY : BottomY, cw, 20), color);
        }
    }

    // Ruler: every tenth base, by its 1-based position.
    painter->setFont(small);
    painter->setPen(m_muted);
    for (int i = 0; i < count; ++i) {
        const int position = baseAt(i) + 1;
        if (position % 10 == 0 || position == 1) {
            const QString text = QLocale().toString(position);
            const double x = left + i * cw + cw / 2;
            painter->drawLine(QPointF(x, RulerY + 14), QPointF(x, RulerY + 18));
            painter->drawText(QRectF(x - 40, RulerY, 80, 14), Qt::AlignCenter, text);
        }
    }

    // Both strands.
    painter->setFont(font);
    QList<bool> inHit(count, false), inCurrentHit(count, false);
    for (int h = 0; h < m_backend->hits().size(); ++h) {
        const Match &hit = m_backend->hits()[h];
        for (int k = 0; k < hit.length; ++k) {
            const int slot = slotOf(hit.start + k);
            if (slot >= 0) {
                inHit[slot] = true;
                inCurrentHit[slot] = inCurrentHit[slot] || h == m_backend->currentHit();
            }
        }
    }
    const QByteArray complement = reverseComplement(sequence);
    for (int i = 0; i < count; ++i) {
        const int index = baseAt(i);
        const double x = left + i * cw;
        painter->setPen(inCurrentHit[i] ? m_accentForeground : m_foreground);
        painter->drawText(QRectF(x, TopY, cw, 20), Qt::AlignCenter, QString(QChar(sequence[index])));
        painter->setPen(inCurrentHit[i] ? m_accentForeground : m_muted);
        painter->drawText(QRectF(x, BottomY, cw, 20), Qt::AlignCenter,
                          QString(QChar(complement[length - 1 - index])));
    }
    painter->setPen(m_muted);
    painter->drawText(QRectF(0, TopY, left - 4, 20), Qt::AlignRight | Qt::AlignVCenter, "5'");
    painter->drawText(QRectF(0, BottomY, left - 4, 20), Qt::AlignRight | Qt::AlignVCenter, "3'");
    painter->drawText(QRectF(left + count * cw + 4, TopY, 30, 20), Qt::AlignLeft | Qt::AlignVCenter, "3'");
    painter->drawText(QRectF(left + count * cw + 4, BottomY, 30, 20), Qt::AlignLeft | Qt::AlignVCenter, "5'");

    // The cursor's base.
    const int cursorSlot = slotOf(m_backend->cursor());
    if (cursorSlot >= 0) {
        painter->setPen(QPen(m_accent, 2));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(QRectF(left + cursorSlot * cw, TopY - 1, cw, BottomY - TopY + 22), 2, 2);
    }

    // Features under the bases, in lanes.
    QList<QList<std::pair<int, int>>> lanes;
    int hidden = 0;
    painter->setFont(small);
    const QList<bool> shown = shownFeatures(plasmid);
    for (int f = 0; f < plasmid.features.size(); ++f) {
        const Feature &feature = plasmid.features[f];
        if (!shown[f])
            continue;
        int lo = count, hi = -1;
        for (int i = 0; i < count; ++i) {
            const int index = baseAt(i);
            for (const auto &range : feature.ranges)
                if (index >= range.start && index < range.end) {
                    lo = qMin(lo, i);
                    hi = qMax(hi, i);
                }
        }
        if (hi < 0)
            continue;
        int lane = 0;
        for (; lane < lanes.size(); ++lane) {
            bool free = true;
            for (const auto &[a, b] : lanes[lane])
                free = free && (hi < a || lo > b);
            if (free)
                break;
        }
        if (lane >= MaxLanes) {
            ++hidden;
            continue;
        }
        if (lane == lanes.size())
            lanes.append(QList<std::pair<int, int>>());
        lanes[lane] << std::pair{lo, hi};
        const QRectF bar(left + lo * cw, FeaturesY + lane * LaneHeight, (hi - lo + 1) * cw, 5);
        QColor color = feature.color();
        painter->setPen(Qt::NoPen);
        painter->setBrush(color);
        painter->drawRoundedRect(bar, 2, 2);
        if (f == m_backend->selected()) {
            painter->setPen(QPen(m_accent, 2));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(bar.adjusted(-1, -1, 1, 1), 2, 2);
        }
        painter->setPen(color.lighter(140));
        const QString label = QStringLiteral("%1 %2").arg(feature.strand < 0 ? "◀" : feature.strand > 0 ? "▶" : "",
                                                         feature.label());
        painter->drawText(QRectF(bar.left(), bar.bottom(), qMax(bar.width(), 200.0), 11),
                          Qt::AlignLeft | Qt::AlignVCenter, label.trimmed());
    }
    if (hidden > 0) {
        // More features overlap here than there are lanes; say so rather
        // than dropping them silently.
        const QString more = tr("+%n more", "", hidden);
        const QFontMetricsF smallMetrics(small);
        const QRectF rect(width() - Margin - smallMetrics.horizontalAdvance(more) - 8,
                          FeaturesY + (MaxLanes - 1) * LaneHeight + 3, smallMetrics.horizontalAdvance(more) + 8, 13);
        painter->setPen(Qt::NoPen);
        painter->setBrush(m_panel);
        painter->drawRect(rect);
        painter->setPen(m_muted);
        painter->drawText(rect, Qt::AlignRight | Qt::AlignVCenter, more);
    }
}

void StripItem::mousePressEvent(QMouseEvent *event) {
    if (!m_backend || !m_backend->hasSequence())
        return;
    const double cw = charWidth();
    const int count = visibleBases();
    const double left = (width() - count * cw) / 2;
    const int slot = int((event->position().x() - left) / cw);
    if (slot >= 0 && slot < count)
        m_backend->setCursor(firstBase() + slot);
    event->accept();
}

void StripItem::wheelEvent(QWheelEvent *event) {
    if (!m_backend)
        return;
    const QPoint delta = event->angleDelta();
    const int steps = (qAbs(delta.x()) > qAbs(delta.y()) ? delta.x() : delta.y()) / 120;
    m_backend->moveCursor(-steps * 10);
    event->accept();
}
