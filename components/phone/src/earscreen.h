#pragma once

#include <QObject>
#include <QProcess>
#include <QTimer>

class Proximity;

// Asks Omarchy A's power service, the owner of the screen, to turn the panel
// and its touch off while the phone is at the ear. The service forgets a
// request after three seconds, so that an app that crashed leaves no dark
// screen; it is repeated for as long as it holds. Where the service is missing
// or doesn't know the request, the black cover in the window does the work
// alone, and it is not asked again until the phone is back at the ear.
class EarScreen : public QObject {
    Q_OBJECT

public:
    explicit EarScreen(const Proximity *proximity,
                       const QString &program = QStringLiteral("/usr/libexec/omarchy-powerctl"),
                       QObject *parent = nullptr);

private:
    void ask();

    const Proximity *m_proximity;
    QProcess m_control;
    QTimer m_again;
    bool m_near = false; // what the service was last told
};
