#include "radiostatus.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

namespace {
const QString Service = QStringLiteral("org.omarchy.Phone");
const QString Path = QStringLiteral("/org/omarchy/Phone");
}

void RadioStatus::subscribe() {
    QDBusConnection::sessionBus().connect(Service, Path, Service, "RadioChanged", this, SLOT(receive(QString)));
}

void RadioStatus::refresh(bool available) {
    receive({});
    if (!available)
        return;
    const auto call = QDBusMessage::createMethodCall(Service, Path, Service, "RadioState");
    auto *query = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 2000), this);
    connect(query, &QDBusPendingCallWatcher::finished, this, [this, revision = m_revision](auto *w) {
        const QDBusPendingReply<QString> reply = *w;
        w->deleteLater();
        if (reply.isValid() && revision == m_revision)
            receive(reply.value());
    });
}

void RadioStatus::receive(const QString &json) {
    ++m_revision;
    const auto data = QJsonDocument::fromJson(json.toUtf8()).object();
    m_sim = data["sim"].toString();
    m_modem = data["modem"].toString();
    m_id = data["call"].toInt(-1);
    m_bearer = data["bearer"].toString();
    if (m_bearer != "volte" && m_bearer != "wificalling")
        m_bearer.clear();
    emit changed();
}

void RadioStatus::openSettings() const {
    if (!canUnlock())
        return;
    const QString shell = QStringLiteral("/usr/share/omarchy/shell");
    QStringList args{"ipc", "-p", shell, "call"};
    if (QFileInfo::exists(shell + "/plugins/panels/cellular/Standalone.qml"))
        args << "mobile.data" << "open";
    else
        args << "omarchy.controlcenter" << "page" << "mobile.data";
    QProcess::startDetached("/usr/bin/quickshell", args);
}

QString RadioStatus::modemText(const QString &state) {
    if (state == "starting") return tr("The modem is starting");
    if (state == "restarting") return tr("The modem is restarting");
    if (state == "silent") return tr("The modem does not answer");
    if (state == "dead") return tr("The modem does not respond. Restart the phone.");
    if (state == "off") return tr("No supported modem found");
    // Only the agent says this, when it cannot reach the service.
    if (state == "offline") return tr("The cellular service is not running");
    return {};
}

bool RadioStatus::blocked() const {
    // A silent modem can still leave Wi-Fi Calling. The service decides then.
    return m_modem == "offline" || m_modem == "off" || (!m_sim.isEmpty() && m_sim != "ready");
}

QString RadioStatus::warning() const {
    if (const QString modem = modemText(m_modem); !modem.isEmpty()) return modem;
    if (m_sim == "pin") return tr("Enter the SIM PIN in Mobile Data");
    if (m_sim == "puk") return tr("Enter the PUK in Mobile Data");
    if (m_sim == "absent") return tr("No SIM card");
    if (m_sim == "blocked") return tr("SIM blocked. Contact your carrier.");
    if (!m_sim.isEmpty() && m_sim != "ready") return tr("SIM is not ready");
    return {};
}
