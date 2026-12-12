#pragma once

#include <QImage>
#include <QQuickPaintedItem>
#include <QString>

#include "vcard.h"

// Photos stay in the vCard's preserved properties. No URLs from a card are
// ever opened. A new photo is a small, self-contained vCard 4 JPEG.
namespace ContactPhoto {
QString property(const Contact &contact);
QString fromFile(const QString &path);
bool replace(Contact &contact, const QString &photo);
void registerType();
}

// An ellipse drawn by Qt's raster backend also works without GPU effects.
class ContactPortrait : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString photo READ photo WRITE setPhoto NOTIFY photoChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY photoChanged)

public:
    using QQuickPaintedItem::QQuickPaintedItem;
    QString photo() const { return m_photo; }
    void setPhoto(const QString &photo);
    bool ready() const { return !m_image.isNull(); }
    void paint(QPainter *painter) override;

signals:
    void photoChanged();

private:
    QString m_photo;
    QImage m_image;
};
