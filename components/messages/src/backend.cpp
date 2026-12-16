#include "backend.h"

#include "contactbook.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QSet>

#include <QDateTime>

#include "phoneclient.h"
#include "phonenumber.h"
#include "smscounter.h"

Backend::Backend(MessageStore *store, PhoneClient *client, QObject *parent)
    : QObject(parent), m_store(store), m_client(client),
      m_conversations({"peer", "name", "body", "time", "direction", "status", "unread"}, "peer"),
      m_thread({"messageId", "direction", "body", "time", "status", "firstOfDay", "lastOfRun"}, "messageId") {
    connect(m_client, &PhoneClient::messagesChanged, this, &Backend::reload);
    connect(m_client, &PhoneClient::availableChanged, this, &Backend::agentAvailableChanged);
    reload();
}

bool Backend::agentAvailable() const { return m_client->available(); }
QObject *Backend::radio() const { return &m_client->radio; }

QString Backend::peerName() const { return displayName(m_peer); }

QString Backend::displayName(const QString &peer) const {
    const QString name = m_book && !peer.isEmpty() ? m_book->nameFor(peer) : QString();
    return name.isEmpty() ? PhoneNumber::display(peer) : name;
}

bool Backend::peerKnown() const { return m_book && !m_peer.isEmpty() && !m_book->nameFor(m_peer).isEmpty(); }

bool Backend::addContact(const QString &number) {
    QDBusMessage add = QDBusMessage::createMethodCall("org.omarchy.ContactsApp", "/org/omarchy/ContactsApp",
                                                      "org.omarchy.ContactsApp", "Add");
    add << number;
    if (!QDBusConnection::sessionBus().send(add)) {
        fail(tr("Can't reach the contacts app"));
        return false;
    }
    return true;
}

void Backend::setContactBook(ContactBook *book) {
    m_book = book;
    connect(m_book, &ContactBook::changed, this, [this] {
        reload();
        emit peerChanged();
    });
    reload();
    emit peerChanged();
}

QString Backend::numberFrom(const QString &text) const {
    for (const QChar c : text) {
        if (c.isLetter())
            return {};
    }
    const QString number = PhoneNumber::normalize(text);
    return number.size() >= 3 ? number : QString();
}

void Backend::setFilter(const QString &filter) {
    if (filter == m_filter)
        return;
    m_filter = filter;
    emit filterChanged();
    reload();
}

void Backend::reload() {
    const bool available = m_store->available();
    if (available != m_storeAvailable) {
        m_storeAvailable = available;
        emit storeAvailableChanged();
    }
    QList<QVariantMap> conversations = m_store->conversations(m_filter);
    // A search also finds a conversation by its contact's name, which the
    // store doesn't know.
    if (m_book && !m_filter.trimmed().isEmpty()) {
        QSet<QString> found;
        for (const QVariantMap &row : conversations)
            found.insert(row.value("peer").toString());
        QList<QVariantMap> named;
        for (const QVariantMap &row : m_store->conversations(QString()))
            if (!found.contains(row.value("peer").toString())
                && displayName(row.value("peer").toString()).contains(m_filter.trimmed(), Qt::CaseInsensitive))
                named << row;
        if (!named.isEmpty()) {
            conversations += named;
            std::sort(conversations.begin(), conversations.end(), [](const QVariantMap &a, const QVariantMap &b) {
                return a.value("time").toDouble() > b.value("time").toDouble();
            });
        }
    }
    for (QVariantMap &row : conversations)
        row.insert("name", displayName(row.value("peer").toString()));
    m_conversations.setRows(conversations);

    QList<QVariantMap> thread = m_peer.isEmpty() ? QList<QVariantMap>() : m_store->thread(m_peer);
    // A day's first message carries the date above it, and a run of messages
    // from one side shows its time once, under the last.
    for (qsizetype i = 0; i < thread.size(); ++i) {
        const QDateTime time = QDateTime::fromMSecsSinceEpoch(thread[i].value("time").toLongLong());
        const bool firstOfDay = i == 0
            || QDateTime::fromMSecsSinceEpoch(thread[i - 1].value("time").toLongLong()).date() != time.date();
        const bool lastOfRun = i + 1 == thread.size()
            || thread[i + 1].value("direction") != thread[i].value("direction")
            || thread[i + 1].value("time").toLongLong() - thread[i].value("time").toLongLong() > 10 * 60 * 1000
            || thread[i].value("status") == QLatin1String("failed");
        thread[i].insert("firstOfDay", firstOfDay);
        thread[i].insert("lastOfRun", lastOfRun);
    }
    m_thread.setRows(thread);
    markOpenRead();
}

void Backend::setActive(bool active) {
    if (active == m_active)
        return;
    m_active = active;
    emit activeChanged();
    markOpenRead();
}

void Backend::markOpenRead() {
    if (!m_active || m_peer.isEmpty())
        return;
    for (int i = 0; i < m_conversations.rowCount(); ++i) {
        const QVariantMap row = m_conversations.get(i);
        if (row.value("peer").toString() == m_peer && row.value("unread").toInt() > 0)
            m_client->markRead(m_peer);
    }
}

void Backend::open(const QString &peer) {
    const QString key = peer.isEmpty() ? QString() : PhoneNumber::key(peer);
    if (key == m_peer)
        return;
    m_peer = key;
    emit peerChanged();
    reload();
}

bool Backend::send(const QString &text) {
    if (m_peer.isEmpty() || text.trimmed().isEmpty())
        return false;
    if (!m_client->radio.warning().isEmpty()) {
        fail(m_client->radio.warning());
        return false;
    }
    if (!m_client->available()) {
        fail(tr("The phone agent is not running"));
        return false;
    }
    m_client->sendSms(m_peer, text, [this](bool ok, const QString &error) {
        if (!ok)
            fail(error);
    });
    return true;
}

bool Backend::sendTo(const QString &number, const QString &text) {
    if (!m_client->radio.warning().isEmpty()) {
        fail(m_client->radio.warning());
        return false;
    }
    const QString peer = numberFrom(number);
    if (peer.isEmpty()) {
        fail(tr("Not a phone number"));
        return false;
    }
    open(peer);
    return send(text);
}

void Backend::retry(qlonglong id) {
    if (!m_client->radio.warning().isEmpty()) {
        fail(m_client->radio.warning());
        return;
    }
    m_client->retrySms(id, [this](bool ok, const QString &error) {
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

QVariantMap Backend::count(const QString &text) const {
    const SmsCount count = countSms(text);
    return {{"unicode", count.unicode}, {"parts", count.parts}, {"used", count.used}, {"size", count.size}};
}
