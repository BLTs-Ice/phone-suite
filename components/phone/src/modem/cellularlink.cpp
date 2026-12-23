#include "cellularlink.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QRegularExpression>
#include <memory>

CellularLink::CellularLink(const QString &control, const QString &events, QObject *parent)
    : Modem(parent), m_control(control), m_eventPath(events.isEmpty() ? control : events) {
    m_retry.setSingleShot(true);
    m_retry.setInterval(2000);
    connect(&m_retry, &QTimer::timeout, this, &CellularLink::openEvents);
}

void CellularLink::start() { openEvents(); }

void CellularLink::openEvents() { subscribe(true); }

void CellularLink::subscribe(bool complete) {
    m_complete = complete;
    if (m_events) {
        m_events->disconnect(this);
        m_events->deleteLater();
    }
    m_events = new QLocalSocket(this);
    m_buffer.clear();
    m_confirmed = false;
    connect(m_events, &QLocalSocket::connected, this,
            [this] { m_events->write(m_complete ? "events all\n" : "events\n"); });
    connect(m_events, &QLocalSocket::readyRead, this, &CellularLink::readEvents);
    connect(m_events, &QLocalSocket::disconnected, this, &CellularLink::lost);
    connect(m_events, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) { lost(); });
    m_events->connectToServer(m_eventPath);
}

void CellularLink::lost() {
    if (m_connected) {
        m_connected = false;
        emit connectedChanged(false);
    }
    if (!m_retry.isActive())
        m_retry.start();
}

void CellularLink::readEvents() {
    m_buffer += m_events->readAll();
    qsizetype end;
    while ((end = m_buffer.indexOf('\n')) >= 0) {
        if (end > 65536) {
            m_events->abort();
            return;
        }
        const QByteArray line = m_buffer.left(end).trimmed();
        m_buffer.remove(0, end + 1);
        if (!m_confirmed) {
            m_confirmed = line == "ok";
            if (!m_confirmed) {
                if (m_complete && line.startsWith("error")) {
                    subscribe(false);
                    return;
                }
                m_events->abort();
                return;
            }
            m_connected = true;
            emit connectedChanged(true);
            continue;
        }
        const QJsonObject event = QJsonDocument::fromJson(line).object();
        const QString kind = event.value("event").toString();
        if (kind == QLatin1String("call"))
            emit callEvent(event);
        else if (kind == QLatin1String("sim"))
            emit simEvent(event);
        else if (kind == QLatin1String("sms"))
            emit smsRecord(event.value("record").toString());
        else if (kind == QLatin1String("status"))
            emit statusEvent(event.value("status").toObject());
        else if (kind == QLatin1String("ready"))
            emit ready();
    }
    if (m_buffer.size() > 65536)
        m_events->abort();
}

namespace {

// One command's connection: what has arrived, and whether it is answered.
struct Pending {
    QByteArray answer;
    bool sent = false;
    bool done = false;
};

ModemReply parse(const QByteArray &answer) {
    const QString text = QString::fromUtf8(answer).trimmed();
    if (text.startsWith('{')) {
        const auto o = QJsonDocument::fromJson(answer).object();
        if (!o["ok"].isBool())
            return {false, "Incomplete modem response", ModemReply::noAnswer(), {}};
        return {o["ok"].toBool(), o["message"].toString(), o["code"].toString(), o["result"]};
    }
    if (text == QLatin1String("ok"))
        return {true, {}, {}, {}};
    if (!text.startsWith(QLatin1String("ok ")))
        return {false, text.startsWith(QLatin1String("error: ")) ? text.mid(7) : text, {}, {}};
    ModemReply reply{true, text.mid(3), {}, {}};
    // The older service names the parts of a sent message this way.
    static const QRegularExpression list("^reference=([0-9,]+)$");
    if (const auto match = list.match(reply.text); match.hasMatch()) {
        QJsonArray references;
        for (const QString &reference : match.captured(1).split(',', Qt::SkipEmptyParts))
            references << reference.toInt();
        reply.result = QJsonObject{{"reference", references}};
    }
    return reply;
}

QByteArray encode(const ModemRequest &request) {
    const auto &arg = request.argument;
    static const QRegularExpression number(R"(\A\+?[0-9*#]{1,64}\z)");
    static const QRegularExpression tones(R"(\A[0-9*#A-Da-d]{1,64}\z)");
    static const QRegularExpression call(R"(\A[0-9]{1,5}\z)");
    static const QRegularExpression record(R"(\A[0-9]{1,24}\.json\z)");
    switch (request.operation) {
    case ModemRequest::Answer: return "answer";
    case ModemRequest::SimStatus: return "sim pin status";
    case ModemRequest::HangUp:
        if (arg.isEmpty()) return "hang-up";
        if (call.match(arg).hasMatch()) return "hang-up " + arg.toLatin1();
        break;
    case ModemRequest::Dial:
        if (number.match(arg).hasMatch()) return "dial " + arg.toLatin1();
        break;
    case ModemRequest::Dtmf:
        if (tones.match(arg).hasMatch()) return "dtmf " + arg.toLatin1();
        break;
    case ModemRequest::SendSms:
        if (number.match(arg).hasMatch() && !request.body.isEmpty())
            return "sms-send " + arg.toLatin1() + ' ' + request.body.toUtf8().toBase64();
        break;
    case ModemRequest::ReadSms:
        if (record.match(arg).hasMatch()) return "sms-read " + arg.toLatin1();
        break;
    case ModemRequest::AckSms:
        if (record.match(arg).hasMatch()) return "sms-ack " + arg.toLatin1();
        break;
    }
    return {};
}

} // namespace

void CellularLink::send(const ModemRequest &request, Reply reply, int timeoutMs) {
    QByteArray command = encode(request);
    if (command.isEmpty()) {
        reply({false, "Invalid modem request", {}, {}});
        return;
    }
    if (m_complete && m_connected)
        command.prepend("json "); // errors come with their codes
    auto *socket = new QLocalSocket(this);
    auto *timer = new QTimer(socket);
    const auto pending = std::make_shared<Pending>();
    auto finish = [socket, pending, reply](const QString &failure) {
        if (pending->done)
            return;
        pending->done = true;
        pending->answer += socket->readAll();
        if (!pending->answer.trimmed().isEmpty())
            reply(parse(pending->answer));
        else
            reply({false, failure, pending->sent ? ModemReply::noAnswer() : ModemReply::notSent(), {}});
        socket->deleteLater();
    };
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, socket, [finish] { finish(QStringLiteral("timeout")); });
    connect(socket, &QLocalSocket::connected, socket, [socket, pending, command] {
        pending->sent = true;
        socket->write(command + '\n');
    });
    connect(socket, &QLocalSocket::readyRead, socket, [socket, pending, finish] {
        pending->answer += socket->readAll();
        if (pending->answer.size() > 65536) {
            pending->answer.clear();
            finish("Modem response is too large");
            socket->abort();
        }
    });
    // The service closes the connection after its reply: that is not a failure.
    connect(socket, &QLocalSocket::disconnected, socket, [finish] { finish("The connection was closed"); });
    connect(socket, &QLocalSocket::errorOccurred, socket, [socket, finish] { finish(socket->errorString()); });
    timer->start(timeoutMs);
    socket->connectToServer(m_control);
}
