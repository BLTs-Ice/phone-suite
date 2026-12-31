#pragma once

#include <QVariantMap>

#include "contactbook.h"
#include "contactphoto.h"
#include "phonenumber.h"

// The same card is shown by Contacts and the Phone address book. The key
// identifies an account and UID, even for two people with the same name.
inline QVariantMap contactDetails(const ContactBook::Entry *entry) {
    if (!entry)
        return {};
    const auto fields = [](const QList<Contact::Field> &items, bool phones) {
        QVariantList result;
        for (const auto &field : items) {
            const QString display = phones ? PhoneNumber::display(PhoneNumber::dialString(field.value)) : field.value;
            result << QVariantMap{{"type", field.type}, {"value", field.value}, {"display", display}};
        }
        return result;
    };
    const auto &c = entry->contact;
    return {{"key", entry->key()}, {"name", c.displayName()}, {"photo", ContactPhoto::property(c)},
            {"given", c.given}, {"family", c.family}, {"phones", fields(c.phones, true)},
            {"emails", fields(c.emails, false)}, {"organization", c.organization},
            {"birthday", c.birthday}, {"note", c.note}};
}
