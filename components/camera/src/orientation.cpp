#include "orientation.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>

namespace {
const QString service = QStringLiteral("net.hadess.SensorProxy");
const QString path = QStringLiteral("/net/hadess/SensorProxy");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
}

DeviceOrientation::DeviceOrientation(bool listen, QObject *parent) : QObject(parent) {
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!listen || !bus.isConnected())
        return;
    bus.connect(service, path, properties, "PropertiesChanged", this,
                SLOT(onProperties(QString, QVariantMap, QStringList)));
    // The proxy reads the sensor only for those who claim it. Both calls are
    // answered later, so a proxy that is slow or absent holds nothing up.
    auto *claim = new QDBusPendingCallWatcher(
        bus.asyncCall(QDBusMessage::createMethodCall(service, path, service, "ClaimAccelerometer")), this);
    connect(claim, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        if (call->isError())
            return;
        m_claimed = true;
        QDBusMessage get = QDBusMessage::createMethodCall(service, path, properties, "Get");
        get << service << "AccelerometerOrientation";
        auto *first = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(get), this);
        connect(first, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *answer) {
            answer->deleteLater();
            const QDBusPendingReply<QDBusVariant> reply = *answer;
            if (!reply.isError())
                take(reply.value().variant().toString());
        });
    });
}

DeviceOrientation::~DeviceOrientation() {
    if (m_claimed)
        QDBusConnection::systemBus().asyncCall(
            QDBusMessage::createMethodCall(service, path, service, "ReleaseAccelerometer"));
}

int DeviceOrientation::turnOf(const QString &orientation) {
    // "left-up": the device's left edge points up, so its top has gone to
    // the right, a quarter turn clockwise.
    if (orientation == "normal")
        return 0;
    if (orientation == "left-up")
        return 90;
    if (orientation == "bottom-up")
        return 180;
    if (orientation == "right-up")
        return 270;
    return -1;
}

void DeviceOrientation::onProperties(const QString &interface, const QVariantMap &changed, const QStringList &) {
    if (interface == service && changed.contains("AccelerometerOrientation"))
        take(changed.value("AccelerometerOrientation").toString());
}

void DeviceOrientation::take(const QString &orientation) {
    const int turn = turnOf(orientation);
    // Lying flat it keeps the turn it had: nothing has been turned.
    if (turn < 0)
        return;
    const bool news = !m_present || turn != m_turn;
    m_present = true;
    m_turn = turn;
    if (news)
        emit changed();
}
