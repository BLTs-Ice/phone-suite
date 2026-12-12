#include "previewitem.h"

#include <QPainter>

PreviewItem::PreviewItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setFillColor(Qt::black);
    connect(this, &QQuickItem::widthChanged, this, &PreviewItem::place);
    connect(this, &QQuickItem::heightChanged, this, &PreviewItem::place);
}

void PreviewItem::setSource(Backend *source) {
    if (source == m_source)
        return;
    if (m_source)
        disconnect(m_source, nullptr, this, nullptr);
    m_source = source;
    if (m_source)
        connect(m_source, &Backend::preview, this, &PreviewItem::show);
    emit sourceChanged();
}

void PreviewItem::setInset(qreal inset) {
    if (qFuzzyCompare(inset + 1, m_inset + 1))
        return;
    m_inset = inset;
    emit insetChanged();
    place();
    update();
}

void PreviewItem::setUnder(qreal under) {
    if (qFuzzyCompare(under + 1, m_under + 1))
        return;
    m_under = under;
    emit insetChanged();
    place();
    update();
}

void PreviewItem::setInsetEdge(int edge) {
    if (edge == m_insetEdge)
        return;
    m_insetEdge = edge;
    emit insetChanged();
    place();
    update();
}

void PreviewItem::show(const QImage &image) {
    const bool resized = image.size() != m_image.size();
    m_image = image;
    // The blur changes slowly, so every few pictures is often enough.
    if (resized || m_shown++ % 4 == 0)
        m_backdrop = image.scaled(QSize(24, 24), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (resized)
        place();
    update();
}

void PreviewItem::place() {
    QRectF rect;
    if (!m_image.isNull() && width() > 0 && height() > 0) {
        // The viewfinder is the item and what lies above it, out of sight.
        const QRectF item(0, 0, width(), height());
        const QRectF all(0, -m_under, width(), height() + m_under);
        const QSizeF fitted = QSizeF(m_image.size()).scaled(all.size(), Qt::KeepAspectRatio);
        // What the controls leave clear; the picture is centred there when
        // it fits, in the item when it fits that, and else over all of the
        // viewfinder, its top out of sight.
        QRectF clear = item;
        switch (m_insetEdge) {
        case Qt::LeftEdge: clear.setLeft(m_inset); break;
        case Qt::RightEdge: clear.setRight(width() - m_inset); break;
        case Qt::TopEdge: clear.setTop(m_inset); break;
        default: clear.setBottom(height() - m_inset); break;
        }
        const auto holds = [&fitted](const QRectF &room) {
            return fitted.width() <= room.width() + 0.5 && fitted.height() <= room.height() + 0.5;
        };
        const QRectF room = holds(clear) ? clear : holds(item) ? item : all;
        rect = QRectF(QPointF(room.x() + (room.width() - fitted.width()) / 2,
                              room.y() + (room.height() - fitted.height()) / 2), fitted);
    }
    if (rect != m_pictureRect) {
        m_pictureRect = rect;
        emit pictureRectChanged();
    }
}

void PreviewItem::paint(QPainter *painter) {
    const QRectF whole(0, 0, width(), height());
    if (!m_backdrop.isNull() && !m_pictureRect.contains(whole)) {
        // Around the picture, the picture again: filling the item, blurred
        // and dimmed, so there are no black bars whatever its shape. Only
        // the strips beside the picture are drawn.
        const QSizeF part = whole.size().scaled(QSizeF(m_backdrop.size()), Qt::KeepAspectRatio);
        const QRectF from(QPointF((m_backdrop.width() - part.width()) / 2, (m_backdrop.height() - part.height()) / 2),
                          part);
        painter->save();
        painter->setClipRegion(QRegion(whole.toAlignedRect()) - QRegion(m_pictureRect.toRect()));
        painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter->drawImage(whole, m_backdrop, from);
        painter->fillRect(whole, QColor(0, 0, 0, 120));
        painter->restore();
    }
    if (!m_image.isNull()) {
        // Nearest-neighbour scaling: smooth scaling of thirty pictures a
        // second is more than a phone's processor should spend on a preview.
        painter->setRenderHint(QPainter::SmoothPixmapTransform, false);
        painter->drawImage(m_pictureRect, m_image);
    }
    // Only now may the camera send the next picture, so pictures never queue
    // up behind a window that draws slower than the camera delivers.
    if (m_source)
        m_source->previewShown();
}
