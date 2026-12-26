#include "settingsfile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

QString SettingsFile::path(const QString &path) {
    return path.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/phone/settings.json" : path;
}

QJsonObject SettingsFile::read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.read(4 << 20)).object() : QJsonObject();
}

bool SettingsFile::write(const QString &path, const QString &key, const QJsonValue &value) {
    QJsonObject settings = read(path);
    settings[key] = value;
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(settings).toJson()) > 0 && file.commit();
}
