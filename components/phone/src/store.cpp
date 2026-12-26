#include "store.h"

#include "phonenumber.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace {

const char *const Schema[] = {
    "PRAGMA journal_mode=WAL",
    // Every message, incoming and outgoing. `record` is the spool record (the
    // last part's, for a long message) and makes importing idempotent.
    "CREATE TABLE IF NOT EXISTS messages ("
    " id INTEGER PRIMARY KEY, record TEXT UNIQUE, peer TEXT NOT NULL, direction TEXT NOT NULL,"
    " body TEXT NOT NULL, time INTEGER NOT NULL, status TEXT NOT NULL, read INTEGER NOT NULL DEFAULT 0)",
    "CREATE INDEX IF NOT EXISTS messages_peer ON messages(peer, time)",
    // Parts of a long incoming message until the last one arrives.
    "CREATE TABLE IF NOT EXISTS parts ("
    " record TEXT PRIMARY KEY, peer TEXT NOT NULL, reference INTEGER NOT NULL, total INTEGER NOT NULL,"
    " sequence INTEGER NOT NULL, body TEXT NOT NULL, time INTEGER NOT NULL)",
    // The parts of a sent message, by the reference the network reports on.
    "CREATE TABLE IF NOT EXISTS sent_parts ("
    " id INTEGER PRIMARY KEY, message INTEGER NOT NULL REFERENCES messages(id), reference INTEGER NOT NULL,"
    " status TEXT NOT NULL)",
    // Records the agent could not decode, kept rather than dropped.
    "CREATE TABLE IF NOT EXISTS raw_records (record TEXT PRIMARY KEY, json TEXT NOT NULL)",
    "CREATE TABLE IF NOT EXISTS calls ("
    " id INTEGER PRIMARY KEY, peer TEXT NOT NULL, direction TEXT NOT NULL, started INTEGER NOT NULL,"
    " answered INTEGER, ended INTEGER)",
    "CREATE TABLE IF NOT EXISTS recordings ("
    " id INTEGER PRIMARY KEY, call INTEGER NOT NULL REFERENCES calls(id), file TEXT NOT NULL UNIQUE,"
    " started INTEGER NOT NULL, seconds REAL)",
};

qint64 millis(const QJsonValue &iso, qint64 fallback) {
    const QDateTime time = QDateTime::fromString(iso.toString(), Qt::ISODate);
    return time.isValid() ? time.toMSecsSinceEpoch() : fallback;
}

} // namespace

Store::Store(const QString &path, QObject *parent)
    : QObject(parent), m_path(path), m_connection("phone-store-" + QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

Store::~Store() {
    m_db.close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connection);
}

bool Store::open(QString *error) {
    // Messages and numbers are private: the folder and the file are the
    // user's alone. SQLite gives its -wal and -shm files the database file's
    // permissions, so the file is made 0600 before SQLite first opens it.
    const QString folder = QFileInfo(m_path).absolutePath();
    QDir().mkpath(folder);
    QFile::setPermissions(folder, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    for (const QString &suffix : {QString(), QStringLiteral("-wal"), QStringLiteral("-shm")}) {
        QFile file(m_path + suffix);
        if (suffix.isEmpty() && !file.exists() && file.open(QIODevice::WriteOnly))
            file.close();
        if (file.exists())
            file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    }
    m_db = QSqlDatabase::addDatabase("QSQLITE", m_connection);
    m_db.setDatabaseName(m_path);
    if (!m_db.open()) {
        if (error)
            *error = m_db.lastError().text();
        return false;
    }
    for (const char *statement : Schema) {
        QSqlQuery query(m_db);
        if (!query.exec(QString::fromLatin1(statement))) {
            if (error)
                *error = query.lastError().text();
            return false;
        }
    }
    return true;
}

bool Store::exec(const QString &sql, const QVariantList &values, qint64 *insertId) {
    QSqlQuery query(m_db);
    query.prepare(sql);
    for (const QVariant &value : values)
        query.addBindValue(value);
    if (!query.exec())
        return false;
    if (insertId)
        *insertId = query.lastInsertId().toLongLong();
    return true;
}

int Store::count(const QString &table) const {
    QSqlQuery query(m_db);
    return query.exec("SELECT COUNT(*) FROM " + table) && query.next() ? query.value(0).toInt() : -1;
}

bool Store::importRecord(const QString &name, const QJsonObject &record, Imported *imported) {
    Imported result;
    const qint64 received = qint64(record.value("time").toDouble() * 1000);
    if (!m_db.transaction())
        return false;
    bool ok = true;

    {
        QSqlQuery seen(m_db);
        seen.prepare("SELECT 1 FROM messages WHERE record = ? UNION SELECT 1 FROM parts WHERE record = ?"
                     " UNION SELECT 1 FROM raw_records WHERE record = ?");
        seen.addBindValue(name);
        seen.addBindValue(name);
        seen.addBindValue(name);
        if (seen.exec() && seen.next()) {
            m_db.commit();
            if (imported)
                *imported = result;
            return true;
        }
    }

    const QJsonObject sms = record.value("sms").toObject();
    const QJsonObject report = record.value("report").toObject();
    if (!sms.isEmpty()) {
        const QString peer = PhoneNumber::key(sms.value("sender").toString());
        const QString body = sms.value("text").toString();
        const qint64 time = millis(sms.value("time"), received);
        const QJsonArray part = sms.value("part").toArray();
        if (part.size() == 3 && part.at(1).toInt() > 1) {
            const int reference = part.at(0).toInt(), total = part.at(1).toInt();
            ok = exec("INSERT INTO parts (record, peer, reference, total, sequence, body, time) VALUES (?, ?, ?, ?, ?, ?, ?)",
                      {name, peer, reference, total, part.at(2).toInt(), body, time});
            QSqlQuery parts(m_db);
            parts.prepare("SELECT sequence, body, time FROM parts WHERE peer = ? AND reference = ? AND total = ?"
                          " ORDER BY sequence");
            parts.addBindValue(peer);
            parts.addBindValue(reference);
            parts.addBindValue(total);
            QStringList bodies;
            QList<int> sequences;
            qint64 first = time;
            ok = ok && parts.exec();
            while (ok && parts.next()) {
                if (!sequences.contains(parts.value(0).toInt())) {
                    sequences << parts.value(0).toInt();
                    bodies << parts.value(1).toString();
                    first = qMin(first, parts.value(2).toLongLong());
                }
            }
            if (ok && sequences.size() == total) {
                ok = exec("INSERT INTO messages (record, peer, direction, body, time, status) VALUES (?, ?, 'in', ?, ?, 'received')",
                          {name, peer, bodies.join(QString()), first}, &result.messageId)
                     && exec("DELETE FROM parts WHERE peer = ? AND reference = ? AND total = ?", {peer, reference, total});
                result = {Imported::Message, result.messageId, peer, bodies.join(QString())};
            }
        } else {
            ok = exec("INSERT INTO messages (record, peer, direction, body, time, status) VALUES (?, ?, 'in', ?, ?, 'received')",
                      {name, peer, body, time}, &result.messageId);
            result = {Imported::Message, result.messageId, peer, body};
        }
    } else if (!report.isEmpty()) {
        ok = applyReport(report, &result) && exec("INSERT INTO raw_records (record, json) VALUES (?, ?)",
                                                  {name, QString::fromUtf8(QJsonDocument(record).toJson(QJsonDocument::Compact))});
    } else {
        ok = exec("INSERT INTO raw_records (record, json) VALUES (?, ?)",
                  {name, QString::fromUtf8(QJsonDocument(record).toJson(QJsonDocument::Compact))});
        result.kind = Imported::Raw;
    }

    if (!ok || !m_db.commit()) {
        m_db.rollback();
        return false;
    }
    if (imported)
        *imported = result;
    return true;
}

bool Store::applyReport(const QJsonObject &report, Imported *imported) {
    // TP-MR wraps at 256: the newest part still waiting with that reference.
    QSqlQuery part(m_db);
    part.prepare("SELECT id, message FROM sent_parts WHERE reference = ? AND status = 'sent' ORDER BY id DESC LIMIT 1");
    part.addBindValue(report.value("reference").toInt());
    if (!part.exec())
        return false;
    imported->kind = Imported::Report;
    if (!part.next())
        return true; // a report for a message this store never sent
    const qint64 partId = part.value(0).toLongLong(), message = part.value(1).toLongLong();
    const bool final = report.value("final").toBool();
    const QString status = report.value("delivered").toBool() ? "delivered" : final ? "failed" : "sent";
    if (!exec("UPDATE sent_parts SET status = ? WHERE id = ?", {status, partId}))
        return false;
    // The message is delivered once every part is, and failed when any part failed.
    QSqlQuery parts(m_db);
    parts.prepare("SELECT SUM(status = 'delivered'), SUM(status = 'failed'), COUNT(*) FROM sent_parts WHERE message = ?");
    parts.addBindValue(message);
    if (!parts.exec() || !parts.next())
        return false;
    const int delivered = parts.value(0).toInt(), failed = parts.value(1).toInt(), total = parts.value(2).toInt();
    const QString overall = failed ? "failed" : delivered == total ? "delivered" : "sent";
    imported->messageId = message;
    return exec("UPDATE messages SET status = ? WHERE id = ?", {overall, message});
}

qint64 Store::addOutgoing(const QString &peer, const QString &body, const QDateTime &time) {
    qint64 id = 0;
    exec("INSERT INTO messages (peer, direction, body, time, status, read) VALUES (?, 'out', ?, ?, 'sending', 1)",
         {peer, body, time.toMSecsSinceEpoch()}, &id);
    return id;
}

bool Store::setOutgoingResult(qint64 id, const QString &status, const QList<int> &references) {
    if (!m_db.transaction())
        return false;
    bool ok = exec("UPDATE messages SET status = ? WHERE id = ?", {status, id});
    for (int reference : references)
        ok = ok && exec("INSERT INTO sent_parts (message, reference, status) VALUES (?, ?, 'sent')", {id, reference});
    if (!ok || !m_db.commit()) {
        m_db.rollback();
        return false;
    }
    return true;
}

QString Store::messageStatus(qint64 id) const {
    QSqlQuery query(m_db);
    query.prepare("SELECT status FROM messages WHERE id = ?");
    query.addBindValue(id);
    return query.exec() && query.next() ? query.value(0).toString() : QString();
}

int Store::markRead(const QString &peer) {
    QSqlQuery query(m_db);
    query.prepare("UPDATE messages SET read = 1 WHERE peer = ? AND read = 0");
    query.addBindValue(peer);
    return query.exec() ? query.numRowsAffected() : 0;
}

bool Store::takeForRetry(qint64 id, QString *peer, QString *body) {
    QSqlQuery query(m_db);
    query.prepare("SELECT peer, body FROM messages WHERE id = ? AND direction = 'out' AND status = 'failed'");
    query.addBindValue(id);
    if (!query.exec() || !query.next())
        return false;
    *peer = query.value(0).toString();
    *body = query.value(1).toString();
    query.finish();
    // Its parts were never sent, or failed: they no longer stand for it.
    return exec("DELETE FROM sent_parts WHERE message = ?", {id})
           && exec("UPDATE messages SET status = 'sending' WHERE id = ?", {id});
}

qint64 Store::callStarted(const QString &peer, const QString &direction, const QDateTime &time) {
    qint64 id = 0;
    exec("INSERT INTO calls (peer, direction, started) VALUES (?, ?, ?)", {peer, direction, time.toMSecsSinceEpoch()}, &id);
    return id;
}

bool Store::callAnswered(qint64 id, const QDateTime &time) {
    return exec("UPDATE calls SET answered = ? WHERE id = ? AND answered IS NULL", {time.toMSecsSinceEpoch(), id});
}

bool Store::callEnded(qint64 id, const QDateTime &time) {
    return exec("UPDATE calls SET ended = ? WHERE id = ? AND ended IS NULL", {time.toMSecsSinceEpoch(), id});
}

qint64 Store::addRecording(qint64 call, const QString &file, const QDateTime &time) {
    qint64 id = 0;
    exec("INSERT INTO recordings (call, file, started) VALUES (?, ?, ?)", {call, file, time.toMSecsSinceEpoch()}, &id);
    return id;
}

bool Store::finishRecording(qint64 id, double seconds) {
    return exec("UPDATE recordings SET seconds = ? WHERE id = ?", {seconds, id});
}

bool Store::removeRecording(qint64 id) { return exec("DELETE FROM recordings WHERE id = ?", {id}); }

QString Store::recordingFile(qint64 id) const {
    QSqlQuery query(m_db);
    query.prepare("SELECT file FROM recordings WHERE id = ?");
    query.addBindValue(id);
    return query.exec() && query.next() ? query.value(0).toString() : QString();
}

QHash<qint64, QString> Store::unfinishedRecordings() const {
    QHash<qint64, QString> files;
    QSqlQuery query(m_db);
    query.exec("SELECT id, file FROM recordings WHERE seconds IS NULL");
    while (query.next())
        files.insert(query.value(0).toLongLong(), query.value(1).toString());
    return files;
}

int Store::recordingsWith(const QStringList &numbers) const {
    QStringList peers;
    for (const QString &number : numbers)
        peers << PhoneNumber::key(number);
    int count = 0;
    QSqlQuery query(m_db);
    query.exec("SELECT calls.peer FROM recordings JOIN calls ON calls.id = recordings.call WHERE seconds IS NOT NULL");
    while (query.next())
        count += peers.contains(PhoneNumber::key(query.value(0).toString()));
    return count;
}
