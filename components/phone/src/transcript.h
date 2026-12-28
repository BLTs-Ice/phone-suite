#pragma once

#include <QJsonObject>
#include <QObject>
#include <QVariantList>
#include <functional>
#include <memory>

class Backend;
class QProcess;
class SpeechModels;

// One job per window. The player can move on to another recording while the
// worker runs. Only the recording that started the job can receive its text.
class Transcript : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(int progress READ progress NOTIFY changed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    Q_PROPERTY(QString model READ model NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(QString agent READ agent NOTIFY changed)
    Q_PROPERTY(QString replyFrom READ replyFrom NOTIFY changed)
    Q_PROPERTY(bool asking READ asking NOTIFY changed)

public:
    Transcript(Backend *backend, SpeechModels *models, const QString &program);
    ~Transcript() override;

    using KeepAwake = std::function<std::shared_ptr<void>()>;
    void setKeepAwake(KeepAwake keepAwake) { m_keepAwake = std::move(keepAwake); }
    void show(const QString &path, double seconds = 0);
    bool available() const { return m_available; }
    bool busy() const { return m_worker; }
    bool running() const { return busy() && m_path == m_job; }
    int progress() const { return m_progress; }
    QString problem() const { return m_problem; }
    QString model() const { return m_model; }
    QVariantList entries() const { return m_reply.isEmpty() ? m_entries : m_reply; }
    QString agent() const { return m_agent; }
    QString replyFrom() const { return m_replyFrom; }
    bool asking() const { return running() && !m_provider.isEmpty(); }
    Q_INVOKABLE void start(const QString &otherLanguage, const QString &myLanguage);
    Q_INVOKABLE void refreshAgent();
    Q_INVOKABLE void ask(const QString &provider, const QString &other, const QString &me,
                         const QString &otherLanguage, const QString &myLanguage);
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void remove();

signals:
    void changed();

private:
    void load();
    void begin(const QString &otherLanguage, const QString &myLanguage, const QString &provider);
    void launch(const QString &program, const QStringList &args, const QByteArray &input = {});
    void send(const QJsonArray &entries);
    void read();
    void complete(int code);
    void stop(const QString &reason);

    Backend *m_backend;
    SpeechModels *m_models;
    QString m_program;
    bool m_available;
    KeepAwake m_keepAwake;
    std::shared_ptr<void> m_awake;

    QString m_path, m_problem, m_model;
    QVariantList m_entries;
    QString m_agent, m_provider, m_replyFrom;
    QVariantList m_reply;
    QJsonObject m_speakers;
    bool m_sending = false;
    qint64 m_duration = 0;

    QProcess *m_worker = nullptr;
    QString m_job, m_jobModel;
    QJsonObject m_source, m_displayedSource;
    qint64 m_jobDuration = 0;
    int m_progress = 0;
    QByteArray m_output;
};
