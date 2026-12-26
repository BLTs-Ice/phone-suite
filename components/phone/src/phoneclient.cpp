#include "phoneclient.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QTimer>

namespace {

const QString Service = QStringLiteral("org.omarchy.Phone");
const QString Path = QStringLiteral("/org/omarchy/Phone");
const QString VoiceActive = QStringLiteral("org.omarchy.PhoneVoice.Active");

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
    // Both workers publish the same name after the audio path is ready.
    auto *voice = new QDBusServiceWatcher(VoiceActive, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(voice, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) { attachVoice(owner); });
    if (bus.interface())
        attachVoice(bus.interface()->serviceOwner(VoiceActive).value());
    bus.connect(Service, Path, Service, "MessagesChanged", this, SIGNAL(messagesChanged(qlonglong)));
    bus.connect(Service, Path, Service, "CallStateChanged", this, SIGNAL(callStateChanged(int, QString, QString, QString)));
    bus.connect(Service, Path, Service, "RecordingChanged", this, SIGNAL(recordingChanged(QString)));
    bus.connect(Service, Path, Service, "RecordingsChanged", this, SIGNAL(recordingsChanged()));
}

void DBusPhoneClient::attachVoice(const QString &owner) {
    if (owner == m_worker)
        return;
    m_worker = owner;
    setVoice({});
    if (!owner.isEmpty())
        voiceRequest("State");
}

void DBusPhoneClient::setAudio(int id, Control control, bool on, Done done) {
    auto current = voice();
    if (m_worker.isEmpty() || current.id != id || id < 0 || current.pending)
        return;
    current.pending = true;
    setVoice(current);
    voiceRequest(control == Control::Mute ? "SetMuted" : "SetSpeaker", {id, on}, std::move(done));
}

void DBusPhoneClient::voiceRequest(const QString &method, const QVariantList &arguments, Done done) {
    // Call IDs can be reused, in particular every IMS call has ID 256.
    // A delayed tap or reply must not follow the bus name to the next call.
    auto request = QDBusMessage::createMethodCall(m_worker, "/org/omarchy/PhoneVoice",
                                                  "org.omarchy.PhoneVoice", method);
    request.setArguments(arguments);
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request, 1200), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this,
            [this, worker = m_worker, method, arguments, done](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (worker != m_worker)
            return;
        QDBusPendingReply<int, bool, bool> reply = *w;
        if (reply.isValid() && reply.argumentAt<0>() >= 0 && reply.argumentAt<0>() <= 256) {
            const Voice actual{reply.argumentAt<0>(), reply.argumentAt<1>(), reply.argumentAt<2>()};
            setVoice(actual);
            if (done) {
                const bool on = method == "SetMuted" ? actual.muted : actual.speaker;
                done(actual.id == arguments[0].toInt() && on == arguments[1].toBool(), {});
            }
            return;
        }
        // A timeout leaves the state unknown. Only retry the read, never
        // resend a command (especially one that opens the microphone).
        setVoice({});
        if (done)
            done(false, {});
        if (method != "State" || reply.error().type() == QDBusError::NoReply)
            QTimer::singleShot(350, this, [this, worker] {
                if (worker == m_worker)
                    voiceRequest("State");
            });
    });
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

void DBusPhoneClient::hangUp(int id, Done done) {
    auto message = QDBusMessage::createMethodCall(Service, Path, Service, "HangUp");
    message << id;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, 90000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, done](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        // An agent from before an update keeps running until the next login.
        if (w->isError() && w->error().type() == QDBusError::UnknownMethod)
            call("HangUp", {}, done);
        else
            done(!w->isError(), w->isError() ? w->error().message() : QString());
    });
}

void DBusPhoneClient::sendDtmf(const QString &digits, Done done) { call("SendDtmf", {digits}, done); }

void DBusPhoneClient::read(const QString &method, const QString &otherwise, std::function<void(const QString &)> done) {
    QDBusMessage message = QDBusMessage::createMethodCall(Service, Path, Service, method);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [done, otherwise](QDBusPendingCallWatcher *w) {
        const QDBusMessage reply = w->reply();
        done(reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()
                 ? reply.arguments().constFirst().toString() : otherwise);
        w->deleteLater();
    });
}

void DBusPhoneClient::calls(std::function<void(const QString &json)> done) { read("Calls", "[]", std::move(done)); }

void DBusPhoneClient::recordingState(std::function<void(const QString &json)> done) {
    read("RecordingState", {}, std::move(done));
}

void DBusPhoneClient::setRecording(int id, bool on, Done done) { call("SetRecording", {id, on}, std::move(done)); }

void DBusPhoneClient::deleteRecording(qlonglong id, Done done) {
    // It answers whether it did.
    auto message = QDBusMessage::createMethodCall(Service, Path, Service, "DeleteRecording");
    message << id;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [done](QDBusPendingCallWatcher *w) {
        const QDBusPendingReply<bool> reply = *w;
        done(reply.isValid() && reply.value(), {});
        w->deleteLater();
    });
}
