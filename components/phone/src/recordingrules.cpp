#include "recordingrules.h"

#include "contactbook.h"
#include "phonenumber.h"
#include "settingsfile.h"

#include <QJsonArray>
#include <QJsonObject>

namespace {

const QStringList Names{"off", "all", "only", "except"};

RecordingRules::People people(const QJsonObject &from) {
    RecordingRules::People people;
    for (const auto key : from["contacts"].toArray())
        people.keys << key.toString();
    people.unknown = from["unknown"].toBool();
    return people;
}

QJsonObject json(const RecordingRules::People &people) {
    return {{"contacts", QJsonArray::fromStringList(people.keys)}, {"unknown", people.unknown}};
}

} // namespace

QString RecordingRules::name(Mode mode) { return Names.value(mode); }

RecordingRules::Mode RecordingRules::modeNamed(const QString &name) {
    return Mode(qMax(qsizetype(Off), Names.indexOf(name)));
}

RecordingRules RecordingRules::load(const QString &settings) {
    const QJsonObject from = SettingsFile::read(settings)["recording"].toObject();
    RecordingRules rules;
    rules.mode = modeNamed(from["automatic"].toString());
    rules.only = people(from["only"].toObject());
    rules.except = people(from["except"].toObject());
    rules.noticed = from["noticed"].toBool();
    return rules;
}

bool RecordingRules::save(const QString &settings) const {
    return SettingsFile::write(settings, "recording", QJsonObject{{"automatic", name(mode)}, {"only", json(only)},
                                                                  {"except", json(except)}, {"noticed", noticed}});
}

bool RecordingRules::covers(const QString &number, const ContactBook &book) const {
    if (mode == Off || mode == All)
        return mode == All;
    const People &people = mode == Only ? only : except;
    const QString peer = PhoneNumber::key(number);
    bool known = false, listed = false;
    for (const auto &entry : book.entries())
        for (const auto &phone : entry.contact.phones)
            if (!peer.isEmpty() && PhoneNumber::key(phone.value) == peer) {
                known = true;
                listed = listed || people.keys.contains(entry.key());
            }
    if (!known)
        listed = people.unknown;
    return mode == Only ? listed : !listed;
}
