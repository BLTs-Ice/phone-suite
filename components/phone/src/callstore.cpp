#include "callstore.h"

#include <QFileInfo>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

CallStore::CallStore(const QString &path)
    : m_path(path), m_connection("phone-calls-" + QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

CallStore::~CallStore() {
    m_db.close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connection);
}

bool CallStore::open() {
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
    if (!m_db.tables().contains("calls")) {
        m_db.close();
        return false;
    }
    return true;
}

bool CallStore::available() { return open(); }

QList<QVariantMap> CallStore::recents(int limit) {
    QList<QVariantMap> rows;
    if (!open())
        return rows;
    QSqlQuery query(m_db);
    query.prepare("SELECT id, peer, direction, started, answered, ended FROM calls ORDER BY started DESC, id DESC LIMIT ?");
    query.addBindValue(limit);
    if (!query.exec())
        return rows;
    while (query.next()) {
        const bool answered = !query.value(4).isNull();
        const qint64 seconds = answered && !query.value(5).isNull()
                                   ? qMax<qint64>(0, (query.value(5).toLongLong() - query.value(4).toLongLong()) / 1000) : 0;
        const QString direction = query.value(2).toString();
        rows << QVariantMap{{"callId", query.value(0)}, {"peer", query.value(1)}, {"direction", direction},
                            {"started", query.value(3)}, {"missed", direction == QLatin1String("incoming") && !answered},
                            {"seconds", seconds}};
    }
    return rows;
}
