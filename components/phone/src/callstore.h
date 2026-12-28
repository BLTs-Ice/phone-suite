#pragma once

#include <QSqlDatabase>
#include <QString>
#include <QVariantMap>

// The agent's call log (the calls table of ~/.local/share/phone/phone.sqlite),
// read only: the agent writes it, the window shows it.
class CallStore {
public:
    explicit CallStore(const QString &path);
    ~CallStore();
    CallStore(const CallStore &) = delete;
    CallStore &operator=(const CallStore &) = delete;

    bool available();
    QString directory() const;

    // The newest calls first: callId, peer, direction ("incoming" or
    // "outgoing"), started (ms since the epoch), missed, and seconds (how
    // long it was connected, 0 when it never was), and recorded (how many recordings it has).
    QList<QVariantMap> recents(int limit = 200);
    // The complete recordings, the newest first: recordingId, callId, peer,
    // direction, started (ms since the epoch), seconds and path.
    QList<QVariantMap> recordings();

private:
    bool open();
    bool hasRecordings() const;

    QString m_path;
    QString m_connection;
    QSqlDatabase m_db;
};
