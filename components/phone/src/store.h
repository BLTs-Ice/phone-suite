#pragma once

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSqlDatabase>
#include <QStringList>

// What a spool record became once stored.
struct Imported {
    enum Kind { Nothing, Message, Report, Raw } kind = Nothing;
    qint64 messageId = 0; // the complete incoming message, or the outgoing one a report is about
    QString peer;
    QString body;
};

// The phone's history in one SQLite file: messages in both directions, the
// parts of incoming messages still waiting for their siblings, the parts of
// sent messages and their delivery, records the agent could not read, and
// the call log. The agent is the only writer; apps read it.
class Store : public QObject {
    Q_OBJECT

public:
    explicit Store(const QString &path, QObject *parent = nullptr);
    ~Store() override;

    bool open(QString *error = nullptr);
    QString path() const { return m_path; }

    // Stores one record of the cellular service's spool. Returns false only
    // when it could not be written, so the record must stay in the spool.
    // Importing the same record again changes nothing.
    bool importRecord(const QString &name, const QJsonObject &record, Imported *imported = nullptr);

    qint64 addOutgoing(const QString &peer, const QString &body, const QDateTime &time);
    // "sent" with the modem's message references (one per part), or "failed".
    bool setOutgoingResult(qint64 id, const QString &status, const QList<int> &references = {});
    QString messageStatus(qint64 id) const;
    // Marks a conversation's incoming messages read; returns how many changed.
    int markRead(const QString &peer);
    // A failed outgoing message, to be sent again: its peer and text, and it
    // is "sending" once more. False when the id is not a failed message.
    bool takeForRetry(qint64 id, QString *peer, QString *body);

    qint64 callStarted(const QString &peer, const QString &direction, const QDateTime &time);
    bool callAnswered(qint64 id, const QDateTime &time);
    bool callEnded(qint64 id, const QDateTime &time);

    // A recording of a call: its file is in the recordings directory, by name.
    // It counts once it has a length.
    qint64 addRecording(qint64 call, const QString &file, const QDateTime &time);
    bool finishRecording(qint64 id, double seconds);
    bool removeRecording(qint64 id);
    QString recordingFile(qint64 id) const;
    QHash<qint64, QString> unfinishedRecordings() const;
    // How many there are of calls with these numbers.
    int recordingsWith(const QStringList &numbers) const;

    int count(const QString &table) const;

private:
    bool exec(const QString &sql, const QVariantList &values = {}, qint64 *insertId = nullptr);
    bool applyReport(const QJsonObject &report, Imported *imported);

    QString m_path;
    QString m_connection;
    QSqlDatabase m_db;
};
