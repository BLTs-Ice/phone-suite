#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

// How the device is held, from its accelerometer, as iio-sensor-proxy tells
// it over D-Bus: told when it changes, never asked on a timer. A computer
// without the sensor, or without the proxy, is simply never turned.
class DeviceOrientation : public QObject {
    Q_OBJECT

public:
    // listen: whether to ask the sensor at all; the tests don't.
    explicit DeviceOrientation(bool listen, QObject *parent = nullptr);
    ~DeviceOrientation() override;

    // Whether a sensor answered.
    bool present() const { return m_present; }
    // Degrees the device is turned clockwise from upright, as whoever holds
    // it sees it: 0, 90, 180 or 270.
    int turn() const { return m_turn; }

    // The proxy's word for an orientation, in degrees; -1 for the ones that
    // say nothing about a turn, as lying flat does.
    static int turnOf(const QString &orientation);

signals:
    void changed();

private slots:
    void onProperties(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);

private:
    void take(const QString &orientation);

    bool m_claimed = false;
    bool m_present = false;
    int m_turn = 0;
};
