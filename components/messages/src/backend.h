#pragma once

#include <QObject>
#include <QVariantMap>

#include "messagestore.h"
#include "rowsmodel.h"

class PhoneClient;

// The app's state: the conversation list, the open conversation, and the
// actions on them, which go to the phone agent. The store is read again
// whenever the agent says messages changed; nothing is polled.
class ContactBook;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject *conversations READ conversations CONSTANT)
    Q_PROPERTY(QObject *thread READ thread CONSTANT)
    Q_PROPERTY(QString peer READ peer NOTIFY peerChanged)
    Q_PROPERTY(QString peerName READ peerName NOTIFY peerChanged)
    // Whether the open conversation's number is in the contacts.
    Q_PROPERTY(bool peerKnown READ peerKnown NOTIFY peerChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(bool agentAvailable READ agentAvailable NOTIFY agentAvailableChanged)
    Q_PROPERTY(QObject *radio READ radio CONSTANT)
    Q_PROPERTY(bool storeAvailable READ storeAvailable NOTIFY storeAvailableChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    // The window is in front: only then is an open conversation read.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)

public:
    Backend(MessageStore *store, PhoneClient *client, QObject *parent = nullptr);

    QObject *conversations() { return &m_conversations; }
    QObject *thread() { return &m_thread; }
    QString peer() const { return m_peer; }
    QString peerName() const;
    QString filter() const { return m_filter; }
    void setFilter(const QString &filter);
    bool agentAvailable() const;
    QObject *radio() const;
    bool storeAvailable() const { return m_storeAvailable; }
    QString error() const { return m_error; }
    bool active() const { return m_active; }
    void setActive(bool active);

    // Opens a conversation (a peer from the list, or a number typed for a
    // new one); an empty peer closes it.
    Q_INVOKABLE void open(const QString &peer);
    // Sends text to the open conversation; false when there is nothing to send.
    Q_INVOKABLE bool send(const QString &text);
    // Sends text to a number typed in the new-message page, and opens it.
    Q_INVOKABLE bool sendTo(const QString &number, const QString &text);
    Q_INVOKABLE void retry(qlonglong id);
    Q_INVOKABLE void clearError();
    // What text costs: {unicode, parts, used, size}.
    Q_INVOKABLE QVariantMap count(const QString &text) const;
    // A peer as people read it.
    Q_INVOKABLE QString displayName(const QString &peer) const;
    // Names numbers from the contacts app's book; without one, numbers show.
    void setContactBook(ContactBook *book);
    bool peerKnown() const;
    // Opens the contacts app with a new contact holding this number.
    Q_INVOKABLE bool addContact(const QString &number);
    // A typed number, or an empty string when it is not one.
    Q_INVOKABLE QString numberFrom(const QString &text) const;

public slots:
    void reload();

signals:
    void peerChanged();
    void filterChanged();
    void agentAvailableChanged();
    void storeAvailableChanged();
    void errorChanged();
    void activeChanged();

private:
    void fail(const QString &error);
    void markOpenRead();

    MessageStore *m_store;
    PhoneClient *m_client;
    ContactBook *m_book = nullptr;
    RowsModel m_conversations;
    RowsModel m_thread;
    QString m_peer;
    QString m_filter;
    QString m_error;
    bool m_storeAvailable = false;
    bool m_active = false;
};
