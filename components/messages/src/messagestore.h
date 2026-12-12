#pragma once

#include <QSqlDatabase>
#include <QString>
#include <QVariantMap>

// The phone agent's store (~/.local/share/phone/phone.sqlite), read only: the
// agent is its one writer, and this app asks the agent for every change.
class MessageStore {
public:
    explicit MessageStore(const QString &path);
    ~MessageStore();
    MessageStore(const MessageStore &) = delete;
    MessageStore &operator=(const MessageStore &) = delete;

    // False until the agent has made the store; asked again on every read, so
    // the first message makes it appear.
    bool available();
    QString path() const { return m_path; }

    // One row per conversation, newest first: peer, body, time (ms since the
    // epoch), direction, status and unread. A filter keeps the conversations
    // whose peer or any message contains it.
    QList<QVariantMap> conversations(const QString &filter = {});
    // A conversation's messages, oldest first: messageId, direction, body, time, status.
    QList<QVariantMap> thread(const QString &peer);

private:
    bool open();

    QString m_path;
    QString m_connection;
    QSqlDatabase m_db;
};
