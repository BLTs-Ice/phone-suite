#include "phoneclient.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>

namespace {

const QString Service = QStringLiteral("org.omarchy.Phone");
const QString Path = QStringLiteral("/org/omarchy/Phone");

} // namespace

DBusPhoneClient::DBusPhoneClient(QObject *parent) : PhoneClient(parent) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    auto *watcher = new QDBusServiceWatcher(Service, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &owner) {
        const bool available = !owner.isEmpty();
        radio.refresh(available);
        if (available != m_available) {
            m_available = available;
            emit availableChanged();
            // An agent that (re)started may have stored messages meanwhile.
            emit messagesChanged(0);
        }
    });
    m_available = bus.interface() && bus.interface()->isServiceRegistered(Service);
    radio.subscribe();
    radio.refresh(m_available);
    bus.connect(Service, Path, Service, "MessagesChanged", this, SIGNAL(messagesChanged(qlonglong)));
    bus.connect(Service, Path, Service, "CallStateChanged", this, SIGNAL(callStateChanged(int, QString, QString, QString)));
}

void DBusPhoneClient::call(const QString &method, const QVariantList &arguments, Done done) {
    QDBusMessage message = QDBusMessage::createMethodCall(Service, Path, Service, method);
    message.setArguments(arguments);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, 90000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [done](QDBusPendingCallWatcher *w) {
        if (done)
            done(!w->isError(), w->isError() ? w->error().message() : QString());
        w->deleteLater();
    });
}

void DBusPhoneClient::sendSms(const QString &number, const QString &text, Done done) {
    call("SendSms", {number, text}, done);
}

void DBusPhoneClient::retrySms(qlonglong id, Done done) { call("RetrySms", {id}, done); }

void DBusPhoneClient::markRead(const QString &peer) { call("MarkRead", {peer}, {}); }

void DBusPhoneClient::dial(const QString &number, Done done) { call("Dial", {number}, done); }

void DBusPhoneClient::answer(Done done) { call("Answer", {}, done); }

void DBusPhoneClient::hangUp(Done done) { call("HangUp", {}, done); }

void DBusPhoneClient::sendDtmf(const QString &digits, Done done) { call("SendDtmf", {digits}, done); }

void DBusPhoneClient::calls(std::function<void(const QString &json)> done) {
    QDBusMessage message = QDBusMessage::createMethodCall(Service, Path, Service, "Calls");
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [done](QDBusPendingCallWatcher *w) {
        const QDBusMessage reply = w->reply();
        done(reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()
                 ? reply.arguments().constFirst().toString() : QStringLiteral("[]"));
        w->deleteLater();
    });
}
