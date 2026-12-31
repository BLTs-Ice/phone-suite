#pragma once

#include <QDBusContext>
#include <QDeadlineTimer>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QQueue>
#include <QSet>
#include <QTimer>
#include <functional>

#ifndef SMS_AGENT_ONLY
#include "dialplan.h"
#endif

class Modem;
struct ModemReply;
struct ModemRequest;
class CallRecorder;
class Notifier;
class Ringer;
class Store;

// `phone agent`: the user's side of the cellular service. It moves incoming
// messages from the service into the store (and only then lets the
// service delete them), keeps the call log, notifies and rings, and offers
// org.omarchy.Phone on the session bus for the apps. Nothing it logs carries
// a number or a message's text.
class Agent : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.omarchy.Phone")

public:
    Agent(Store *store, Modem *link, Notifier *notifier, Ringer *ringer, const QString &spool,
          QObject *parent = nullptr, bool allowCalls = true);

    // Registers org.omarchy.Phone; false when another agent has it.
    bool registerOnBus();
    void start();

    // How an incoming call is put on screen: asks the phone window to show
    // itself, and says whether it did. By default org.omarchy.PhoneApp.Show,
    // which the bus starts the window for; tests replace it.
    using WindowOpener = std::function<void(std::function<void(bool shown)>)>;
    void setWindowOpener(WindowOpener opener) { m_openWindow = std::move(opener); }
    // How an incoming call lights the screen. The service only wakes the phone.
    void setScreenLight(std::function<void()> light) { m_lightScreen = std::move(light); }
    // How a number is named in notifications: by default the number itself;
    // the agent names it from the contacts app's book.
    using Namer = std::function<QString(const QString &number)>;
    void setNamer(Namer namer) { m_name = std::move(namer); }
    // Records calls: those this rule covers, and those the user asks for.
    using RecordRule = std::function<bool(const QString &number)>;
    void setRecorder(CallRecorder *recorder, RecordRule rule);
    // The status file of a service that does not send its status as events.
    void setStatusPath(const QString &path) { m_statusPath = path; }
    // How long after a card was pushed in to look at it, and how long a
    // service may be gone before its calls are given up.
    void setDelays(int trayMs, int goneMs) {
        m_trayCheck.setInterval(trayMs);
        m_gone.setInterval(goneMs);
    }

public slots:
    // Queues text to number; returns the message's id in the store at once.
    Q_SCRIPTABLE qlonglong SendSms(const QString &number, const QString &text);
    // Sends a failed message again, as the same message.
    Q_SCRIPTABLE bool RetrySms(qlonglong id);
    // Marks a conversation read once the user has seen it.
    Q_SCRIPTABLE void MarkRead(const QString &peer);
    Q_SCRIPTABLE QString RadioState() const;
#ifndef SMS_AGENT_ONLY
    Q_SCRIPTABLE QString Dial(const QString &number);
    Q_SCRIPTABLE QString Answer();
    // Without an ID, the most urgent call.
    Q_SCRIPTABLE QString HangUp();
    Q_SCRIPTABLE QString HangUp(int id);
    Q_SCRIPTABLE QString SendDtmf(const QString &digits);
    // The calls in progress, as JSON: [{id, direction, state, number}].
    Q_SCRIPTABLE QString Calls() const;
    // Records this call from now on, or from the moment it is answered.
    Q_SCRIPTABLE void SetRecording(int id, bool on);
    // As JSON: {available, calls: [{id, state, seconds}]}, where the state is
    // "armed" (not answered yet), "starting", "recording" or "paused".
    Q_SCRIPTABLE QString RecordingState() const;
    Q_SCRIPTABLE bool DeleteRecording(qlonglong id);
    // How many recordings there are of calls with these numbers.
    Q_SCRIPTABLE int RecordingCount(const QStringList &numbers) const;

#endif
    void scanSpool();

signals:
    Q_SCRIPTABLE void MessagesChanged(qlonglong id);
    Q_SCRIPTABLE void RadioChanged(const QString &state);
#ifndef SMS_AGENT_ONLY
    Q_SCRIPTABLE void CallStateChanged(int id, const QString &direction, const QString &state, const QString &number);
    Q_SCRIPTABLE void RecordingChanged(const QString &state);
    // One was added or deleted.
    Q_SCRIPTABLE void RecordingsChanged();
#endif

private:
    struct Call {
        qint64 row = 0;
        QString direction, state, number;
        bool answered = false;
        // Wanted by the rule, until the user says otherwise.
        bool record = false, asked = false;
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
    void applyCapabilities(const QJsonObject &capabilities);
    QString unavailable() const;
    void setModem(const QString &state);
    void checkCard();
    void applyStatus(const QJsonObject &status);
    void updateBearer(int id, const QString &bearer);
    void watchCall(bool active);
    QJsonObject snapshot() const;
    void connectedChanged(bool connected);
    void settle();
    void finishCall(int id);
    void applyRecording(int id);
    void recordingInterrupted(int id, bool kept, const QString &reason);
    void endCall(int id, Call &call);
    void sendNext();
    void readNext();
    bool store(const QString &name, const QJsonObject &record);
    static QString explain(const ModemReply &reply, const ModemRequest &request, bool tablet = false);
    // Runs a service command for a D-Bus caller and answers it when done.
    QString forward(const ModemRequest &operation);

    Store *m_store;
    Modem *m_link;
    Notifier *m_notifier;
    Ringer *m_ringer;
    QString nameOf(const QString &number) const;

    WindowOpener m_openWindow;
    Namer m_name;
    std::function<void()> m_lightScreen;
    CallRecorder *m_recorder = nullptr;
    RecordRule m_recordRule;
    QString m_spool;
    QString m_statusPath, m_sim, m_modem, m_bearer;
#ifndef SMS_AGENT_ONLY
    DialPlan m_dialPlan;
#endif
    // A tablet can use the same SMS service without exposing phone calls.
    const bool m_allowCalls;
    bool m_callsSupported, m_smsSupported = true;
    int m_bearerId = -1;
    enum Presence { Unset, Empty, Present };
    Presence m_presence = Unset;
    QTimer m_trayCheck;
    qint64 m_trayNotice = 0;
    QFileSystemWatcher m_callWatch;
    QHash<int, Call> m_calls;
    // The calls from before the connection was lost. The modem goes on with
    // them when the service crashes, and the next instance reports them again.
    QSet<int> m_held;
    QTimer m_gone;
    QStringList m_records; // waiting at the service
    QTimer m_readAgain;
    bool m_reading = false;
    QDeadlineTimer m_dialGuard{0};
    QQueue<Outgoing> m_outbox;
    bool m_sending = false;
    bool m_scanning = false;
    bool m_rescan = false;
};
