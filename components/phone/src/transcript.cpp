#include "transcript.h"

#include "backend.h"
#include "callrecorder.h"
#include "speechmodels.h"

#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <utility>

namespace {
constexpr int MaxBytes = 16 << 20;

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
        worker->kill();
        worker->waitForFinished();
    }
}

void Transcript::show(const QString &path, double seconds) {
    m_path = path;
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
    if (busy() || !m_available || m_path.isEmpty() || !m_entries.isEmpty())
        return;
    m_models->refresh();
    m_source = sourceOf(m_path);
    m_problem.clear();
    if (m_backend->inCall())
        m_problem = "call";
    else if (m_source.isEmpty())
        m_problem = "audio";
    else if (m_models->path().isEmpty())
        m_problem = "model";
    if (!m_problem.isEmpty()) {
        emit changed();
        return;
    }
    m_job = m_path;
    m_jobDuration = m_duration;
    m_jobModel = m_models->selected();
    m_output.clear();
    m_progress = 0;
    if (m_keepAwake)
        m_awake = m_keepAwake();
    m_worker = new QProcess(this);
    m_worker->setStandardErrorFile(QProcess::nullDevice());
    connect(m_worker, &QProcess::readyReadStandardOutput, this, &Transcript::read);
    connect(m_worker, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            stop("failed");
    });
    connect(m_worker, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
        complete(exit == QProcess::NormalExit ? code : -1);
    });
    m_worker->start(m_program, {m_models->path(), m_path, otherLanguage, myLanguage}, QIODevice::ReadOnly);
    emit changed();
}

void Transcript::read() {
    m_output += m_worker->readAllStandardOutput();
    if (m_output.size() > MaxBytes) {
        stop("failed");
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
        stop(code == 3 ? "audio" : code == 4 ? "model" : "failed");
        return;
    }
    auto *worker = m_worker;
    read();
    if (worker != m_worker)
        return;
    const auto result = QJsonDocument::fromJson(m_output);
    if (!result.isArray() || !valid(result.array(), m_jobDuration)) {
        stop("failed");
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
        worker->kill();
    } else {
        worker->deleteLater();
    }
    m_awake.reset();
    m_output = {};
    m_progress = 0;
    m_job.clear();
    emit changed();
}

void Transcript::cancel() {
    if (busy())
        stop({});
}

void Transcript::remove() {
    if (running() || m_path.isEmpty())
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
