#include "radiostatus.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QJsonDocument>
#include <QJsonObject>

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
    // Older agents have no feature flags. A modern agent publishes only
    // the two booleans relevant to these apps, never raw modem details.
    const auto features = data["capabilities"].toObject();
    const auto flag = features[m_feature == Calls ? "calls" : "sms"];
    m_supported = flag.isUndefined() || flag.toBool();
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
    // The bus starts the Phone window when none is open.
    QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(
        "org.omarchy.PhoneApp", "/org/omarchy/PhoneApp", "org.omarchy.PhoneApp", "ShowSim"));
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
    return !m_supported || m_modem == "offline" || m_modem == "off" || (!m_sim.isEmpty() && m_sim != "ready");
}

QString RadioStatus::unsupported(Feature feature) {
    return feature == Calls ? tr("This service does not support calls") : tr("This service does not support SMS");
}

QString RadioStatus::simPrompt(const QString &state, bool tablet) {
    if (state == "pin")
        return tablet ? tr("Enter the SIM PIN in Mobile Data") : tr("Enter the SIM PIN in Phone settings");
    if (state == "puk")
        return tablet ? tr("Enter the PUK in Mobile Data") : tr("Enter the PUK in Phone settings");
    return {};
}

QString RadioStatus::warning() const {
    if (const QString modem = modemText(m_modem); !modem.isEmpty()) return modem;
    if (m_sim == "pin" || m_sim == "puk") return simPrompt(m_sim, m_tablet);
    if (m_sim == "absent") return tr("No SIM card");
    if (m_sim == "blocked") return tr("SIM blocked. Contact your carrier.");
    if (!m_sim.isEmpty() && m_sim != "ready") return tr("SIM is not ready");
    if (!m_supported) return unsupported(m_feature);
    return {};
}
