#pragma once

#include <QFile>
#include <QObject>
#include <QTimer>

// The proximity sensor beside the earpiece, as the kernel's IIO subsystem
// shows it: a value that grows as something comes nearer, and the level from
// which on it counts as near. A sensor costs power, so it is read only while
// watched. Without one, nothing is ever near.
class Proximity : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)
    // Something is near: the ear, a pocket, a hand.
    Q_PROPERTY(bool covered READ covered NOTIFY coveredChanged)

public:
    explicit Proximity(const QString &devices = QStringLiteral("/sys/bus/iio/devices"), QObject *parent = nullptr);

    bool available() const { return m_level > 0; }
    bool watching() const { return m_poll.isActive(); }
    void setWatching(bool on);
    bool covered() const { return m_covered; }

signals:
    void watchingChanged();
    void coveredChanged();

private:
    void read();
    void setCovered(bool on);

    QFile m_value;
    int m_level = 0;
    int m_failed = 0; // readings in a row
    bool m_covered = false;
    QTimer m_poll;
};
