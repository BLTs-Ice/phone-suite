#include "contactphoto.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QQmlEngine>
#include <QRegularExpression>

namespace {
constexpr int Edge = 320;
constexpr int MaxFile = 24 * 1024 * 1024;
constexpr int MaxInline = 6 * 1024 * 1024;
const QString Prefix = QStringLiteral("PHOTO:data:image/jpeg;base64,");

bool isPhoto(const QString &line) {
    // vCards can use an optional group such as item1.PHOTO.
    static const QRegularExpression expression(QStringLiteral("^(?:[a-z0-9_-]+\\.)?PHOTO[;:]"),
                                                QRegularExpression::CaseInsensitiveOption);
    return expression.match(line).hasMatch();
}

// Restrict decoding to raster photos, even if the extension or MIME label
// is misleading. Read at thumbnail resolution when the decoder supports it.
QImage square(QIODevice &device) {
    const QByteArray start = device.peek(12);
    QByteArray format;
    if (start.startsWith("\xff\xd8\xff"))
        format = "jpeg";
    else if (start.startsWith("\x89PNG\r\n\x1a\n"))
        format = "png";
    else if (start.startsWith("RIFF") && start.mid(8, 4) == "WEBP")
        format = "webp";
    else
        return {};
    QImageReader reader(&device, format);
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (size.isEmpty() || qint64(size.width()) * size.height() > 48000000 ||
        size.width() > 16384 || size.height() > 16384)
        return {};
    if (qMin(size.width(), size.height()) > Edge)
        reader.setScaledSize(size.scaled(Edge, Edge, Qt::KeepAspectRatioByExpanding));
    const QImage original = reader.read();
    if (original.isNull())
        return {};
    const int side = qMin(original.width(), original.height());
    const int edge = qMin(side, Edge);
    // Drawing into a fresh image drops metadata including camera location.
    QImage result(edge, edge, QImage::Format_RGB32);
    result.fill(Qt::white);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(result.rect(), original, QRect((original.width() - side) / 2,
                                                     (original.height() - side) / 2, side, side));
    return result;
}

QImage decode(const QString &photo) {
    if (photo.size() > MaxInline || !isPhoto(photo))
        return {};
    const qsizetype colon = photo.indexOf(':');
    if (colon <= 0)
        return {};
    const QString header = photo.left(colon);
    QString payload = photo.mid(colon + 1);
    static const QRegularExpression dataUri(
        QStringLiteral("^data:image/(?:jpe?g|png|webp);base64,"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression encoded(
        QStringLiteral(";ENCODING=(?:b|base64)(?:;|$)"), QRegularExpression::CaseInsensitiveOption);
    const auto match = dataUri.match(payload);
    if (match.hasMatch())
        payload.remove(0, match.capturedLength());
    else if (!encoded.match(header).hasMatch())
        return {};
    QByteArray bytes = QByteArray::fromBase64(payload.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    return square(buffer);
}
} // namespace

QString ContactPhoto::property(const Contact &contact) {
    for (const auto &line : contact.other)
        if (isPhoto(line))
            return line;
    return {};
}

QString ContactPhoto::fromFile(const QString &path) {
    const QFileInfo info(path);
    if (!info.isFile() || info.size() <= 0 || info.size() > MaxFile)
        return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QImage image = square(file);
    QBuffer buffer;
    if (image.isNull() || !buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "JPEG", 88))
        return {};
    return Prefix + QString::fromLatin1(buffer.data().toBase64());
}

bool ContactPhoto::replace(Contact &contact, const QString &photo) {
    if (photo == property(contact))
        return true;
    if (!photo.isEmpty() && (!photo.startsWith(Prefix) || decode(photo).isNull()))
        return false;
    contact.other.removeIf(isPhoto);
    if (!photo.isEmpty())
        contact.other.append(photo);
    return true;
}

void ContactPhoto::registerType() {
    static const int type = qmlRegisterType<ContactPortrait>("Omarchy.Contacts", 1, 0, "ContactPortrait");
    Q_UNUSED(type);
}

void ContactPortrait::setPhoto(const QString &photo) {
    if (m_photo == photo)
        return;
    m_photo = photo;
    m_image = decode(photo);
    emit photoChanged();
    update();
}

void ContactPortrait::paint(QPainter *painter) {
    if (!ready())
        return;
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    painter->setPen(Qt::NoPen);
    painter->scale(width() / m_image.width(), height() / m_image.height());
    painter->setBrush(QBrush(m_image));
    painter->drawEllipse(QRectF(m_image.rect()));
}
