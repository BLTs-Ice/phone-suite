#pragma once

#include <QDBusAbstractAdaptor>
#include <QObject>

// org.omarchy.PhoneApp: the phone window's one name on the session bus. The
// first window takes it; a second start asks the first to show itself and
// quits. The agent calls Show on an incoming call, and the bus starts the
// window when none is open (share/org.omarchy.PhoneApp.service).
class AppService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.omarchy.PhoneApp")

public:
    using QObject::QObject;

    // False when another window already has the name; it has been asked to
    // show, with this number on its keypad when one is given.
    // Or, with sim, the page for the SIM's PIN.
    bool claim(const QString &number = QString(), bool sim = false);
    // The number a start was given, if any: `phone NUMBER` or a tel: link.
    static QString numberFrom(const QStringList &arguments);

public slots:
    Q_SCRIPTABLE void Show();
    // Shows the window with the number on the keypad, to call with one press:
    // a tel: link from another app never dials by itself.
    Q_SCRIPTABLE void Dial(const QString &number);
    // Calls the number at once (the contacts app's Call button: the user has
    // already chosen to call) and shows the call screen.
    Q_SCRIPTABLE void Call(const QString &number);
    // Shows the page for the SIM's PIN: Messages and the Mobile Data panel ask
    // for it when the card is locked.
    Q_SCRIPTABLE void ShowSim();
    // Shows the recorded calls with these numbers, for the contacts app.
    Q_SCRIPTABLE void ShowRecordings(const QStringList &numbers);

signals:
    void showRequested();
    void dialRequested(const QString &number);
    void callRequested(const QString &number);
    void simRequested();
    void recordingsRequested(const QStringList &numbers);
};
