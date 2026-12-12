#include "agent.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingCall>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QRegularExpression>

#include "modem/modem.h"
#include "notifier.h"
#include "phonenumber.h"
#include "store.h"

namespace {

QString callKey(int id) { return QStringLiteral("call-%1").arg(id); }

QString shortened(const QString &text, int length = 160) {
    return text.size() <= length ? text : text.left(length - 1) + QChar(0x2026);
}

} // namespace

QString Agent::nameOf(const QString &number) const {
    const QString name = m_name && !number.isEmpty() ? m_name(number) : QString();
    return name.isEmpty() ? number : name;
}

Agent::Agent(Store *store, Modem *link, Notifier *notifier, Ringer *ringer, const QString &spool, QObject *parent)
    : QObject(parent), m_store(store), m_link(link), m_notifier(notifier), m_ringer(ringer), m_spool(spool) {
    m_openWindow = [this](std::function<void(bool)> done) {
        // The bus starts the window when none is open, so the reply can take
        // as long as the window takes to start.
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(
            QDBusMessage::createMethodCall("org.omarchy.PhoneApp", "/org/omarchy/PhoneApp", "org.omarchy.PhoneApp", "Show"),
            15000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, done] {
            watcher->deleteLater();
            if (watcher->isError())
                qWarning("phone-agent: no phone window: %s", qPrintable(watcher->error().message()));
            done(!watcher->isError());
        });
    };
    connect(m_link, &Modem::callEvent, this, &Agent::callEvent);
    connect(m_link, &Modem::smsRecord, this, &Agent::scanSpool);
    connect(m_link, &Modem::connectedChanged, this, [this](bool connected) {
        if (connected) {
            // Records stored while the agent was away or disconnected.
            scanSpool();
            sendNext();
            return;
        }
        // The service restarted: its calls are gone, and it reports the live
        // ones again when the agent reconnects.
        for (auto it = m_calls.begin(); it != m_calls.end(); ++it)
            endCall(it.key(), it.value());
        m_calls.clear();
    });
}

bool Agent::registerOnBus() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    return bus.registerService("org.omarchy.Phone")
           && bus.registerObject("/org/omarchy/Phone", this,
                                 QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals);
}

void Agent::start() {
    // The spool is scanned once the service answers: a stored record is only
    // acknowledged over its socket.
    m_link->start();
}

// ------------------------------------------------------------------ messages

void Agent::scanSpool() {
    if (m_spool.isEmpty())
        return;
    if (m_scanning) {
        m_rescan = true;
        return;
    }
    m_scanning = true;
    do {
        m_rescan = false;
        const QDir spool(m_spool);
        static const QRegularExpression recordName("^[0-9]{1,24}\\.json$");
        for (const QString &name : spool.entryList({"*.json"}, QDir::Files | QDir::NoSymLinks, QDir::Name)) {
            if (!recordName.match(name).hasMatch())
                continue;
            QFile file(spool.filePath(name));
            if (!file.open(QIODevice::ReadOnly)) {
                qWarning("phone-agent: cannot read a spool record: %s", qPrintable(file.errorString()));
                continue;
            }
            const QJsonObject record = QJsonDocument::fromJson(file.readAll()).object();
            Imported imported;
            if (!m_store->importRecord(name, record, &imported)) {
                qWarning("phone-agent: could not store a spool record; it stays in the spool");
                continue;
            }
            // Stored: the service may delete its copy.
            m_link->send({ModemRequest::AckSms, name}, [](bool ok, const QString &error) {
                if (!ok)
                    qWarning("phone-agent: sms-ack failed: %s", qPrintable(error));
            });
            if (imported.kind == Imported::Message) {
                qInfo("phone-agent: stored message id=%lld length=%lld", imported.messageId, qlonglong(imported.body.size()));
                m_notifier->show(QStringLiteral("message-%1").arg(imported.messageId), Notifier::Message,
                                 tr("Message from %1").arg(nameOf(imported.peer)), shortened(imported.body));
                emit MessagesChanged(imported.messageId);
            } else if (imported.kind == Imported::Report && imported.messageId) {
                qInfo("phone-agent: delivery report for message id=%lld: %s", imported.messageId,
                      qPrintable(m_store->messageStatus(imported.messageId)));
                emit MessagesChanged(imported.messageId);
            }
        }
    } while (m_rescan);
    m_scanning = false;
}

qlonglong Agent::SendSms(const QString &number, const QString &text) {
    const QString peer = PhoneNumber::normalize(number);
    if (peer.isEmpty() || text.isEmpty()) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::InvalidArgs, tr("A message needs a number and some text"));
        return 0;
    }
    const qint64 id = m_store->addOutgoing(peer, text, QDateTime::currentDateTimeUtc());
    if (!id) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::Failed, tr("The message could not be stored"));
        return 0;
    }
    m_outbox.enqueue({id, peer, text});
    emit MessagesChanged(id);
    sendNext();
    return id;
}

bool Agent::RetrySms(qlonglong id) {
    QString peer, text;
    if (!m_store->takeForRetry(id, &peer, &text)) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::InvalidArgs, tr("Not a message that failed"));
        return false;
    }
    m_notifier->withdraw(QStringLiteral("unsent-%1").arg(id));
    m_outbox.enqueue({id, peer, text});
    emit MessagesChanged(id);
    sendNext();
    return true;
}

void Agent::MarkRead(const QString &peer) {
    if (m_store->markRead(PhoneNumber::key(peer)) > 0) {
        // The conversation's message notifications have been seen in the app.
        emit MessagesChanged(0);
    }
}

void Agent::sendNext() {
    // One message at a time: the service sends each part and waits for the network.
    if (m_sending || m_outbox.isEmpty() || !m_link->connected())
        return;
    m_sending = true;
    const Outgoing message = m_outbox.dequeue();
    m_link->send({ModemRequest::SendSms, message.number, message.text},
                 [this, message](bool ok, const QString &reply) {
                     QList<int> references;
                     static const QRegularExpression list("reference=([0-9,]+)");
                     for (const QString &reference : list.match(reply).captured(1).split(',', Qt::SkipEmptyParts))
                         references << reference.toInt();
                     m_store->setOutgoingResult(message.id, ok ? "sent" : "failed", references);
                     qInfo("phone-agent: message id=%lld %s, parts=%lld", message.id, ok ? "sent" : "failed",
                           qlonglong(references.size()));
                     if (!ok)
                         m_notifier->show(QStringLiteral("unsent-%1").arg(message.id), Notifier::Message,
                                          tr("Message not sent"), shortened(message.text));
                     emit MessagesChanged(message.id);
                     m_sending = false;
                     sendNext();
                 });
}

// ------------------------------------------------------------------ calls

void Agent::callEvent(const QJsonObject &event) {
    const int id = event.value("id").toInt();
    const QString state = event.value("state").toString();
    const QString direction = event.value("direction").toString();
    if (direction == QLatin1String("outgoing") && state != QLatin1String("ended"))
        m_dialGuard = QDeadlineTimer(0);
    const QString number = event.value("number").toString();
    const QDateTime now = QDateTime::currentDateTimeUtc();

    if (!m_calls.contains(id)) {
        if (state == QLatin1String("ended"))
            return;
        m_calls.insert(id, {m_store->callStarted(number, direction, now), direction, QString(), number, false});
        qInfo("phone-agent: call %d %s", id, qPrintable(direction));
    }
    Call &call = m_calls[id];
    // After a reconnect the service reports its calls again: a state already
    // known neither rings again nor notifies twice.
    if (call.state == state && !call.state.isEmpty() && call.row)
        return;
    call.state = state;
    if (call.direction.isEmpty())
        call.direction = direction;
    if (call.number.isEmpty())
        call.number = number;

    if (state == QLatin1String("incoming")) {
        m_ringer->start();
        // The phone window shows the call full screen, with its buttons; a
        // notification over it would only hide its top. Only when no window
        // can be shown does the call come as a notification instead.
        const QString number = nameOf(call.number);
        m_openWindow([this, id, number](bool shown) {
            if (!shown && m_calls.value(id).state == QLatin1String("incoming"))
                m_notifier->show(callKey(id), Notifier::Call, tr("Incoming call"),
                                 number.isEmpty() ? tr("Unknown number") : number, true);
        });
    } else if (state == QLatin1String("ended")) {
        endCall(id, call);
        // Retain the fields until the final signal has been constructed.
        // The call reference points into the map.
        const auto ended = m_calls.take(id);
        emit CallStateChanged(id, ended.direction, state, ended.number);
        return;
    } else {
        if (state == QLatin1String("active") && !call.answered) {
            call.answered = true;
            m_store->callAnswered(call.row, now);
        }
        // Answered, or ending: it rings no longer.
        if (!m_calls.isEmpty() && std::none_of(m_calls.cbegin(), m_calls.cend(),
                                               [](const Call &c) { return c.state == QLatin1String("incoming"); }))
            m_ringer->stop();
        m_notifier->withdraw(callKey(id));
    }
    emit CallStateChanged(id, call.direction, state, call.number);
}

void Agent::endCall(int id, Call &call) {
    m_store->callEnded(call.row, QDateTime::currentDateTimeUtc());
    m_notifier->withdraw(callKey(id));
    if (std::none_of(m_calls.cbegin(), m_calls.cend(), [&](const Call &c) {
            return &c != &call && c.state == QLatin1String("incoming");
        }))
        m_ringer->stop();
    if (call.direction == QLatin1String("incoming") && !call.answered)
        m_notifier->show(QStringLiteral("missed-%1").arg(call.row), Notifier::MissedCall, tr("Missed call"),
                         call.number.isEmpty() ? tr("Unknown number") : nameOf(call.number));
    qInfo("phone-agent: call %d ended%s", id, call.answered ? "" : " unanswered");
    call.state = QStringLiteral("ended");
}

QString Agent::forward(const ModemRequest &operation) {
    const bool dial = operation.operation == ModemRequest::Dial;
    if (dial)
        m_dialGuard = QDeadlineTimer(30000);
    auto completed = [self = QPointer<Agent>(this), dial, attempt = m_dialGuard](bool ok) {
        if (!ok && dial && self && self->m_dialGuard == attempt)
            self->m_dialGuard = QDeadlineTimer(0);
    };
    if (!calledFromDBus()) {
        m_link->send(operation, [completed](bool ok, const QString &) { completed(ok); });
        return {};
    }
    setDelayedReply(true);
    const QDBusMessage request = message();
    m_link->send(operation, [request, completed](bool ok, const QString &reply) {
        completed(ok);
        QDBusConnection::sessionBus().send(ok ? request.createReply(reply)
                                              : request.createErrorReply(QDBusError::Failed, reply));
    }, 30000);
    return {};
}

QString Agent::Dial(const QString &number) {
    if (!m_link->connected() || !m_calls.isEmpty() || !m_dialGuard.hasExpired()) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::Failed, tr("Cannot start another call right now"));
        return {};
    }
    const QString peer = PhoneNumber::normalize(number);
    if (peer.isEmpty()) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::InvalidArgs, tr("Not a phone number"));
        return {};
    }
    return forward({ModemRequest::Dial, peer});
}

QString Agent::Answer() { return forward({ModemRequest::Answer}); }
QString Agent::HangUp() { return forward({ModemRequest::HangUp}); }
QString Agent::SendDtmf(const QString &digits) { return forward({ModemRequest::Dtmf, digits}); }

QString Agent::Calls() const {
    QJsonArray calls;
    for (auto it = m_calls.cbegin(); it != m_calls.cend(); ++it)
        calls.append(QJsonObject{{"id", it.key()}, {"direction", it->direction}, {"state", it->state}, {"number", it->number}});
    return QString::fromUtf8(QJsonDocument(calls).toJson(QJsonDocument::Compact));
}
