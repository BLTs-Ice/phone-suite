#include "backend.h"

#include "contactbook.h"
#include "contactdetails.h"

#include <QCollator>
#include <QDBusConnection>
#include <QDBusMessage>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>

#include "keytones.h"
#include "phoneclient.h"
#include "phonenumber.h"

namespace {

// As the cellular service orders them (telephony.CALL_PRIORITY).
const QStringList Priority = {"incoming", "active", "alerting", "dialing", "connecting", "held", "ending"};

// The service's list (telephony.EMERGENCY_NUMBERS): it refuses them too.
const QStringList Emergency = {"112", "911", "999", "000", "08", "110", "118", "119", "122", "155", "156", "177"};

// Keep the book's spelling for display and sorting. A keyboard without
// Turkish characters can still find "Işıl" or "İpek".
QString searchText(const QString &text) {
    static const QRegularExpression marks(QStringLiteral("\\p{M}+"));
    return text.normalized(QString::NormalizationForm_D).toCaseFolded()
        .remove(marks).replace(QChar(0x131), QLatin1Char('i'));
}

bool openApp(const QString &app, const QString &method, const QString &argument) {
    auto request = QDBusMessage::createMethodCall("org.omarchy." + app, "/org/omarchy/" + app,
                                                  "org.omarchy." + app, method);
    request << argument;
    return QDBusConnection::sessionBus().send(request);
}

} // namespace

Backend::Backend(CallStore *store, PhoneClient *client, KeyTones *tones, QObject *parent)
    : QObject(parent), m_store(store), m_client(client), m_keyTones(tones),
      m_recents({"callId", "peer", "name", "known", "direction", "started", "missed", "seconds", "recorded"}, "callId"),
      m_contacts({"key", "name", "numbers", "section", "photo"}, "key") {
    ContactPhoto::registerType();
    m_endedTimer.setSingleShot(true);
    m_endedTimer.setInterval(2000);
    connect(&m_endedTimer, &QTimer::timeout, this, &Backend::showCurrent);
    connect(m_client, &PhoneClient::callStateChanged, this, &Backend::callEvent);
    connect(m_client, &PhoneClient::recordingsChanged, this, &Backend::reloadRecents);
    connect(m_client, &PhoneClient::voiceChanged, this, &Backend::voiceActiveChanged);
    connect(this, &Backend::callChanged, this, &Backend::voiceActiveChanged);
    connect(m_client, &PhoneClient::availableChanged, this, [this] {
        emit agentAvailableChanged();
        syncCalls();
    });
    reloadRecents();
    syncCalls();
}

bool Backend::agentAvailable() const { return m_client->available(); }
QObject *Backend::radio() const { return &m_client->radio; }
bool Backend::voiceActive() const {
    return callState() == QLatin1String("active") && m_client->voice().id == callId();
}
bool Backend::audioReady() const { return voiceActive() && !m_client->voice().pending; }
bool Backend::muted() const { return voiceActive() && m_client->voice().muted; }
bool Backend::speaker() const { return voiceActive() && m_client->voice().speaker; }

void Backend::audioResult(int id, bool ok) {
    if (!ok && callId() == id && callState() == QLatin1String("active"))
        fail(tr("Couldn't confirm the audio setting"));
}

void Backend::setMuted(bool on) {
    if (audioReady() && on != muted())
        m_client->setAudio(callId(), PhoneClient::Control::Mute, on,
            [this, id = callId()](bool ok, const QString &) { audioResult(id, ok); });
}

void Backend::setSpeaker(bool on) {
    if (audioReady() && on != speaker())
        m_client->setAudio(callId(), PhoneClient::Control::Speaker, on,
            [this, id = callId()](bool ok, const QString &) { audioResult(id, ok); });
}

QString Backend::displayName(const QString &peer) const {
    if (peer.isEmpty())
        return tr("Unknown number");
    const QString name = m_book ? m_book->nameFor(peer) : QString();
    return name.isEmpty() ? PhoneNumber::display(peer) : name;
}

bool Backend::addContact(const QString &number) {
    if (!openApp("ContactsApp", "Add", number)) {
        fail(tr("Can't reach the contacts app"));
        return false;
    }
    return true;
}

QVariantMap Backend::contact(const QString &key) const {
    return contactDetails(m_book ? m_book->find(key) : nullptr);
}

bool Backend::editContact(const QString &key) {
    if (inCall() || !m_book || !m_book->find(key))
        return false;
    if (!openApp("ContactsApp", "Edit", key)) {
        fail(tr("Can't reach the contacts app"));
        return false;
    }
    return true;
}

bool Backend::message(const QString &number) {
    if (inCall() || number.isEmpty())
        return false;
    if (!openApp("MessagesApp", "Open", number)) {
        fail(tr("Can't reach the messages app"));
        return false;
    }
    return true;
}

QString Backend::photoFor(const QString &number) const {
    if (!m_book || number.isEmpty())
        return {};
    const QString peer = PhoneNumber::key(number);
    for (const auto &entry : m_book->entries())
        for (const auto &phone : entry.contact.phones)
            if (PhoneNumber::key(phone.value) == peer)
                return ContactPhoto::property(entry.contact);
    return {};
}

void Backend::setContactBook(ContactBook *book) {
    if (m_book)
        disconnect(m_book, &ContactBook::changed, this, nullptr);
    m_book = book;
    if (m_book) connect(m_book, &ContactBook::changed, this, [this] {
        reloadRecents();
        reloadContacts();
        emit contactBookChanged();
        emit callChanged();
    });
    reloadRecents();
    reloadContacts();
    emit contactBookChanged();
}

void Backend::filterContacts(const QString &text) {
    const QString filter = text.trimmed();
    if (m_contactsOpened && filter == m_contactFilter)
        return;
    m_contactsOpened = true;
    m_contactFilter = filter;
    reloadContacts();
}

void Backend::reloadContacts() {
    // The dialler and the call log need no additional contact list at startup.
    if (!m_contactsOpened)
        return;
    if (!m_book) {
        m_contacts.setRows({});
        return;
    }

    const QString filter = searchText(m_contactFilter);
    static const QRegularExpression formattedNumber(QStringLiteral("^[+0-9() .-]+$"));
    static const QRegularExpression nonDigit(QStringLiteral("[^0-9]"));
    QString digits;
    if (formattedNumber.match(filter).hasMatch())
        digits = QString(filter).remove(nonDigit);
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    QList<QVariantMap> rows;
    for (const auto &entry : m_book->entries()) {
        const Contact &person = entry.contact;
        const QString name = person.displayName();
        bool match = filter.isEmpty() || searchText(name).contains(filter)
                     || searchText(person.organization).contains(filter);
        QStringList numbers;
        for (const auto &phone : person.phones) {
            const QString number = PhoneNumber::dialString(phone.value);
            if (number.isEmpty() || number == "+" || numbers.contains(number))
                continue;
            numbers << number;
            if (!match && !digits.isEmpty()) {
                // Local aliases help searches but must never become the dialled number.
                const QString alias = PhoneNumber::normalize(phone.value);
                match = number.contains(digits) || alias.contains(digits)
                        || (alias.startsWith("+90") && ("0" + alias.mid(3)).contains(digits));
            }
        }
        if (!match)
            continue;
        for (auto &number : numbers)
            number = PhoneNumber::display(number);
        const QString section = !name.isEmpty() && name.front().isLetter()
                                    ? QLocale().toUpper(name.left(1)) : QStringLiteral("#");
        rows << QVariantMap{{"key", entry.key()}, {"name", name}, {"numbers", numbers},
                            {"section", section}, {"photo", ContactPhoto::property(person)}};
    }
    std::stable_sort(rows.begin(), rows.end(), [&collator](const auto &a, const auto &b) {
        const QString x = a.value("section").toString(), y = b.value("section").toString();
        if ((x == "#") != (y == "#"))
            return y == "#";
        return collator.compare(a.value("name").toString(), b.value("name").toString()) < 0;
    });
    m_contacts.setRows(rows);
}

bool Backend::isEmergency(const QString &number) {
    QString digits = number;
    digits.remove(QRegularExpression("[^0-9]"));
    return !number.contains('*') && !number.contains('#') && Emergency.contains(digits);
}

void Backend::reloadRecents() {
    QList<QVariantMap> rows = m_store->recents();
    for (QVariantMap &row : rows) {
        row.insert("name", displayName(row.value("peer").toString()));
        row.insert("known", m_book && !m_book->nameFor(row.value("peer").toString()).isEmpty());
    }
    m_recents.setRows(rows);
}

// ------------------------------------------------------------------ keypad

void Backend::press(const QString &key) {
    static const QString allowed = QStringLiteral("0123456789*#+");
    if (key.size() != 1 || !allowed.contains(key) || m_entry.size() >= 40)
        return;
    // '+' only leads a number.
    if (key == QLatin1String("+") && !m_entry.isEmpty())
        return;
    m_entry += key;
    emit entryChanged();
    if (m_keyTones)
        m_keyTones->play(key);
}

void Backend::backspace() {
    if (m_entry.isEmpty())
        return;
    m_entry.chop(1);
    emit entryChanged();
}

void Backend::clearEntry() {
    if (m_entry.isEmpty())
        return;
    m_entry.clear();
    emit entryChanged();
}

void Backend::setEntry(const QString &number) {
    emit keypadRequested();
    QString entry = number;
    entry.remove(QRegularExpression("[^0-9*#+]"));
    if (entry == m_entry)
        return;
    m_entry = entry;
    emit entryChanged();
}

bool Backend::callEntry() {
    if (!call(m_entry))
        return false;
    clearEntry();
    return true;
}

bool Backend::call(const QString &number) {
    if (inCall() || !m_calls.isEmpty() || !m_dialGuard.hasExpired())
        return false;
    const QString peer = PhoneNumber::dialString(number);
    if (peer.isEmpty())
        return false;
    if (isEmergency(peer)) {
        fail(tr("Emergency calls are unavailable. Use another phone."));
        return false;
    }
    if (m_client->radio.blocked()) {
        fail(m_client->radio.warning());
        return false;
    }
    if (!m_client->available()) {
        fail(tr("The phone agent is not running"));
        return false;
    }
    // Cover the gap before the first call state arrives. A successful
    // command reply is only an acknowledgement, not the end of a call.
    m_dialGuard = QDeadlineTimer(30000);
    m_client->dial(peer, [this, attempt = m_dialGuard](bool ok, const QString &error) {
        if (!ok && attempt == m_dialGuard) {
            m_dialGuard = QDeadlineTimer(0);
            fail(error);
        }
    });
    return true;
}

void Backend::answer() {
    m_client->answer([this](bool ok, const QString &error) {
        if (!ok)
            fail(error);
    });
}

void Backend::hangUp() {
    m_client->hangUp(callId(), [this](bool ok, const QString &error) {
        if (!ok)
            fail(error);
    });
}

void Backend::tone(const QString &key) {
    if (key.size() != 1 || !QStringLiteral("0123456789*#").contains(key) || callState() != QLatin1String("active"))
        return;
    m_tones += key;
    emit tonesChanged();
    // Heard here too, as the other side hears it.
    if (m_keyTones)
        m_keyTones->play(key);
    m_client->sendDtmf(key, [this](bool ok, const QString &error) {
        if (!ok)
            fail(error);
    });
}

void Backend::fail(const QString &error) {
    m_error = error;
    emit errorChanged();
}

void Backend::clearError() {
    if (m_error.isEmpty())
        return;
    m_error.clear();
    emit errorChanged();
}

// ------------------------------------------------------------------ calls

void Backend::syncCalls() {
    if (!m_client->available()) {
        m_calls.clear();
        showCurrent();
        return;
    }
    // The calls already in progress when the window opens.
    m_client->calls([this](const QString &json) {
        for (const QJsonValue &value : QJsonDocument::fromJson(json.toUtf8()).array()) {
            const QJsonObject call = value.toObject();
            callEvent(call.value("id").toInt(), call.value("direction").toString(), call.value("state").toString(),
                      call.value("number").toString());
        }
    });
}

void Backend::callEvent(int id, const QString &direction, const QString &state, const QString &number) {
    if (direction == QLatin1String("outgoing") && state != QLatin1String("ended"))
        m_dialGuard = QDeadlineTimer(0);
    if (state == QLatin1String("ended")) {
        if (!m_calls.contains(id))
            return;
        m_ended = m_calls.take(id);
        m_ended.state = state;
        reloadRecents();
        if (m_shown == id) {
            // "Call ended" for a moment, unless another call needs the screen.
            emit callChanged();
            m_endedTimer.start();
            if (!m_calls.isEmpty())
                showCurrent();
            return;
        }
        showCurrent();
        return;
    }
    Call &call = m_calls[id];
    if (call.state == state && call.direction == direction)
        return;
    if (call.direction.isEmpty())
        call.direction = direction;
    if (call.number.isEmpty())
        call.number = number;
    if (state == QLatin1String("active") && !call.since.isValid())
        call.since = QDateTime::currentDateTimeUtc();
    call.state = state;
    showCurrent();
    if (m_shown == id)
        emit callChanged();
}

void Backend::showCurrent() {
    int best = -1;
    qsizetype rank = Priority.size();
    for (auto it = m_calls.cbegin(); it != m_calls.cend(); ++it) {
        const qsizetype r = Priority.indexOf(it->state);
        if (r >= 0 && r < rank) {
            rank = r;
            best = it.key();
        }
    }
    if (best < 0 && m_endedTimer.isActive())
        return; // the ended call's moment on screen
    m_endedTimer.stop();
    if (best != m_shown) {
        m_shown = best;
        if (!m_tones.isEmpty()) {
            m_tones.clear();
            emit tonesChanged();
        }
    }
    emit callChanged();
}

QString Backend::callState() const {
    if (m_calls.contains(m_shown))
        return m_calls.value(m_shown).state;
    return m_shown >= 0 ? m_ended.state : QString();
}

QString Backend::callDirection() const {
    return m_calls.contains(m_shown) ? m_calls.value(m_shown).direction : m_ended.direction;
}

QString Backend::callNumber() const {
    return m_calls.contains(m_shown) ? m_calls.value(m_shown).number : m_ended.number;
}

double Backend::callSince() const {
    const QDateTime since = m_calls.contains(m_shown) ? m_calls.value(m_shown).since : m_ended.since;
    return since.isValid() ? double(since.toMSecsSinceEpoch()) : 0;
}
