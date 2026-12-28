#include "transcript.h"

#include "backend.h"
#include "callrecorder.h"
#include "speechmodels.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTimer>
#include <csignal>
#include <unistd.h>
#include <utility>

namespace {
constexpr int MaxBytes = 16 << 20;

QString selectedAgent() {
    // omarchy-default-agent without arguments reads this file, with no implicit default.
    QFile file(QDir::homePath() + "/.config/omarchy/defaults/agent");
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const auto name = file.readLine(64).trimmed();
    if (name == "claude" || name == "codex" || name == "grok" || name == "opencode")
        return QString::fromLatin1(name);
    return {};
}

void terminateWorker(QProcess *worker) {
    // A provider may have spawned its CLI or a local audio decoder.
    const auto pid = worker->processId();
    if (pid > 1 && ::getpgid(pid) == pid)
        ::kill(-pid, SIGKILL);
    worker->kill();
}

QJsonObject sourceOf(const QString &path) {
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink())
        return {};
    return {{"version", 1}, {"bytes", info.size()}, {"modified", info.lastModified().toMSecsSinceEpoch()}};
}

bool valid(const QJsonArray &turns, qint64 duration) {
    qint64 previous = 0;
    for (const auto &value : turns) {
        const auto turn = value.toObject();
        const auto side = turn["side"].toString();
        const auto start = turn["start"].toInteger(-1), end = turn["end"].toInteger(-1);
        if (start < previous || end <= start || end > duration + 1000 || (side != "me" && side != "other")
            || turn["language"].toString().isEmpty() || turn["text"].toString().trimmed().isEmpty())
            return false;
        previous = start;
    }
    return true;
}
} // namespace

Transcript::Transcript(Backend *backend, SpeechModels *models, const QString &program)
    : m_backend(backend), m_models(models), m_program(program), m_available(QFileInfo(program).isExecutable()) {
    connect(backend, &Backend::callChanged, this, [this] {
        if (busy() && m_backend->inCall())
            stop("call");
    });
}

Transcript::~Transcript() {
    // A cancelled worker may still be exiting when the window closes.
    for (auto *worker : findChildren<QProcess *>(Qt::FindDirectChildrenOnly)) {
        if (worker->state() == QProcess::NotRunning)
            continue;
        worker->disconnect(this);
        terminateWorker(worker);
        worker->waitForFinished();
    }
}

void Transcript::show(const QString &path, double seconds) {
    dismiss();
    m_path = path;
    m_agent = selectedAgent();
    m_displayedSource = sourceOf(path);
    m_duration = qRound64(seconds * 1000);
    m_problem.clear();
    m_entries.clear();
    m_model.clear();
    if (!path.isEmpty())
        load();
    emit changed();
}

void Transcript::load() {
    QFile file(CallRecorder::transcriptPath(m_path));
    if (!file.exists() || QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > MaxBytes)
        return;
    const auto saved = QJsonDocument::fromJson(file.read(MaxBytes)).object();
    const auto source = sourceOf(m_path);
    const auto entries = saved["entries"].toArray();
    if (source.isEmpty() || source != saved["source"].toObject() || !valid(entries, m_duration))
        return;
    m_model = saved["model"].toString();
    m_entries = entries.toVariantList();
}

void Transcript::start(const QString &otherLanguage, const QString &myLanguage) {
    if (!m_entries.isEmpty())
        return;
    begin(otherLanguage, myLanguage, {});
}

void Transcript::refreshAgent() {
    m_agent = selectedAgent();
    emit changed();
}

void Transcript::ask(const QString &provider, const QString &other, const QString &me,
                     const QString &otherLanguage, const QString &myLanguage) {
    if (busy() || !m_reply.isEmpty())
        return;
    if (provider.isEmpty() || provider != selectedAgent() || provider != m_agent) {
        m_problem = "agent";
        refreshAgent();
        return;
    }
    m_speakers = {{"other", other}, {"me", me}};
    begin(otherLanguage, myLanguage, provider);
}

void Transcript::dismiss() {
    if (asking())
        cancel();
    if (m_reply.isEmpty())
        return;
    m_reply.clear();
    m_replyFrom.clear();
    emit changed();
}

void Transcript::begin(const QString &otherLanguage, const QString &myLanguage, const QString &provider) {
    if (busy() || !m_available || m_path.isEmpty() || !m_reply.isEmpty())
        return;
    const bool recognize = provider != "opencode" && m_entries.isEmpty();
    m_models->refresh();
    m_source = sourceOf(m_path);
    m_problem.clear();
    if (m_backend->inCall())
        m_problem = "call";
    else if (m_source.isEmpty() || m_source != m_displayedSource)
        m_problem = "audio";
    else if (recognize && m_models->path().isEmpty())
        m_problem = "model";
    if (!m_problem.isEmpty()) {
        m_speakers = {};
        emit changed();
        return;
    }
    m_job = m_path;
    m_provider = provider;
    m_jobDuration = m_duration;
    m_jobModel = m_models->selected();
    m_output.clear();
    m_progress = 0;
    if (m_keepAwake)
        m_awake = m_keepAwake();
    if (!recognize)
        send(QJsonArray::fromVariantList(m_entries));
    else
        launch(m_program, {m_models->path(), m_path, otherLanguage, myLanguage});
}

void Transcript::send(const QJsonArray &entries) {
    m_sending = true;
    m_progress = 0;
    m_output.clear();
    QJsonObject request{{"agent", m_provider}, {"speakers", m_speakers}, {"duration", m_jobDuration}};
    if (m_provider == "opencode")
        request.insert("audio", m_job);
    else
        request.insert("entries", entries);
    launch(m_program + "-agent", {}, QJsonDocument(request).toJson(QJsonDocument::Compact));
}

void Transcript::launch(const QString &program, const QStringList &args, const QByteArray &input) {
    m_worker = new QProcess(this);
    if (m_sending) {
        auto work = std::make_shared<QTemporaryDir>();
        if (!work->isValid() || m_provider != selectedAgent() || input.size() > MaxBytes) {
            stop("agent");
            return;
        }
        m_worker->setWorkingDirectory(work->path());
        // The directory belongs to the process, including while a cancellation finishes.
        connect(m_worker, &QObject::destroyed, [work] {});
        m_worker->setChildProcessModifier([] { if (::setsid() < 0) ::_exit(1); });
        QTimer::singleShot(300000, m_worker, [this, process = m_worker] {
            if (process == m_worker)
                stop("agent");
        });
    }
    m_worker->setStandardErrorFile(QProcess::nullDevice());
    connect(m_worker, &QProcess::readyReadStandardOutput, this, &Transcript::read);
    connect(m_worker, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            stop(m_sending ? "agent" : "failed");
    });
    connect(m_worker, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
        complete(exit == QProcess::NormalExit ? code : -1);
    });
    m_worker->start(program, args, input.isEmpty() ? QIODevice::ReadOnly : QIODevice::ReadWrite);
    if (!input.isEmpty() && m_worker) {
        m_worker->write(input);
        m_worker->closeWriteChannel();
    }
    emit changed();
}

void Transcript::read() {
    m_output += m_worker->readAllStandardOutput();
    if (m_output.size() > MaxBytes) {
        stop(m_sending ? "agent" : "failed");
        return;
    }
    const int previous = m_progress;
    while (m_output.startsWith("progress ")) {
        const auto end = m_output.indexOf('\n');
        if (end < 0)
            break;
        const int value = m_output.mid(9, end - 9).toInt();
        m_output.remove(0, end + 1);
        m_progress = qBound(m_progress, value, 99);
    }
    if (m_progress != previous)
        emit changed();
}

void Transcript::complete(int code) {
    if (code != 0) {
        stop(code == 3 ? "audio" : code == 4 ? "model" : code == 6 ? "long" : m_sending ? "agent" : "failed");
        return;
    }
    auto *worker = m_worker;
    read();
    if (worker != m_worker)
        return;
    const auto result = QJsonDocument::fromJson(m_output);
    if (!result.isArray() || !valid(result.array(), m_jobDuration)) {
        stop(m_sending ? "agent" : "failed");
        return;
    }
    if (result.array().isEmpty()) {
        stop("empty");
        return;
    }
    if (m_source != sourceOf(m_job)) {
        stop("audio");
        return;
    }
    if (m_sending) {
        // Replies are for this view only. Never replace a saved local transcript.
        if (running()) {
            m_reply = result.array().toVariantList();
            m_replyFrom = m_provider;
        }
        stop({});
        return;
    }
    if (!m_provider.isEmpty()) {
        worker->disconnect(this);
        worker->deleteLater();
        send(result.array());
        return;
    }
    const QJsonObject record{{"source", m_source}, {"model", m_jobModel}, {"entries", result.array()}};
    const auto data = QJsonDocument(record).toJson(QJsonDocument::Compact);
    QSaveFile file(CallRecorder::transcriptPath(m_job));
    if (data.size() > MaxBytes || !file.open(QIODevice::WriteOnly)
        || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        || file.write(data) != data.size() || !file.commit()) {
        stop("storage");
        return;
    }
    // The agent may have deleted the recording while the file was being written.
    if (m_source != sourceOf(m_job)) {
        QFile::remove(file.fileName());
        stop("audio");
        return;
    }
    if (running()) {
        m_entries = result.array().toVariantList();
        m_model = m_jobModel;
    }
    stop({});
}

void Transcript::stop(const QString &reason) {
    if (running())
        m_problem = reason;
    auto *worker = std::exchange(m_worker, nullptr);
    worker->disconnect(this);
    if (worker->state() != QProcess::NotRunning) {
        connect(worker, &QProcess::finished, worker, &QObject::deleteLater);
        terminateWorker(worker);
    } else {
        worker->deleteLater();
    }
    m_awake.reset();
    m_output = {};
    m_progress = 0;
    m_job.clear();
    m_sending = false;
    m_provider.clear();
    m_speakers = {};
    emit changed();
}

void Transcript::cancel() {
    if (busy())
        stop({});
}

void Transcript::remove() {
    if (running() || m_path.isEmpty() || !m_reply.isEmpty())
        return;
    const auto file = CallRecorder::transcriptPath(m_path);
    if (QFile::exists(file) && !QFile::remove(file)) {
        m_problem = "storage";
    } else {
        m_entries.clear();
        m_problem.clear();
        m_model.clear();
    }
    emit changed();
}
