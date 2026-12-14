#pragma once

#include <QDir>
#include <QString>
#include <optional>

// Both the agent and the optional audio service select the same profile.
struct ModemEndpoints {
    QString control, events, spool, status;
    bool basebandAudio = false;

    static std::optional<ModemEndpoints> load(QString *error, const QDir &root = QDir::root());
    static std::optional<ModemEndpoints> parse(const QByteArray &json, QString *error);
};
