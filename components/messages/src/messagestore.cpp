#include "messagestore.h"

#include <QFileInfo>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

MessageStore::MessageStore(const QString &path)
    : m_path(path), m_connection("messages-store-" + QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

MessageStore::~MessageStore() {
    m_db.close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connection);
}

bool MessageStore::open() {
    if (m_db.isOpen())
        return true;
    if (!QFileInfo::exists(m_path))
        return false;
    if (!m_db.isValid())
        m_db = QSqlDatabase::addDatabase("QSQLITE", m_connection);
    m_db.setDatabaseName(m_path);
    m_db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=2000");
    if (!m_db.open())
        return false;
    // A store the agent has not finished making has no messages table yet.
    if (!m_db.tables().contains("messages")) {
        m_db.close();
        return false;
    }
    return true;
}

bool MessageStore::available() { return open(); }

QList<QVariantMap> MessageStore::conversations(const QString &filter) {
    QList<QVariantMap> rows;
    if (!open())
        return rows;
    QString sql = "SELECT m.peer, m.body, m.time, m.direction, m.status,"
                  " (SELECT COUNT(*) FROM messages u WHERE u.peer = m.peer AND u.direction = 'in' AND u.read = 0)"
                  " FROM messages m"
                  " WHERE m.id = (SELECT x.id FROM messages x WHERE x.peer = m.peer ORDER BY x.time DESC, x.id DESC LIMIT 1)";
    QString digits;
    for (const QChar c : filter)
        if (c.isDigit())
            digits += c;
    const QString text = filter.trimmed();
    if (!text.isEmpty()) {
        sql += " AND m.peer IN (SELECT peer FROM messages WHERE body LIKE ? ESCAPE '\\' OR peer LIKE ? ESCAPE '\\'";
        if (!digits.isEmpty())
            sql += " OR peer LIKE ?";
        sql += ")";
    }
    sql += " ORDER BY m.time DESC, m.id DESC";
    QSqlQuery query(m_db);
    query.prepare(sql);
    if (!text.isEmpty()) {
        QString like = text;
        like.replace('\\', "\\\\").replace('%', "\\%").replace('_', "\\_");
        query.addBindValue('%' + like + '%');
        query.addBindValue('%' + like + '%');
        if (!digits.isEmpty())
            query.addBindValue('%' + digits + '%');
    }
    if (!query.exec())
        return rows;
    while (query.next()) {
        rows << QVariantMap{{"peer", query.value(0)}, {"body", query.value(1)}, {"time", query.value(2)},
                            {"direction", query.value(3)}, {"status", query.value(4)}, {"unread", query.value(5)}};
    }
    return rows;
}

QList<QVariantMap> MessageStore::thread(const QString &peer) {
    QList<QVariantMap> rows;
    if (!open())
        return rows;
    QSqlQuery query(m_db);
    query.prepare("SELECT id, direction, body, time, status FROM messages WHERE peer = ? ORDER BY time, id");
    query.addBindValue(peer);
    if (!query.exec())
        return rows;
    while (query.next()) {
        rows << QVariantMap{{"messageId", query.value(0)}, {"direction", query.value(1)}, {"body", query.value(2)},
                            {"time", query.value(3)}, {"status", query.value(4)}};
    }
    return rows;
}
