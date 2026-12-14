#include "endpoints.h"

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

bool installed(const QDir &root, const QString &name) {
    return root.exists("usr/lib/systemd/system/" + name + ".service") ||
           root.exists("etc/systemd/system/" + name + ".service") ||
           root.exists("run/" + name);
}

bool d211Audio(const QDir &root) {
    QFile ids(root.filePath("proc/device-tree/compatible"));
    return ids.open(QIODevice::ReadOnly) && ids.readAll().split('\0').contains("apple,d211") &&
           root.exists("proc/device-tree/sound/baseband");
}

QJsonObject bundledProfile(const QString &name, bool pcm) {
    return {{"control", "/run/" + name + "/control.sock"},
            {"spool", "/var/lib/" + name + "/incoming-sms"},
            {"status", "/run/" + name + "/status.json"},
            {"audio", pcm ? "d211-pcm" : "external"}};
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

std::optional<ModemEndpoints> ModemEndpoints::load(QString *error, const QDir &root) {
    const QString file = qEnvironmentVariable("PHONE_MODEM_CONFIG",
        QStandardPaths::locate(QStandardPaths::GenericConfigLocation, "phone/modem.json"));
    if (!file.isEmpty() || qEnvironmentVariableIsSet("PHONE_MODEM_CONFIG")) {
        QFile profile(file);
        if (!path(file) || !profile.open(QIODevice::ReadOnly) || profile.size() > 16384) {
            *error = "Cannot read modem profile";
            return {};
        }
        const auto json = profile.read(16384);
        // Old images copied the stock profile into /etc/xdg. Recognize only
        // that exact profile. Explicit file selections and edits take priority.
        if (!qEnvironmentVariableIsSet("PHONE_MODEM_CONFIG") &&
            QJsonDocument::fromJson(json).object() == bundledProfile("d211-cellular", true) &&
            installed(root, "cellular")) {
            return parse(QJsonDocument(bundledProfile("cellular", d211Audio(root))).toJson(), error);
        }
        return parse(json, error);
    }

    // An explicit socket never inherits the bundled spool or microphone.
    QJsonObject defaults;
    if (qEnvironmentVariableIsSet("PHONE_CELLULAR_SOCKET")) {
        defaults["control"] = qEnvironmentVariable("PHONE_CELLULAR_SOCKET");
    } else {
        const bool old = !installed(root, "cellular") && installed(root, "d211-cellular");
        defaults = bundledProfile(old ? "d211-cellular" : "cellular", d211Audio(root));
    }
    if (qEnvironmentVariableIsSet("PHONE_SPOOL"))
        defaults["spool"] = qEnvironmentVariable("PHONE_SPOOL");
    return parse(QJsonDocument(defaults).toJson(), error);
}
