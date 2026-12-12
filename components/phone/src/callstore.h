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

    // The newest calls first: callId, peer, direction ("incoming" or
    // "outgoing"), started (ms since the epoch), missed, and seconds (how
    // long it was connected, 0 when it never was).
    QList<QVariantMap> recents(int limit = 200);

private:
    bool open();

    QString m_path;
    QString m_connection;
    QSqlDatabase m_db;
};
