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
    // An agent from before an update has no recordings.
    query.prepare(QStringLiteral("SELECT id, peer, direction, started, answered, ended, %1 FROM calls"
                                 " ORDER BY started DESC, id DESC LIMIT ?")
                      .arg(hasRecordings() ? "(SELECT COUNT(*) FROM recordings WHERE call = calls.id AND seconds IS NOT NULL)" : "0"));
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
                            {"seconds", seconds}, {"recorded", query.value(6)}};
    }
    return rows;
}

QString CallStore::directory() const { return QFileInfo(m_path).absolutePath(); }

bool CallStore::hasRecordings() const { return m_db.tables().contains("recordings"); }

QList<QVariantMap> CallStore::recordings() {
    QList<QVariantMap> rows;
    if (!open() || !hasRecordings())
        return rows;
    QSqlQuery query(m_db);
    if (!query.exec("SELECT recordings.id, call, peer, direction, recordings.started, seconds, file FROM recordings"
                    " JOIN calls ON calls.id = call WHERE seconds IS NOT NULL ORDER BY recordings.started DESC, recordings.id DESC"))
        return rows;
    const QString folder = directory() + "/recordings/";
    while (query.next())
        rows << QVariantMap{{"recordingId", query.value(0)}, {"callId", query.value(1)}, {"peer", query.value(2)},
                            {"direction", query.value(3)}, {"started", query.value(4)}, {"seconds", query.value(5)},
                            {"path", folder + query.value(6).toString()}};
    return rows;
}
