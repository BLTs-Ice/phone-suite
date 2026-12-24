#pragma once

#include <QByteArray>
#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

class QLocalSocket;

// The SIM's PIN: entering it, turning it on or off, changing it, and the PUK.
// The digits go from here to the service's private socket and nowhere else:
// not to QML, D-Bus, the agent, a command line or a log. The service first
// gives a single-use token for the operation, tied to the card, its state and
// the attempts left. Nothing is ever sent twice.
class SimSecurity : public QObject {
    Q_OBJECT
    // The service can manage the PIN, and the card is in a state for it.
    Q_PROPERTY(bool available READ available NOTIFY changed)
    // Nothing else, such as a call, occupies the modem.
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    // "ready", "pin", "puk", or why the card cannot be used.
    Q_PROPERTY(QString lock READ lock NOTIFY changed)
    // The card asks for its PIN when it starts.
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    // "menu", "checking", "entry", "sending" or "result".
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    // "unlock", "unblock", "enable", "disable" or "change".
    Q_PROPERTY(QString action READ action NOTIFY changed)
    // What to type now: "current", "puk", "new" or "repeat".
    Q_PROPERTY(QString field READ field NOTIFY changed)
    Q_PROPERTY(int digits READ digits NOTIFY changed)
    Q_PROPERTY(int attempts READ attempts NOTIFY changed)
    Q_PROPERTY(bool complete READ complete NOTIFY changed)
    Q_PROPERTY(bool last READ last NOTIFY changed)
    // "done", "pending", "uncertain", "failed", "stale" or "mismatch".
    Q_PROPERTY(QString result READ result NOTIFY changed)
    // The state is followed only while a page shows it.
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY changed)

public:
    explicit SimSecurity(const QString &socket = {}, const QString &status = {}, QObject *parent = nullptr);
    ~SimSecurity() override;

    bool available() const;
    bool ready() const;
    QString lock() const { return m_lock; }
    bool enabled() const { return m_enabled; }
    QString phase() const { return m_phase; }
    QString action() const { return m_action; }
    QString field() const;
    int digits() const { return int(m_digits.size()); }
    int attempts() const { return m_attempts; }
    bool complete() const;
    bool last() const { return !multiple() || m_step == 2; }
    QString result() const { return m_result; }
    bool watching() const { return m_watching; }
    void setWatching(bool on);

    // Asks the window to show the page.
    void request() { emit requested(); }

    // Opens the page: a locked card goes straight to its code.
    Q_INVOKABLE void open();
    Q_INVOKABLE void begin(const QString &action);
    Q_INVOKABLE void press(const QString &digit);
    Q_INVOKABLE void erase();
    Q_INVOKABLE void proceed();
    // Forgets what was typed and goes back to the menu.
    Q_INVOKABLE void cancel();

signals:
    void changed();
    void requested();

private:
    bool multiple() const { return m_action == "unblock" || m_action == "change"; }
    void read();
    void forget();
    void finish(const QString &result);
    void send(const QByteArray &line);
    void handle(const QJsonObject &reply);
    void drop();

    QString m_socket, m_status;
    QFileSystemWatcher m_watcher;
    QTimer m_reread, m_expiry, m_deadline;
    QLocalSocket *m_wire = nullptr;
    bool m_watching = false;

    QJsonObject m_state;
    QString m_lock;
    bool m_enabled = false;

    QString m_phase = QStringLiteral("menu"), m_action, m_result;
    QByteArray m_token, m_digits, m_first, m_second;
    int m_attempts = 0, m_step = 0;
};
