#include "earscreen.h"

#include "proximity.h"

EarScreen::EarScreen(const Proximity *proximity, const QString &program, QObject *parent)
    : QObject(parent), m_proximity(proximity) {
    m_control.setProgram(program);
    m_control.setStandardInputFile(QProcess::nullDevice());
    m_control.setStandardOutputFile(QProcess::nullDevice());
    m_control.setStandardErrorFile(QProcess::nullDevice());
    m_again.setInterval(1000);
    m_again.setSingleShot(true);
    connect(&m_again, &QTimer::timeout, this, &EarScreen::ask);
    connect(proximity, &Proximity::coveredChanged, this, &EarScreen::ask);
    connect(&m_control, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (m_proximity->covered() != m_near)
            ask();
        else if (m_near && status == QProcess::NormalExit && code == 0)
            m_again.start();
    });
}

// One request at a time: a "near" that arrives after the "far" would darken
// the screen in the user's hand.
void EarScreen::ask() {
    if (m_control.state() != QProcess::NotRunning)
        return;
    m_again.stop();
    if (!m_proximity->covered() && !m_near)
        return;
    m_near = m_proximity->covered();
    m_control.setArguments({m_near ? QStringLiteral("near") : QStringLiteral("far")});
    m_control.start();
}
