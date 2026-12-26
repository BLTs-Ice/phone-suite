#pragma once

#include <QDateTime>
#include <QDeadlineTimer>
#include <QMap>
#include <QObject>

class ContactBook;
#include <QTimer>

#include "callstore.h"
#include "rowsmodel.h"

class KeyTones;
class PhoneClient;

// The phone window's state: the number being typed, the call log, and the
// call in progress as the agent reports it. Calls are placed, answered and
// ended by the agent; the window only asks.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString entry READ entry NOTIFY entryChanged)
    Q_PROPERTY(QObject *recents READ recents CONSTANT)
    Q_PROPERTY(QObject *contacts READ contacts CONSTANT)
    Q_PROPERTY(bool agentAvailable READ agentAvailable NOTIFY agentAvailableChanged)
    Q_PROPERTY(QObject *radio READ radio CONSTANT)
    Q_PROPERTY(bool voiceActive READ voiceActive NOTIFY voiceActiveChanged)
    Q_PROPERTY(bool audioReady READ audioReady NOTIFY voiceActiveChanged)
    Q_PROPERTY(bool muted READ muted NOTIFY voiceActiveChanged)
    Q_PROPERTY(bool speaker READ speaker NOTIFY voiceActiveChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    // The call shown full screen: the one a person most needs to see.
    Q_PROPERTY(bool inCall READ inCall NOTIFY callChanged)
    Q_PROPERTY(int callId READ callId NOTIFY callChanged)
    Q_PROPERTY(QString callState READ callState NOTIFY callChanged)
    Q_PROPERTY(QString callDirection READ callDirection NOTIFY callChanged)
    Q_PROPERTY(QString callNumber READ callNumber NOTIFY callChanged)
    Q_PROPERTY(QString callName READ callName NOTIFY callChanged)
    Q_PROPERTY(QString callPhoto READ callPhoto NOTIFY callChanged)
    // When the call was connected (ms since the epoch), 0 before.
    Q_PROPERTY(double callSince READ callSince NOTIFY callChanged)
    // Tones sent during this call, shown above its keypad.
    Q_PROPERTY(QString tones READ tones NOTIFY tonesChanged)

public:
    // tones: the keypad's sound on the speaker; none in tests.
    Backend(CallStore *store, PhoneClient *client, KeyTones *tones = nullptr, QObject *parent = nullptr);

    QString entry() const { return m_entry; }
    QObject *recents() { return &m_recents; }
    QObject *contacts() { return &m_contacts; }
    Q_INVOKABLE void filterContacts(const QString &text);
    Q_INVOKABLE QVariantMap contact(const QString &key) const;
    Q_INVOKABLE bool editContact(const QString &key);
    Q_INVOKABLE bool message(const QString &number);
    bool agentAvailable() const;
    QObject *radio() const;
    bool voiceActive() const;
    bool audioReady() const;
    bool muted() const;
    bool speaker() const;
    Q_INVOKABLE void setMuted(bool on);
    Q_INVOKABLE void setSpeaker(bool on);
    QString error() const { return m_error; }
    bool inCall() const { return m_shown >= 0; }
    int callId() const { return m_shown; }
    QString callState() const;
    QString callDirection() const;
    QString callNumber() const;
    QString callName() const { return displayName(callNumber()); }
    QString callPhoto() const { return photoFor(callNumber()); }
    QString photoFor(const QString &number) const;
    double callSince() const;
    QString tones() const { return m_tones; }

    // The keypad: a digit, '*', '#' or '+'.
    Q_INVOKABLE void press(const QString &key);
    Q_INVOKABLE void backspace();
    Q_INVOKABLE void clearEntry();
    // Puts a number on the keypad, keeping only what can be dialled.
    void setEntry(const QString &number);
    // Calls the typed number; false when there is none, or it can't be called.
    Q_INVOKABLE bool callEntry();
    Q_INVOKABLE bool call(const QString &number);
    Q_INVOKABLE void answer();
    Q_INVOKABLE void hangUp();
    // A tone during a call (DTMF).
    Q_INVOKABLE void tone(const QString &key);
    Q_INVOKABLE void clearError();
    Q_INVOKABLE QString displayName(const QString &peer) const;
    // Names numbers from the contacts app's book; without one, numbers show.
    void setContactBook(ContactBook *book);
    // Opens the contacts app with a new contact holding this number.
    Q_INVOKABLE bool addContact(const QString &number);
    // The cellular service does not support emergency dialling.
    Q_INVOKABLE static bool isEmergency(const QString &number);

public slots:
    void reloadRecents();
    void callEvent(int id, const QString &direction, const QString &state, const QString &number);

signals:
    void entryChanged();
    void keypadRequested();
    void contactBookChanged();
    void agentAvailableChanged();
    void voiceActiveChanged();
    void errorChanged();
    void callChanged();
    void tonesChanged();

private:
    struct Call {
        QString direction, state, number;
        QDateTime since;
    };
    void fail(const QString &error);
    void audioResult(int id, bool ok);
    void showCurrent();
    void syncCalls();
    void reloadContacts();

    CallStore *m_store;
    PhoneClient *m_client;
    KeyTones *m_keyTones;
    RowsModel m_recents;
    RowsModel m_contacts;
    QString m_contactFilter;
    bool m_contactsOpened = false;
    QString m_entry;
    ContactBook *m_book = nullptr;
    QString m_error;
    QString m_tones;
    QMap<int, Call> m_calls;
    QDeadlineTimer m_dialGuard{0};
    // The ended call stays on screen a moment, so "Call ended" can be read.
    int m_shown = -1;
    Call m_ended;
    QTimer m_endedTimer;
};
