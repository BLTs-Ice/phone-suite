#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <functional>
#include <memory>

#include "recordingrules.h"
#include "rowsmodel.h"
#include "speechmodels.h"
#include "transcript.h"

class Backend;
class CallStore;
class ContactBook;
class PhoneClient;
class QProcess;

// Recordings of calls as the window shows them: the one being made, the rules
// for making them, the list, and the one that plays. The agent records.
class Recordings : public QObject {
    Q_OBJECT
    // Whether this phone can record.
    Q_PROPERTY(bool available READ available NOTIFY callChanged)
    // The recording of the call on screen: "", "armed", "starting",
    // "recording" or "paused"; when it began, less any pause (ms since the
    // epoch, 0 unless it runs); and how long it was at the last change.
    Q_PROPERTY(QString callState READ callState NOTIFY callChanged)
    Q_PROPERTY(double callSince READ callSince NOTIFY callChanged)
    Q_PROPERTY(double callSeconds READ callSeconds NOTIFY callChanged)

    // "off", "all", "only" or "except".
    Q_PROPERTY(QString automatic READ automatic NOTIFY rulesChanged)
    // The people that "only" or "except" is about, by their contact keys.
    Q_PROPERTY(QStringList chosen READ chosen NOTIFY rulesChanged)
    Q_PROPERTY(int chosenCount READ chosenCount NOTIFY rulesChanged)
    Q_PROPERTY(bool unknownChosen READ unknownChosen NOTIFY rulesChanged)
    // The user has read what the law may ask for.
    Q_PROPERTY(bool noticed READ noticed NOTIFY rulesChanged)
    Q_PROPERTY(bool unsaved READ unsaved NOTIFY rulesChanged)

    Q_PROPERTY(SpeechModels *models READ models CONSTANT)
    Q_PROPERTY(Transcript *transcript READ transcript CONSTANT)
    Q_PROPERTY(QObject *all READ all CONSTANT)
    // What covers the tabs: "", "list" (of one person or call) or "player".
    Q_PROPERTY(QString view READ view NOTIFY viewChanged)
    Q_PROPERTY(QObject *listed READ listed CONSTANT)
    Q_PROPERTY(QString title READ title NOTIFY viewChanged)
    Q_PROPERTY(QVariantMap current READ current NOTIFY viewChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playerChanged)
    Q_PROPERTY(double position READ position NOTIFY playerChanged)
    Q_PROPERTY(double length READ length NOTIFY playerChanged)
    Q_PROPERTY(double speed READ speed NOTIFY playerChanged)
    // What came of the last action on the current one.
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY messageChanged)

public:
    // Empty paths are the user's own settings and the installed player.
    Recordings(CallStore *store, PhoneClient *client, Backend *backend, const QString &settings = {},
               const QString &program = {}, QObject *parent = nullptr);
    ~Recordings() override;

    void setContactBook(ContactBook *book);
    using KeepAwake = std::function<std::shared_ptr<void>()>;
    void setKeepAwake(KeepAwake keepAwake) { m_keepAwake = std::move(keepAwake); }
    void setDownloads(const QString &directory) { m_downloads = directory; }

    bool available() const { return m_available; }
    QString callState() const;
    double callSince() const;
    double callSeconds() const;
    // Records the call on screen, or stops that.
    Q_INVOKABLE void toggle();

    QString automatic() const { return RecordingRules::name(m_rules.mode); }
    QStringList chosen() const { return people().keys; }
    int chosenCount() const;
    bool unknownChosen() const { return people().unknown; }
    bool noticed() const { return m_rules.noticed; }
    bool unsaved() const { return m_unsaved; }
    Q_INVOKABLE void setAutomatic(const QString &mode);
    Q_INVOKABLE void setChosen(const QString &contact, bool on);
    Q_INVOKABLE void setUnknownChosen(bool on);
    Q_INVOKABLE void acceptNotice();

    SpeechModels *models() { return &m_models; }
    Transcript *transcript() { return &m_transcript; }
    QObject *all() { return &m_all; }
    QObject *listed() { return &m_listed; }
    Q_INVOKABLE int countFor(const QVariantList &phones) const;
    // The recordings of a person, or of a call. A single one opens at once.
    Q_INVOKABLE void showPerson(const QString &name, const QVariantList &phones);
    void showNumbers(const QStringList &numbers);
    Q_INVOKABLE void showCall(double call);
    Q_INVOKABLE void open(double recording);
    Q_INVOKABLE void back();
    Q_INVOKABLE void close();
    QString view() const;
    QString title() const { return m_title; }
    QVariantMap current() const { return m_current; }

    bool playing() const { return m_player; }
    double position() const { return m_position; }
    double length() const { return m_length; }
    double speed() const { return m_speed; }
    Q_INVOKABLE void playOrPause();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void nextSpeed();
    Q_INVOKABLE void remove();
    // Copies the current one to Downloads, under the person's name.
    Q_INVOKABLE void copy();
    QString message() const { return m_message; }
    bool failed() const { return m_failed; }

signals:
    void callChanged();
    void rulesChanged();
    void listChanged();
    void viewChanged();
    void playerChanged();
    void messageChanged();

private:
    struct Running {
        QString state;
        double seconds = 0, since = 0;
    };
    RecordingRules::People &people();
    const RecordingRules::People &people() const { return const_cast<Recordings *>(this)->people(); }
    void setState(const QString &json);
    void save();
    void reload();
    void showList();
    void play();
    void say(const QString &message, bool failed = false);

    CallStore *m_store;
    PhoneClient *m_client;
    Backend *m_backend;
    ContactBook *m_book = nullptr;
    QString m_settings, m_program, m_downloads;
    KeepAwake m_keepAwake;
    SpeechModels m_models;
    Transcript m_transcript;

    bool m_available = false;
    QHash<int, Running> m_calls;
    RecordingRules m_rules;
    bool m_unsaved = false;

    RowsModel m_all, m_listed;
    QList<QVariantMap> m_rows;
    // What the list is about: a call, or numbers.
    double m_call = 0;
    QStringList m_peers;
    QString m_title;
    QVariantMap m_current;

    QProcess *m_player = nullptr;
    std::shared_ptr<void> m_awake;
    double m_position = 0, m_length = 0, m_speed = 1;
    QString m_message;
    bool m_failed = false;
};
