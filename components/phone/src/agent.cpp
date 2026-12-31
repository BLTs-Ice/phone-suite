#include "agent.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingCall>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QRegularExpression>

#include "callrecorder.h"
#include "modem/modem.h"
#include "notifier.h"
#include "phonenumber.h"
#include "radiostatus.h"
#include "store.h"

namespace {

#ifndef SMS_AGENT_ONLY
QString callKey(int id) { return QStringLiteral("call-%1").arg(id); }

#endif
QString shortened(const QString &text, int length = 160) {
    return text.size() <= length ? text : text.left(length - 1) + QChar(0x2026);
}

const QRegularExpression &recordName() {
    static const QRegularExpression name("^[0-9]{1,24}\\.json$");
    return name;
}

} // namespace

QString Agent::nameOf(const QString &number) const {
    const QString name = m_name && !number.isEmpty() ? m_name(number) : QString();
    return name.isEmpty() ? number : name;
}

Agent::Agent(Store *store, Modem *link, Notifier *notifier, Ringer *ringer, const QString &spool, QObject *parent, bool allowCalls)
    : QObject(parent), m_store(store), m_link(link), m_notifier(notifier), m_ringer(ringer), m_spool(spool),
      m_allowCalls(allowCalls), m_callsSupported(allowCalls) {
#ifndef SMS_AGENT_ONLY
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
#endif
    connect(m_link, &Modem::simEvent, this, &Agent::simEvent);
    // The provider publishes a state event only on a change. A fast swap
    // between two ready cards can generate edges without that last event.
    m_trayCheck.setSingleShot(true);
    m_gone.setSingleShot(true);
    setDelays(16000, 20000);
    connect(&m_trayCheck, &QTimer::timeout, this, &Agent::checkCard);
    connect(&m_callWatch, &QFileSystemWatcher::directoryChanged, this, [this] { applyStatus(snapshot()); });
    connect(m_link, &Modem::statusEvent, this, [this](const QJsonObject &status) {
#ifndef SMS_AGENT_ONLY
        // Only a live event can delegate dialling to this agent.
        m_dialPlan.setCapabilities(status["capabilities"].toObject());
#endif
        applyStatus(status);
    });
    connect(m_link, &Modem::ready, this, &Agent::settle);
    connect(&m_gone, &QTimer::timeout, this, [this] {
        settle();
        setModem("offline");
    });
    connect(m_link, &Modem::smsRecord, this, [this](const QString &name) {
        if (!m_link->complete()) {
            scanSpool();
        } else if (recordName().match(name).hasMatch() && !m_records.contains(name)) {
            m_records << name;
            readNext();
        }
    });
    m_readAgain.setSingleShot(true);
    m_readAgain.setInterval(30000);
    connect(&m_readAgain, &QTimer::timeout, this, &Agent::readNext);
    connect(m_link, &Modem::connectedChanged, this, &Agent::connectedChanged);
}

void Agent::connectedChanged(bool connected) {
#ifndef SMS_AGENT_ONLY
    m_dialPlan = {};
#endif
    if (connected) {
        const auto state = snapshot();
        applyCapabilities(state["capabilities"].toObject());
        // Everything else arrives as events, up to ready().
        if (m_link->complete())
            return;
        settle();
        const bool supported = state["capabilities"].toObject()["sim_pin"].toBool();
        setSim(supported && state["modem"].toBool() ? state["sim_lock"].toString() : QString(), true);
        setModem(state["modem_state"].toString());
        // Records stored while the agent was away or disconnected.
        scanSpool();
        return;
    }
    for (auto it = m_calls.cbegin(); it != m_calls.cend(); ++it)
        m_held.insert(it.key());
    // An older service never says which calls are left.
    if (!m_link->complete())
        settle();
    watchCall(false);
    clearOutbox();
    m_records.clear();
    m_readAgain.stop();
    setSim({}, true);
    m_gone.start();
}

// What was not reported again is over.
void Agent::settle() {
    m_gone.stop();
#ifndef SMS_AGENT_ONLY
    const auto held = m_held;
    for (int id : held)
        finishCall(id);
#endif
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
    if (!m_link->connected())
        m_gone.start();
}

QJsonObject Agent::snapshot() const {
    QFile file(m_statusPath);
    if (m_statusPath.isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > 65536)
        return {};
    return QJsonDocument::fromJson(file.read(65536)).object();
}

QString Agent::RadioState() const {
    // Expose no subscriber data, PIN counters, tokens or network addresses.
    const QJsonObject features{{"calls", m_callsSupported}, {"sms", m_smsSupported}};
    const QJsonObject radio{{"sim", m_sim}, {"modem", m_modem}, {"call", m_bearerId},
                            {"bearer", m_bearer}, {"capabilities", features}};
    return QString::fromUtf8(QJsonDocument(radio).toJson(QJsonDocument::Compact));
}

bool Agent::simUnavailable() const {
    return !m_sim.isEmpty() && m_sim != "ready";
}

QString Agent::unavailable() const {
    const QString reason = RadioStatus::modemText(m_link->connected() ? m_modem : QStringLiteral("offline"));
    return reason.isEmpty() ? tr("SIM is not ready") : reason;
}

void Agent::setSim(const QString &state, bool baseline) {
    static const QStringList states{"ready", "absent", "pin", "puk", "blocked", "other", "initializing", "unknown"};
    if (!states.contains(state) && !(baseline && state.isEmpty()))
        return;
    if (baseline || (state != "initializing" && state != "unknown"))
        m_trayCheck.stop();
    const auto previous = baseline ? Unset : m_presence;
    if (baseline)
        m_presence = Unset;
    if (state == "absent")
        m_presence = Empty;
    else if (!state.isEmpty() && state != "initializing" && state != "unknown")
        m_presence = Present;
    if (previous != Unset && previous != m_presence) {
        const bool inserted = m_presence == Present;
        const auto body = RadioStatus::simPrompt(state, !m_allowCalls);
        m_notifier->show("sim-tray", Notifier::Sim, inserted ? tr("SIM card inserted") : tr("SIM card removed"), body);
    }
    if (m_sim == state)
        return;
    m_sim = state;
    if (simUnavailable())
        clearOutbox();
    emit RadioChanged(RadioState());
}

void Agent::simEvent(const QJsonObject &event) {
#ifndef SMS_AGENT_ONLY
    m_dialPlan.simEvent(event);
#endif
    const QString kind = event["kind"].toString();
    if (kind == "snapshot" || kind == "state") {
        setSim(event["state"].toString(), kind == "snapshot");
    } else if (kind == "edge-out" || kind == "removed") {
        if (m_presence != Empty) {
            m_notifier->show("sim-tray", Notifier::Sim,
                             kind == "edge-out" ? tr("SIM tray removed") : tr("SIM card removed"), {});
            m_presence = Empty;
        }
        setSim("absent");
    } else if (kind == "edge-in" || kind == "inserted") {
        if (kind == "inserted" && (m_presence == Present || m_trayCheck.isActive()))
            return;
        // An empty tray can be pushed back in. Announce a card only when
        // the provider confirms one, never on the electrical edge alone.
        if (m_presence == Unset)
            m_presence = Empty;
        setSim("initializing");
        if (m_link->complete() || !m_statusPath.isEmpty()) {
            m_trayNotice = QDateTime::currentMSecsSinceEpoch();
            m_trayCheck.start();
        }
    }
}

void Agent::checkCard() {
    if (!m_link->connected())
        return;
    if (m_link->complete()) {
        // This reads the card.
        m_link->send({ModemRequest::SimStatus}, [this](const ModemReply &reply) {
            // A notice or a confirmed state came in the meantime.
            if (m_sim != "initializing" || m_trayCheck.isActive())
                return;
            const QString state = reply.result["state"].toString();
            if (reply.ok && !state.isEmpty())
                setSim(state);
            if (m_link->connected() && m_sim == "initializing")
                m_trayCheck.start();
        });
        return;
    }
    if (m_statusPath.isEmpty() || QFileInfo(m_statusPath).lastModified().toMSecsSinceEpoch() <= m_trayNotice)
        return;
    const auto state = snapshot();
    if (state["modem"].toBool() && state["capabilities"].toObject()["sim_pin"].toBool())
        setSim(state["sim_lock"].toString());
}

void Agent::setModem(const QString &state) {
    if (m_modem == state)
        return;
    m_modem = state;
    emit RadioChanged(RadioState());
}

void Agent::applyCapabilities(const QJsonObject &caps) {
    // Services predating these flags support both operations. Only a
    // boolean true enables a feature when a provider declares it.
    const bool calls = m_allowCalls && (!caps.contains("calls") || caps["calls"].toBool());
    const bool sms = !caps.contains("sms") || caps["sms"].toBool();
    if (m_callsSupported == calls && m_smsSupported == sms)
        return;
    m_callsSupported = calls;
    m_smsSupported = sms;
    if (!sms)
        clearOutbox();
    emit RadioChanged(RadioState());
}

void Agent::applyStatus(const QJsonObject &status) {
    if (status["capabilities"].isObject())
        applyCapabilities(status["capabilities"].toObject());
    setModem(status["modem_state"].toString());
    const int id = status["call_id"].toInt(-1);
    if (!m_calls.contains(id))
        return;
    // The status describes the most urgent call only. While another one rings,
    // it says nothing about the bearer that an event has named.
    if (m_link->complete() && m_bearerId >= 0 && m_bearerId != id)
        return;
    updateBearer(id, status["ims_call"].toString());
}

void Agent::watchCall(bool active) {
    if (!active) {
        if (!m_callWatch.directories().isEmpty())
            m_callWatch.removePaths(m_callWatch.directories());
        updateBearer(-1, {});
    } else if (!m_link->complete() && !m_statusPath.isEmpty() && m_callWatch.directories().isEmpty()) {
        // A handover updates the atomically replaced file without changing
        // the call state. Watch only during a call, with no polling timer.
        m_callWatch.addPath(QFileInfo(m_statusPath).absolutePath());
    }
}

void Agent::updateBearer(int id, const QString &bearer) {
    const auto name = bearer == "volte" || bearer == "wificalling" ? bearer : QString();
    if (name.isEmpty())
        id = -1;
    if (m_bearerId == id && m_bearer == name)
        return;
    m_bearerId = id;
    m_bearer = name;
    emit RadioChanged(RadioState());
}

// An unsent SMS must never be silently replayed on a different SIM.
void Agent::clearOutbox() {
    while (!m_outbox.isEmpty()) {
        const auto id = m_outbox.dequeue().id;
        m_store->setOutgoingResult(id, "failed", {});
        emit MessagesChanged(id);
    }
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
        for (const QString &name : spool.entryList({"*.json"}, QDir::Files | QDir::NoSymLinks, QDir::Name)) {
            if (!recordName().match(name).hasMatch())
                continue;
            QFile file(spool.filePath(name));
            if (!file.open(QIODevice::ReadOnly)) {
                qWarning("phone-agent: cannot read a spool record: %s", qPrintable(file.errorString()));
                continue;
            }
            store(name, QJsonDocument::fromJson(file.readAll()).object());
        }
    } while (m_rescan);
    m_scanning = false;
}

// The records the service has announced, one after another.
void Agent::readNext() {
    if (m_reading || m_records.isEmpty() || !m_link->connected())
        return;
    m_reading = true;
    m_readAgain.stop();
    const QString name = m_records.constFirst();
    m_link->send({ModemRequest::ReadSms, name}, [this, name](const ModemReply &reply) {
        m_reading = false;
        if ((reply.ok && store(name, reply.result.toObject())) || reply.code == "bad_record") {
            m_records.removeOne(name);
            readNext();
            return;
        }
        if (!reply.ok)
            qWarning("phone-agent: sms-read failed: %s", qPrintable(reply.text));
        // It stays at the service. The others do not have to wait for it.
        if (m_link->connected() && !m_records.isEmpty()) {
            if (m_records.removeOne(name))
                m_records << name;
            m_readAgain.start();
        }
    });
}

// Saves one record, and only then lets the service delete its copy.
bool Agent::store(const QString &name, const QJsonObject &record) {
    Imported imported;
    if (!m_store->importRecord(name, record, &imported)) {
        qWarning("phone-agent: could not store a message record; the service keeps it");
        return false;
    }
    m_link->send({ModemRequest::AckSms, name}, [](const ModemReply &reply) {
        if (!reply.ok)
            qWarning("phone-agent: sms-ack failed: %s", qPrintable(reply.text));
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
    return true;
}

qlonglong Agent::SendSms(const QString &number, const QString &text) {
    if (!m_smsSupported || !m_link->connected() || simUnavailable()) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::Failed, m_smsSupported ? unavailable() : RadioStatus::unsupported(RadioStatus::Sms));
        return 0;
    }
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
    if (!m_smsSupported || !m_link->connected() || simUnavailable()) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::Failed, m_smsSupported ? unavailable() : RadioStatus::unsupported(RadioStatus::Sms));
        return false;
    }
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
    if (m_sending || m_outbox.isEmpty() || !m_smsSupported || !m_link->connected() || simUnavailable())
        return;
    m_sending = true;
    const Outgoing message = m_outbox.dequeue();
    const ModemRequest request{ModemRequest::SendSms, message.number, message.text};
    // The network may take a minute for each part. This is the patience of the
    // service's own client.
    m_link->send(request, [this, message, request](const ModemReply &reply) {
        QList<int> references;
        for (const auto reference : reply.result["reference"].toArray())
            references << reference.toInt();
        m_store->setOutgoingResult(message.id, reply.ok ? "sent" : "failed", references);
        qInfo("phone-agent: message id=%lld %s, parts=%lld", message.id, reply.ok ? "sent" : "failed",
              qlonglong(references.size()));
        if (!reply.ok) {
            const bool unknown = reply.code == ModemReply::noAnswer();
            m_notifier->show(QStringLiteral("unsent-%1").arg(message.id), Notifier::Message,
                             unknown ? tr("Message may not have been sent") : tr("Message not sent"),
                             explain(reply, request, !m_allowCalls) + '\n' + shortened(message.text));
        }
        emit MessagesChanged(message.id);
        m_sending = false;
        sendNext();
    }, 430000);
}

// ------------------------------------------------------------------ calls

#ifndef SMS_AGENT_ONLY
void Agent::callEvent(const QJsonObject &event) {
    if (!m_allowCalls)
        return;
    const int id = event.value("id").toInt();
    const QString state = event.value("state").toString();
    const QString direction = event.value("direction").toString();
    if (direction == QLatin1String("outgoing") && state != QLatin1String("ended"))
        m_dialGuard = QDeadlineTimer(0);
    const QString number = event.value("number").toString();
    const QDateTime now = QDateTime::currentDateTimeUtc();

    if (m_held.remove(id)) {
        // Taken over by the next instance, unless the ID stands for a new call.
        const Call &old = m_calls[id];
        const bool begins = state == "incoming" || state == "dialing" || state == "alerting";
        if (old.direction != direction || old.number != number || (old.answered && begins))
            finishCall(id);
    }
    if (!m_calls.contains(id)) {
        if (state == QLatin1String("ended"))
            return;
        m_calls.insert(id, {m_store->callStarted(number, direction, now), direction, QString(), number});
        if (m_recordRule)
            m_calls[id].record = m_recordRule(number);
        qInfo("phone-agent: call %d %s", id, qPrintable(direction));
    }
    Call &call = m_calls[id];
    if (state != "ended" && event.contains("bearer")) {
        watchCall(true);
        updateBearer(id, event["bearer"].toString());
    }
    // After a reconnect the service reports its calls again: a state already
    // known neither rings again nor notifies twice.
    if (call.state == state && !call.state.isEmpty() && call.row)
        return;
    call.state = state;
    if (call.direction.isEmpty())
        call.direction = direction;
    if (call.number.isEmpty() && !number.isEmpty()) {
        call.number = number;
        if (m_recordRule && !call.asked)
            call.record = m_recordRule(number);
    }

    if (state == QLatin1String("incoming")) {
        m_ringer->start();
        if (m_lightScreen)
            m_lightScreen();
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
        finishCall(id);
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
    applyRecording(id);
    emit CallStateChanged(id, call.direction, state, call.number);
}

void Agent::finishCall(int id) {
    endCall(id, m_calls[id]);
    const auto ended = m_calls.take(id);
    m_held.remove(id);
    if (m_calls.isEmpty() || m_bearerId == id)
        watchCall(false);
    if (m_recorder)
        emit RecordingChanged(RecordingState());
    emit CallStateChanged(id, ended.direction, ended.state, ended.number);
}

void Agent::endCall(int id, Call &call) {
    if (m_recorder)
        m_recorder->stop(id);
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

#endif

// Why a request failed, in the user's language. A reason nobody has translated
// yet appears in the provider's words.
QString Agent::explain(const ModemReply &reply, const ModemRequest &request, bool tablet) {
    const QString &code = reply.code;
    if (code == ModemReply::notSent()) return RadioStatus::modemText("offline");
    if (code == ModemReply::noAnswer()) return tr("The cellular service did not confirm this. Check before trying again.");
    if (code == "modem_silent" || code == "modem_lost" || code == "modem_not_connected")
        return RadioStatus::modemText("silent");
    if (code == "modem_dead") return RadioStatus::modemText("dead");
    if (code == "modem_not_ready") return RadioStatus::modemText("starting");
    if (code == "no_modem") return RadioStatus::modemText("off");
    if (code == "sim_not_ready" || code == "sim_network") return tr("SIM is not ready");
    if (code == "sim_pin_required") return RadioStatus::simPrompt("pin", tablet);
    if (code == "sim_puk_required") return RadioStatus::simPrompt("puk", tablet);
    if (code == "sim_blocked") return tr("SIM blocked. Contact your carrier.");
    if (code == "emergency_unsupported") return tr("Emergency calls are unavailable. Use another phone.");
    if (code == "bad_number") return tr("Not a phone number");
    if (code == "no_call") return tr("There is no such call any more");
    if (code == "smsc_unreadable") return tr("Could not read the message center number from the SIM");
    if (code == "sim_busy" || code == "control_busy")
        return request.operation == ModemRequest::Dial ? tr("Cannot start another call right now")
                                                       : tr("The modem is busy. Try again.");
    if (code == "dial_failed") return tr("The call could not be placed");
    if (code == "answer_failed") return tr("The call could not be answered");
    if (code == "hang_up_failed") return tr("The call could not be ended");
    if (code == "dtmf_failed" || code == "no_active_call") return tr("The tone could not be sent");
    if (code == "sms_failed") return tr("The network did not accept the message");
    return reply.text;
}

#ifndef SMS_AGENT_ONLY
QString Agent::forward(const ModemRequest &operation) {
    if (!m_allowCalls) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::NotSupported, RadioStatus::unsupported(RadioStatus::Calls));
        return {};
    }
    const bool dial = operation.operation == ModemRequest::Dial;
    if (dial)
        m_dialGuard = QDeadlineTimer(30000);
    auto completed = [self = QPointer<Agent>(this), dial, attempt = m_dialGuard](bool ok) {
        if (!ok && dial && self && self->m_dialGuard == attempt)
            self->m_dialGuard = QDeadlineTimer(0);
    };
    if (!calledFromDBus()) {
        m_link->send(operation, [completed](const ModemReply &reply) { completed(reply.ok); });
        return {};
    }
    setDelayedReply(true);
    const QDBusMessage request = message();
    m_link->send(operation, [request, operation, completed](const ModemReply &reply) {
        completed(reply.ok);
        QDBusConnection::sessionBus().send(reply.ok ? request.createReply(reply.text)
                                                    : request.createErrorReply(QDBusError::Failed, explain(reply, operation)));
    }, 30000);
    return {};
}

QString Agent::Dial(const QString &number) {
    if (!m_callsSupported || !m_link->connected() || simUnavailable()) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::Failed, m_callsSupported ? unavailable() : RadioStatus::unsupported(RadioStatus::Calls));
        return {};
    }
    if (!m_calls.isEmpty() || !m_dialGuard.hasExpired()) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::Failed, tr("Cannot start another call right now"));
        return {};
    }
    const QString peer = m_dialPlan.destination(number);
    if (peer.isEmpty()) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::InvalidArgs, tr("Not a phone number"));
        return {};
    }
    return forward({ModemRequest::Dial, peer});
}

QString Agent::Answer() { return forward({ModemRequest::Answer}); }
QString Agent::HangUp() { return forward({ModemRequest::HangUp}); }

QString Agent::HangUp(int id) {
    // It ended by itself. Another one must not end in its place.
    if (!m_calls.contains(id))
        return {};
    return forward({ModemRequest::HangUp, QString::number(id)});
}

QString Agent::SendDtmf(const QString &digits) { return forward({ModemRequest::Dtmf, digits}); }

QString Agent::Calls() const {
    QJsonArray calls;
    for (auto it = m_calls.cbegin(); it != m_calls.cend(); ++it)
        calls.append(QJsonObject{{"id", it.key()}, {"direction", it->direction}, {"state", it->state}, {"number", it->number}});
    return QString::fromUtf8(QJsonDocument(calls).toJson(QJsonDocument::Compact));
}

// ------------------------------------------------------------------ recording

void Agent::setRecorder(CallRecorder *recorder, RecordRule rule) {
    m_recorder = recorder;
    m_recordRule = recorder->available() ? std::move(rule) : RecordRule();
    connect(recorder, &CallRecorder::changed, this, [this] { emit RecordingChanged(RecordingState()); });
    connect(recorder, &CallRecorder::stored, this, &Agent::RecordingsChanged);
    connect(recorder, &CallRecorder::interrupted, this, &Agent::recordingInterrupted);
}

void Agent::applyRecording(int id) {
    if (!m_recorder || !m_calls.contains(id))
        return;
    Call &call = m_calls[id];
    if (!call.record) {
        m_recorder->stop(id);
    } else if (call.state == QLatin1String("active")) {
        if (m_recorder->recording(id)) {
            m_recorder->hold(id, false);
        } else if (!m_recorder->start(id, call.row)) {
            recordingInterrupted(id, false, "file");
        }
    } else if (call.state == QLatin1String("held")) {
        m_recorder->hold(id, true);
    }
    emit RecordingChanged(RecordingState());
}

void Agent::SetRecording(int id, bool on) {
    if (!m_calls.contains(id))
        return;
    if (on && (!m_recorder || !m_recorder->available())) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::NotSupported, tr("Calls can't be recorded on this phone"));
        return;
    }
    Call &call = m_calls[id];
    call.asked = true;
    call.record = on;
    applyRecording(id);
}

QString Agent::RecordingState() const {
    QJsonArray calls;
    for (auto it = m_calls.cbegin(); it != m_calls.cend(); ++it) {
        if (!it->record)
            continue;
        const bool running = m_recorder->recording(it.key());
        const char *state = !running ? "armed" : it->state == QLatin1String("held") ? "paused"
                            : m_recorder->heard(it.key()) ? "recording" : "starting";
        calls.append(QJsonObject{{"id", it.key()}, {"state", state}, {"seconds", m_recorder->seconds(it.key())}});
    }
    const bool available = m_recorder && m_recorder->available();
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"available", available}, {"calls", calls}}).toJson(QJsonDocument::Compact));
}

bool Agent::DeleteRecording(qlonglong id) { return m_recorder && m_recorder->remove(id); }

int Agent::RecordingCount(const QStringList &numbers) const { return m_store->recordingsWith(numbers); }

void Agent::recordingInterrupted(int id, bool kept, const QString &reason) {
    if (m_calls.contains(id))
        m_calls[id].record = false;
    qWarning("phone-agent: recording of call %d ended: %s", id, reason.isEmpty() ? "no result" : qPrintable(reason));
    const bool full = reason == QLatin1String("full");
    m_notifier->show("recording", Notifier::Recording, kept ? tr("Recording stopped") : tr("Call not recorded"),
                     kept ? (full ? tr("Storage is almost full. The recording is saved up to here.")
                                  : tr("The recording is saved up to here."))
                          : full ? tr("Storage is almost full.") : tr("The sound of the call could not be recorded."));
}
#endif
