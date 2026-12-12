#pragma once

#include <QImage>
#include <QPointer>
#include <QQuickPaintedItem>

#include "backend.h"

// Draws the camera's picture, fitted into the item. Painted rather than
// handed to the GPU, because the phones this runs on draw in software, where
// a painted picture costs a fraction of a video surface.
class PreviewItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Backend *source READ source WRITE setSource NOTIFY sourceChanged)
    // Where the picture lies within the item, for placing things on it.
    Q_PROPERTY(QRectF pictureRect READ pictureRect NOTIFY pictureRectChanged)
    // How much of the item the controls lie over, and along which of its
    // edges (a Qt::Edge). A picture that fits beside them is placed there;
    // a larger one runs on beneath them.
    Q_PROPERTY(qreal inset READ inset WRITE setInset NOTIFY insetChanged)
    Q_PROPERTY(int insetEdge READ insetEdge WRITE setInsetEdge NOTIFY insetChanged)
    // How far the viewfinder reaches above the item, out of sight: the
    // picture is laid out as if the item began that much higher.
    Q_PROPERTY(qreal under READ under WRITE setUnder NOTIFY insetChanged)

public:
    explicit PreviewItem(QQuickItem *parent = nullptr);

    Backend *source() const { return m_source; }
    void setSource(Backend *source);
    QRectF pictureRect() const { return m_pictureRect; }
    qreal inset() const { return m_inset; }
    void setInset(qreal inset);
    int insetEdge() const { return m_insetEdge; }
    void setInsetEdge(int edge);
    qreal under() const { return m_under; }
    void setUnder(qreal under);

    void paint(QPainter *painter) override;

signals:
    void sourceChanged();
    void pictureRectChanged();
    void insetChanged();

private:
    void show(const QImage &image);
    void place();

    QPointer<Backend> m_source;
    QImage m_image;
    // The picture shrunk to a few pixels: stretched over the item it is the
    // blur that lies where the picture itself does not reach.
    QImage m_backdrop;
    int m_shown = 0;
    qreal m_inset = 0;
    int m_insetEdge = Qt::BottomEdge;
    qreal m_under = 0;
    QRectF m_pictureRect;
};
