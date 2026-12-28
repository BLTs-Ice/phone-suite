#include "callrecorder.h"

#include "store.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>

struct CallRecorder::Session {
    int call = 0;
    qint64 recording = 0;
    QString path;
    QProcess *process = nullptr;
    QByteArray result;
    bool held = false, heard = false, stopping = false;
    // Since it was started, and since the last hold.
    QElapsedTimer age, running;
    double before = 0;
    std::shared_ptr<void> awake;

    double seconds() const { return before + (heard && !held ? double(running.elapsed()) / 1000 : 0); }
};

CallRecorder::CallRecorder(Store *store, const QString &directory, const QString &program, QObject *parent)
    : QObject(parent), m_store(store), m_directory(directory), m_program(program) {}

CallRecorder::~CallRecorder() {
    for (Session *session : std::as_const(m_all)) {
        session->process->disconnect(this);
        session->process->closeWriteChannel();
    }
    for (Session *session : std::as_const(m_all)) {
        session->process->waitForFinished(3000);
        delete session;
    }
}

QString CallRecorder::directoryFor(const QString &store) {
    return QFileInfo(store).absolutePath() + "/recordings";
}

QString CallRecorder::installedProgram() {
    return QCoreApplication::applicationDirPath() + "/phone-recording";
}

bool CallRecorder::available() const { return QFileInfo(m_program).isExecutable(); }

// Named by the time, never by the number.
QString CallRecorder::freeName() const {
    const QString time = QDateTime::currentDateTime().toString("yyyy-MM-dd-HHmmss");
    QString name = time + ".opus";
    const auto taken = [&] {
        const QString path = m_directory + '/' + name;
        return QFileInfo::exists(path) || QFileInfo::exists(transcriptPath(path));
    };
    for (int i = 2; taken(); ++i)
        name = QStringLiteral("%1-%2.opus").arg(time).arg(i);
    return name;
}

bool CallRecorder::start(int call, qint64 row) {
    if (!available() || m_sessions.contains(call))
        return false;
    QDir().mkpath(m_directory);
    QFile::setPermissions(m_directory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    const QString name = freeName();
    const qint64 recording = m_store->addRecording(row, name, QDateTime::currentDateTimeUtc());
    if (!recording)
        return false;

    auto *session = new Session;
    session->call = call;
    session->recording = recording;
    session->path = m_directory + '/' + name;
    session->age.start();
    if (m_keepAwake)
        session->awake = m_keepAwake();
    session->process = new QProcess(this);
    session->process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(session->process, &QProcess::readyReadStandardOutput, this, [this, session] {
        while (session->process->canReadLine()) {
            const QByteArray line = session->process->readLine().trimmed();
            if (line == "recording") {
                session->heard = true;
                session->running.start();
                if (!session->stopping)
                    emit changed(session->call);
            } else {
                session->result = line;
            }
        }
    });
    connect(session->process, &QProcess::finished, this, [this, session] { finished(session); });
    connect(session->process, &QProcess::errorOccurred, this, [this, session](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            session->result = "failed file";
            finished(session);
        }
    });
    m_sessions.insert(call, session);
    m_all << session;
    session->process->start(m_program, {"record", session->path});
    return true;
}

void CallRecorder::hold(int call, bool on) {
    Session *session = m_sessions.value(call);
    if (!session || session->held == on)
        return;
    session->before = session->seconds();
    session->held = on;
    session->running.start();
    session->process->write(on ? "pause\n" : "resume\n");
    emit changed(call);
}

void CallRecorder::stop(int call) {
    Session *session = m_sessions.take(call);
    if (!session)
        return;
    session->stopping = true;
    session->process->write("stop\n");
    session->process->closeWriteChannel();
    emit changed(call);
}

bool CallRecorder::heard(int call) const {
    const Session *session = m_sessions.value(call);
    return session && session->heard;
}

double CallRecorder::seconds(int call) const {
    const Session *session = m_sessions.value(call);
    return session ? session->seconds() : 0;
}

void CallRecorder::finished(Session *session) {
    m_all.removeOne(session);
    if (m_sessions.value(session->call) == session)
        m_sessions.remove(session->call);
    session->process->deleteLater();
    const std::unique_ptr<Session> ended(session);

    const auto words = session->result.split(' ');
    const bool saved = words.value(0) == "saved", failed = words.value(0) == "failed";
    const QString reason = QString::fromLatin1(words.value(saved ? 2 : 1));
    if (saved) {
        m_store->finishRecording(session->recording, words.value(1).toDouble());
        emit stored();
    } else if (failed) {
        QFile::remove(session->path);
        m_store->removeRecording(session->recording);
    } else {
        // It ended without a word. The file has what was written until then.
        measure(session->recording, session->path);
    }
    // Without a sound in the first moments there was nothing to record.
    const bool tooShort = reason == "silent" && session->age.elapsed() < 3000;
    if (!session->stopping || (failed && !tooShort))
        emit interrupted(session->call, !failed, reason);
    if (!session->stopping)
        emit changed(session->call);
}

void CallRecorder::measure(qint64 recording, const QString &path) {
    auto *process = new QProcess(this);
    const auto done = [this, process, recording, path] {
        process->deleteLater();
        bool ok = false;
        const double seconds = process->readAllStandardOutput().trimmed().toDouble(&ok);
        if (ok && seconds > 0) {
            m_store->finishRecording(recording, seconds);
        } else {
            QFile::remove(path);
            m_store->removeRecording(recording);
        }
        emit stored();
    };
    connect(process, &QProcess::finished, this, done);
    process->start(m_program, {"length", path});
}

void CallRecorder::repair() {
    if (!available())
        return;
    const auto files = m_store->unfinishedRecordings();
    for (auto it = files.cbegin(); it != files.cend(); ++it)
        measure(it.key(), m_directory + '/' + it.value());
}

bool CallRecorder::remove(qint64 recording) {
    for (const Session *session : std::as_const(m_all))
        if (session->recording == recording)
            return false;
    const QString name = m_store->recordingFile(recording);
    if (name.isEmpty())
        return false;
    const QString path = m_directory + '/' + name;
    const auto transcript = transcriptPath(path);
    if ((QFile::exists(path) && !QFile::remove(path)) || (QFile::exists(transcript) && !QFile::remove(transcript))
        || !m_store->removeRecording(recording))
        return false;
    emit stored();
    return true;
}
