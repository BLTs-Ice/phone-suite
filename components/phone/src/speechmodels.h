#pragma once

#include "../transcription/models.h"

#include <QCryptographicHash>
#include <QObject>
#include <QSaveFile>
#include <QUrl>
#include <QVariantList>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

// The only network operation for transcripts is an explicit model download.
// This class never receives a recording path or any of the transcript.
class SpeechModels : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList catalog READ catalog CONSTANT)
    Q_PROPERTY(QStringList installed READ installed NOTIFY changed)
    Q_PROPERTY(QString selected READ selected NOTIFY changed)
    Q_PROPERTY(QString downloading READ downloading NOTIFY changed)
    Q_PROPERTY(int progress READ progress NOTIFY changed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
public:
    SpeechModels(const QString &settings, const QString &directory, const QUrl &source = {});
    ~SpeechModels() override;

    QVariantList catalog() const;
    QStringList installed() const { return m_installed; }
    QString selected() const { return m_selected; }
    QString downloading() const { return m_downloading; }
    QString problem() const { return m_problem; }
    int progress() const { return m_progress; }
    QString path() const;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void choose(const QString &name);
    Q_INVOKABLE void download(const QString &name);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void remove(const QString &name);

signals:
    void changed();

private:
    QString file(const Speech::Model &model) const;
    void consume();
    void finish(const QString &problem);

    QString m_settings, m_directory;
    QUrl m_source;
    QStringList m_installed;
    QString m_selected, m_downloading, m_problem;
    int m_progress = 0;
    QNetworkAccessManager *m_network = nullptr;
    QNetworkReply *m_reply = nullptr;
    std::unique_ptr<QSaveFile> m_output;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
};
