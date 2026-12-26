#pragma once

#include <QString>
#include <QStringList>

class ContactBook;

// Which calls are recorded without being asked: "recording" in settings.json.
// The window writes it and the agent reads it for every call.
struct RecordingRules {
    enum Mode { Off, All, Only, Except };
    // The people a mode speaks of, by their keys in the contact book, and
    // whether numbers of nobody in the book belong to them.
    struct People {
        QStringList keys;
        bool unknown = false;
    };
    Mode mode = Off;
    People only, except;
    // The user has read that a recording may need the other side's consent.
    bool noticed = false;

    static RecordingRules load(const QString &settings);
    bool save(const QString &settings) const;
    static QString name(Mode mode);
    static Mode modeNamed(const QString &name);

    // A hidden number is nobody's.
    bool covers(const QString &number, const ContactBook &book) const;
};
