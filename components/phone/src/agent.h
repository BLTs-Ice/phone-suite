#pragma once

#include <QDBusContext>
#include <QDeadlineTimer>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QQueue>
#include <QTimer>
#include <functional>

class Modem;
struct ModemRequest;
class Notifier;
class Ringer;
class Store;

// `phone agent`: the user's side of the cellular service. It moves incoming
// messages from the service's spool into the store (and only then lets the
// service delete them), keeps the call log, notifies and rings, and offers
// org.omarchy.Phone on the session bus for the apps. Nothing it logs carries
// a number or a message's text.
class Agent : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.omarchy.Phone")

public:
    Agent(Store *store, Modem *link, Notifier *notifier, Ringer *ringer, const QString &spool,
          QObject *parent = nullptr);

    // Registers org.omarchy.Phone; false when another agent has it.
    bool registerOnBus();
    void start();

    // How an incoming call is put on screen: asks the phone window to show
    // itself, and says whether it did. By default org.omarchy.PhoneApp.Show,
    // which the bus starts the window for; tests replace it.
    using WindowOpener = std::function<void(std::function<void(bool shown)>)>;
    void setWindowOpener(WindowOpener opener) { m_openWindow = std::move(opener); }
    // How a number is named in notifications: by default the number itself;
    // the agent names it from the contacts app's book.
    using Namer = std::function<QString(const QString &number)>;
    void setNamer(Namer namer) { m_name = std::move(namer); }
    void setStatusPath(const QString &path, int traySettleMs = 16000) {
        m_statusPath = path;
        m_trayCheck.setInterval(traySettleMs);
    }

public slots:
    // Queues text to number; returns the message's id in the store at once.
    Q_SCRIPTABLE qlonglong SendSms(const QString &number, const QString &text);
    // Sends a failed message again, as the same message.
    Q_SCRIPTABLE bool RetrySms(qlonglong id);
    // Marks a conversation read once the user has seen it.
    Q_SCRIPTABLE void MarkRead(const QString &peer);
    Q_SCRIPTABLE QString Dial(const QString &number);
    Q_SCRIPTABLE QString Answer();
    Q_SCRIPTABLE QString HangUp();
    Q_SCRIPTABLE QString SendDtmf(const QString &digits);
    // The calls in progress, as JSON: [{id, direction, state, number}].
    Q_SCRIPTABLE QString Calls() const;
    Q_SCRIPTABLE QString RadioState() const;

    void scanSpool();

signals:
    Q_SCRIPTABLE void MessagesChanged(qlonglong id);
    Q_SCRIPTABLE void RadioChanged(const QString &state);
    Q_SCRIPTABLE void CallStateChanged(int id, const QString &direction, const QString &state, const QString &number);

private:
    struct Call {
        qint64 row = 0;
        QString direction, state, number;
        bool answered = false;
    };
    struct Outgoing {
        qint64 id;
        QString number, text;
    };

    void callEvent(const QJsonObject &event);
    void simEvent(const QJsonObject &event);
    void setSim(const QString &state, bool baseline = false);
    void clearOutbox();
    bool simUnavailable() const;
    void updateBearer(int id, const QString &bearer);
    void watchCall(bool active);
    QJsonObject snapshot() const;
    void endCall(int id, Call &call);
    void sendNext();
    // Runs a service command for a D-Bus caller and answers it when done.
    QString forward(const ModemRequest &operation);

    Store *m_store;
    Modem *m_link;
    Notifier *m_notifier;
    Ringer *m_ringer;
    QString nameOf(const QString &number) const;

    WindowOpener m_openWindow;
    Namer m_name;
    QString m_spool;
    QString m_statusPath, m_sim, m_bearer;
    int m_bearerId = -1;
    enum Presence { Unset, Empty, Present };
    Presence m_presence = Unset;
    QTimer m_trayCheck;
    qint64 m_trayNotice = 0;
    QFileSystemWatcher m_callWatch;
    QHash<int, Call> m_calls;
    QDeadlineTimer m_dialGuard{0};
    QQueue<Outgoing> m_outbox;
    bool m_sending = false;
    bool m_scanning = false;
    bool m_rescan = false;
};
