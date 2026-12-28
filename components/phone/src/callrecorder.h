#pragma once

#include <QHash>
#include <QObject>
#include <functional>
#include <memory>

class QProcess;
class Store;

// The agent's recordings of calls: one phone-recording process for each, the
// file it writes and the store's row for it.
class CallRecorder : public QObject {
    Q_OBJECT

public:
    // The files go into this directory. The program records.
    CallRecorder(Store *store, const QString &directory, const QString &program, QObject *parent = nullptr);
    // Ends every recording and waits for its file.
    ~CallRecorder() override;

    // The recordings of the store at this path are beside it.
    static QString directoryFor(const QString &store);
    static QString transcriptPath(const QString &recording) { return recording + ".transcript.json"; }
    // The program that is installed with this one.
    static QString installedProgram();
    // A phone without the sound libraries has no such program.
    bool available() const;
    // What keeps the phone awake, for as long as it is held.
    using KeepAwake = std::function<std::shared_ptr<void>()>;
    void setKeepAwake(KeepAwake keepAwake) { m_keepAwake = std::move(keepAwake); }

    // The call's id at the service, and its row in the store.
    bool start(int call, qint64 row);
    void hold(int call, bool on);
    void stop(int call);
    bool recording(int call) const { return m_sessions.contains(call); }
    // Whether its sound arrives, and the seconds recorded so far.
    bool heard(int call) const;
    double seconds(int call) const;

    // Completes the recordings that an earlier agent could not.
    void repair();
    // Deletes the file and its row. Not while it is being written.
    bool remove(qint64 recording);

signals:
    void changed(int call);
    // The list of recordings has changed.
    void stored();
    // One ended by itself, for a reason of phone-recording. Kept says whether
    // there is something to listen to.
    void interrupted(int call, bool kept, const QString &reason);

private:
    struct Session;
    void finished(Session *session);
    void measure(qint64 recording, const QString &path);
    QString freeName() const;

    Store *m_store;
    QString m_directory, m_program;
    KeepAwake m_keepAwake;
    // By call. One that was stopped lives on until its process has ended.
    QHash<int, Session *> m_sessions;
    QList<Session *> m_all;
};
