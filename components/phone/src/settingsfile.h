#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QString>

// ~/.config/phone/settings.json: the choices made in the window. The window
// is the only writer. The agent reads it when a call needs an answer.
namespace SettingsFile {
// Empty means the user's own file.
QString path(const QString &path = {});
QJsonObject read(const QString &path);
// Changes one entry and keeps the others.
bool write(const QString &path, const QString &key, const QJsonValue &value);
}
