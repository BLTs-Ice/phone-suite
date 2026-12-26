#pragma once

#include <QDBusUnixFileDescriptor>
#include <QObject>

// Keeps the phone awake for as long as it exists. The display may still go
// dark. A sound stream that is open while the phone sleeps can end the sound
// until it is restarted.
class SleepGuard : public QObject {
    Q_OBJECT

public:
    explicit SleepGuard(const QString &why, QObject *parent = nullptr);

private:
    QDBusUnixFileDescriptor m_lock;
};
