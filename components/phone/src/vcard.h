#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// One contact, as a vCard (RFC 6350) holds it. Only what the app shows and
// edits is parsed; every other property is kept as it came, so editing a
// contact from Google or Outlook never drops what this app doesn't know.
struct Contact {
    struct Field {
        QString type;  // "cell", "work", "home", ... or empty
        QString value; // a number as typed, or an address
        bool operator==(const Field &other) const { return type == other.type && value == other.value; }
    };

    QString uid;
    QString name;   // FN: the name as shown
    QString given;  // N: given and family name, when the card splits them
    QString family;
    QList<Field> phones;
    QList<Field> emails;
    QString organization;
    QString birthday; // as the card writes it: 1990-04-12, --04-12, ...
    QString note;
    QStringList other; // the properties not parsed above, as unfolded lines

    bool operator==(const Contact &other) const;

    // The name to show: FN, else given and family, else the first number or
    // address.
    QString displayName() const;
};

namespace VCard {

// Every card in text (one file may hold several); unreadable ones are skipped.
QList<Contact> parse(const QString &text);
// One card, version 4.0, lines folded at 75 octets and ended with CRLF.
QString write(const Contact &contact);

} // namespace VCard
