#include "endpoints.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <sys/un.h>

namespace {
bool path(const QString &value) {
    return QDir::isAbsolutePath(value) && value.startsWith('/') && !value.contains(QChar::Null)
           && value == QDir::cleanPath(value) && value.size() > 1;
}

bool socketPath(const QString &name) {
    return path(name) && size_t(QFile::encodeName(name).size()) < sizeof(sockaddr_un::sun_path);
}
} // namespace

std::optional<ModemEndpoints> ModemEndpoints::parse(const QByteArray &json, QString *error) {
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    const QStringList keys{"control", "events", "spool", "status", "audio"};
    for (auto it = o.begin(); it != o.end(); ++it) {
        if (!keys.contains(it.key()) || !it.value().isString()) {
            *error = "Unknown modem profile key or invalid field type";
            return {};
        }
    }
    ModemEndpoints ep;
    ep.control = o["control"].toString();
    ep.events = o["events"].toString(ep.control);
    ep.spool = o["spool"].toString();
    ep.status = o["status"].toString();
    const QString audio = o["audio"].toString("external");
    ep.basebandAudio = audio == "d211-pcm";
    if (!socketPath(ep.control) || !socketPath(ep.events) ||
        (o.contains("spool") && !path(ep.spool)) ||
        ((o.contains("status") || ep.basebandAudio) && !path(ep.status)) ||
        (!ep.basebandAudio && audio != "external")) {
        *error = "Invalid modem endpoints or audio provider";
        return {};
    }
    return ep;
}

std::optional<ModemEndpoints> ModemEndpoints::load(QString *error) {
    const QString file = qEnvironmentVariable("PHONE_MODEM_CONFIG",
        QStandardPaths::locate(QStandardPaths::GenericConfigLocation, "phone/modem.json"));
    if (!file.isEmpty() || qEnvironmentVariableIsSet("PHONE_MODEM_CONFIG")) {
        QFile profile(file);
        if (!path(file) || !profile.open(QIODevice::ReadOnly) || profile.size() > 16384) {
            *error = "Cannot read modem profile";
            return {};
        }
        return parse(profile.read(16384), error);
    }

    // Legacy installations predate the profile. Never attach an alternative
    // control socket to the old modem's spool or microphone by inheritance.
    QJsonObject defaults;
    if (qEnvironmentVariableIsSet("PHONE_CELLULAR_SOCKET")) {
        defaults["control"] = qEnvironmentVariable("PHONE_CELLULAR_SOCKET");
    } else {
        defaults["control"] = "/run/d211-cellular/control.sock";
        defaults["spool"] = "/var/lib/d211-cellular/incoming-sms";
        defaults["status"] = "/run/d211-cellular/status.json";
        defaults["audio"] = "d211-pcm";
    }
    if (qEnvironmentVariableIsSet("PHONE_SPOOL"))
        defaults["spool"] = qEnvironmentVariable("PHONE_SPOOL");
    return parse(QJsonDocument(defaults).toJson(), error);
}
