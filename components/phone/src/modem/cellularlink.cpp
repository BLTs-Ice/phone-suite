#include "cellularlink.h"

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

void CellularLink::openEvents() {
    if (m_events) {
        m_events->disconnect(this);
        m_events->deleteLater();
    }
    m_events = new QLocalSocket(this);
    m_buffer.clear();
    m_confirmed = false;
    connect(m_events, &QLocalSocket::connected, this, [this] { m_events->write("events\n"); });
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
    }
    if (m_buffer.size() > 65536)
        m_events->abort();
}

namespace {

// One command's connection: what has arrived, and whether it is answered.
struct Pending {
    QByteArray answer;
    bool done = false;
};

QByteArray encode(const ModemRequest &request) {
    const auto &arg = request.argument;
    static const QRegularExpression number(R"(\A\+?[0-9*#]{1,64}\z)");
    static const QRegularExpression tones(R"(\A[0-9*#A-Da-d]{1,64}\z)");
    static const QRegularExpression record(R"(\A[0-9]{1,24}\.json\z)");
    switch (request.operation) {
    case ModemRequest::Answer: return "answer";
    case ModemRequest::HangUp: return "hang-up";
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
    case ModemRequest::AckSms:
        if (record.match(arg).hasMatch()) return "sms-ack " + arg.toLatin1();
        break;
    }
    return {};
}

} // namespace

void CellularLink::send(const ModemRequest &request, Reply reply, int timeoutMs) {
    const QByteArray command = encode(request);
    if (command.isEmpty()) {
        reply(false, "Invalid modem request");
        return;
    }
    auto *socket = new QLocalSocket(this);
    auto *timer = new QTimer(socket);
    const auto pending = std::make_shared<Pending>();
    auto finish = [socket, pending, reply](bool connectedOk, const QString &failure) {
        if (pending->done)
            return;
        pending->done = true;
        pending->answer += socket->readAll();
        const QString text = QString::fromUtf8(pending->answer).trimmed();
        if (!connectedOk)
            reply(false, failure);
        else if (text == QLatin1String("ok") || text.startsWith(QLatin1String("ok ")))
            reply(true, text.mid(3));
        else
            reply(false, text.startsWith(QLatin1String("error: ")) ? text.mid(7) : text);
        socket->deleteLater();
    };
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, socket, [finish] { finish(false, QStringLiteral("timeout")); });
    connect(socket, &QLocalSocket::connected, socket, [socket, command] { socket->write(command + '\n'); });
    connect(socket, &QLocalSocket::readyRead, socket, [socket, pending, finish] {
        pending->answer += socket->readAll();
        if (pending->answer.size() > 65536) {
            finish(false, "Modem response is too large");
            socket->abort();
        }
    });
    connect(socket, &QLocalSocket::disconnected, socket, [finish] { finish(true, {}); });
    connect(socket, &QLocalSocket::errorOccurred, socket, [socket, finish](QLocalSocket::LocalSocketError error) {
        // The service closes the connection after its reply: that is not a failure.
        if (error == QLocalSocket::PeerClosedError)
            finish(true, {});
        else
            finish(false, socket->errorString());
    });
    timer->start(timeoutMs);
    socket->connectToServer(m_control);
}
