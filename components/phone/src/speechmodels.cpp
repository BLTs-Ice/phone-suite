#include "speechmodels.h"

#include "settingsfile.h"

#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QStorageInfo>

namespace {
const auto Source = QStringLiteral("https://huggingface.co/ggerganov/whisper.cpp/resolve/"
                                   "5359861c739e955e79d9a303bcbc70fb988958b1/");
const auto Key = QStringLiteral("speechModel");
} // namespace

SpeechModels::SpeechModels(const QString &settings, const QString &directory, const QUrl &source)
    : m_settings(settings), m_directory(directory), m_source(source.isEmpty() ? QUrl(Source) : source) {
    refresh();
}

SpeechModels::~SpeechModels() {
    if (m_reply)
        m_reply->disconnect(this);
}

QVariantList SpeechModels::catalog() const {
    QVariantList list;
    for (const auto &model : Speech::Models)
        list << QVariantMap{{"name", QString::fromLatin1(model.name)}, {"megabytes", qRound(model.bytes / 1e6)}};
    return list;
}

QString SpeechModels::file(const Speech::Model &model) const { return QDir(m_directory).filePath(model.file); }

QString SpeechModels::path() const {
    const auto *model = Speech::named(m_selected);
    return model ? file(*model) : QString();
}

void SpeechModels::refresh() {
    m_installed.clear();
    for (const auto &model : Speech::Models) {
        const QFileInfo info(file(model));
        if (info.isFile() && !info.isSymLink() && info.isReadable() && info.size() == model.bytes)
            m_installed << model.name;
    }
    const QString choice = SettingsFile::read(m_settings).value(Key).toString();
    m_selected = m_installed.contains(choice) ? choice : QString();
    emit changed();
}

void SpeechModels::choose(const QString &name) {
    if (m_reply || !m_installed.contains(name))
        return;
    m_problem.clear();
    if (SettingsFile::write(m_settings, Key, name))
        m_selected = name;
    else
        m_problem = "settings";
    emit changed();
}

void SpeechModels::remove(const QString &name) {
    const auto *model = Speech::named(name);
    if (m_reply || !model)
        return;
    m_problem.clear();
    if (!QFile::remove(file(*model)))
        m_problem = "storage";
    else if (name == m_selected && !SettingsFile::write(m_settings, Key, QString()))
        m_problem = "settings";
    refresh();
}

void SpeechModels::download(const QString &name) {
    const auto *model = Speech::named(name);
    if (m_reply || !model || m_installed.contains(name))
        return;
    if (!QDir().mkpath(m_directory) || QFileInfo(file(*model)).isSymLink()) {
        finish("storage");
        return;
    }
    const QStorageInfo storage(m_directory);
    // Leave the recorder its 500 MiB reserve.
    if (storage.isReady() && storage.bytesAvailable() < model->bytes + (500ll << 20)) {
        finish("space");
        return;
    }
    m_output = std::make_unique<QSaveFile>(file(*model));
    if (!m_output->open(QIODevice::WriteOnly) || !m_output->setPermissions(QFile::ReadOwner | QFile::WriteOwner)) {
        finish("storage");
        return;
    }
    m_downloading = name;
    m_problem.clear();
    m_hash.reset();
    if (!m_network)
        m_network = new QNetworkAccessManager(this);
    QNetworkRequest request(m_source.resolved(QUrl(model->file)));
    request.setTransferTimeout(60000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    m_reply = m_network->get(request);
    m_reply->setReadBufferSize(1 << 20);
    connect(m_reply, &QNetworkReply::readyRead, this, &SpeechModels::consume);
    connect(m_reply, &QNetworkReply::finished, this, [this, model, name] {
        if (m_reply->error() != QNetworkReply::NoError) {
            finish("network");
            return;
        }
        consume();
        if (!m_reply)
            return;
        if (m_output->pos() != model->bytes || m_hash.result().toHex() != model->sha256) {
            finish("invalid");
            return;
        }
        if (!m_output->commit()) {
            finish("storage");
            return;
        }
        finish({});
        choose(name);
    });
    emit changed();
}

void SpeechModels::consume() {
    const auto *model = Speech::named(m_downloading);
    while (m_reply->bytesAvailable() > 0) {
        const QByteArray data = m_reply->read(256 << 10);
        if (data.isEmpty() || data.size() > model->bytes - m_output->pos()) {
            finish("invalid");
            return;
        }
        if (m_output->write(data) != data.size()) {
            finish("storage");
            return;
        }
        m_hash.addData(data);
    }
    const int progress = int(100 * m_output->pos() / model->bytes);
    if (progress != m_progress) {
        m_progress = progress;
        emit changed();
    }
}

void SpeechModels::cancel() {
    if (m_reply)
        finish({});
}

void SpeechModels::finish(const QString &problem) {
    if (m_reply) {
        m_reply->disconnect(this);
        if (m_reply->isRunning())
            m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    m_output.reset();
    m_progress = 0;
    m_downloading.clear();
    m_problem = problem;
    refresh();
}
