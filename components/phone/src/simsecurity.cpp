#include "simsecurity.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocalSocket>

namespace {

// Overwrites before letting go.
void wipe(QByteArray &secret) {
    secret.fill('\0');
    secret.clear();
}

} // namespace

SimSecurity::SimSecurity(const QString &socket, const QString &status, QObject *parent)
    : QObject(parent), m_socket(socket), m_status(status) {
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &SimSecurity::read);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &SimSecurity::read);
    // A replaced file can slip past the watcher.
    m_reread.setInterval(5000);
    connect(&m_reread, &QTimer::timeout, this, &SimSecurity::read);
    // The token is good for 120 seconds.
    m_expiry.setSingleShot(true);
    m_expiry.setInterval(110000);
    connect(&m_expiry, &QTimer::timeout, this, [this] { finish("stale"); });
    m_deadline.setSingleShot(true);
    m_deadline.setInterval(45000);
    connect(&m_deadline, &QTimer::timeout, this, [this] { finish(m_phase == "sending" ? "uncertain" : "failed"); });
}

SimSecurity::~SimSecurity() { forget(); }

void SimSecurity::setWatching(bool on) {
    if (on == m_watching)
        return;
    m_watching = on;
    if (on && !m_status.isEmpty()) {
        m_watcher.addPath(QFileInfo(m_status).path());
        m_reread.start();
        read();
    } else {
        m_reread.stop();
        if (const QStringList paths = m_watcher.files() + m_watcher.directories(); !paths.isEmpty())
            m_watcher.removePaths(paths);
        if (m_phase != "result")
            cancel();
    }
    emit changed();
}

void SimSecurity::read() {
    QFile file(m_status);
    QJsonObject state;
    if (file.open(QIODevice::ReadOnly)) {
        state = QJsonDocument::fromJson(file.read(262144)).object();
        if (!m_watcher.files().contains(m_status))
            m_watcher.addPath(m_status);
    }
    if (state == m_state)
        return;
    const QString lock = m_lock;
    const bool enabled = m_enabled;
    m_state = state;
    m_lock = state["sim_lock"].toString();
    m_enabled = state["sim_pin_enabled"].toBool();
    // A code typed for one state of the card must not reach another. While a
    // code is on its way the state may change, because that is its effect.
    if ((m_phase == "checking" || m_phase == "entry") &&
        (lock != m_lock || enabled != m_enabled || !available() || !ready()))
        finish("stale");
    emit changed();
}

bool SimSecurity::available() const {
    const QString modem = m_state["modem_state"].toString();
    return !m_socket.isEmpty() && m_state["hardware"].toBool() && m_state["modem"].toBool()
           && (modem.isEmpty() || modem == "ready") && m_state["capabilities"].toObject()["sim_pin"].toBool()
           && (m_lock == "pin" || m_lock == "puk" || (m_lock == "ready" && m_state["sim_pin_enabled"].isBool()));
}

bool SimSecurity::ready() const {
    return m_state["call"].toString("idle") == "idle" && !m_state["ims_stopping"].toBool()
           && m_state["busy"].toString().isEmpty();
}

QString SimSecurity::field() const {
    if (m_step == 2)
        return QStringLiteral("repeat");
    if (m_step == 1)
        return QStringLiteral("new");
    return m_action == "unblock" ? QStringLiteral("puk") : QStringLiteral("current");
}

bool SimSecurity::complete() const {
    return m_phase == "entry" && m_digits.size() >= (field() == "puk" ? 8 : 4);
}

void SimSecurity::forget() {
    wipe(m_token);
    wipe(m_digits);
    wipe(m_first);
    wipe(m_second);
    m_step = 0;
    m_expiry.stop();
}

void SimSecurity::drop() {
    m_deadline.stop();
    if (QLocalSocket *wire = m_wire) {
        m_wire = nullptr;
        wire->disconnect(this);
        wire->abort();
        wire->deleteLater();
    }
}

void SimSecurity::finish(const QString &result) {
    drop();
    forget();
    m_phase = "result";
    m_result = result;
    emit changed();
}

void SimSecurity::cancel() {
    drop();
    forget();
    m_phase = "menu";
    m_action.clear();
    m_result.clear();
    emit changed();
}

void SimSecurity::open() {
    setWatching(true);
    cancel();
    if (m_lock == "pin")
        begin("unlock");
    else if (m_lock == "puk")
        begin("unblock");
}

void SimSecurity::begin(const QString &action) {
    if (m_phase != "menu" || !available() || !ready())
        return;
    const QStringList allowed = m_lock == "pin" ? QStringList{"unlock"}
                                : m_lock == "puk" ? QStringList{"unblock"}
                                : m_enabled ? QStringList{"change", "disable"} : QStringList{"enable"};
    if (!allowed.contains(action))
        return;
    m_action = action;
    m_phase = "checking";
    emit changed();
    send("sim pin " + action.toLatin1());
}

void SimSecurity::press(const QString &digit) {
    if (m_phase != "entry" || m_digits.size() >= 8 || digit.size() != 1 || digit[0] < '0' || digit[0] > '9')
        return;
    m_digits.append(digit[0].toLatin1());
    emit changed();
}

void SimSecurity::erase() {
    if (m_phase != "entry" || m_digits.isEmpty())
        return;
    m_digits.back() = '\0';
    m_digits.chop(1);
    emit changed();
}

void SimSecurity::proceed() {
    if (!complete() || m_token.isEmpty())
        return;
    if (!last()) {
        (m_step == 0 ? m_first : m_second) = QByteArray(m_digits.constData(), m_digits.size());
        wipe(m_digits);
        ++m_step;
        emit changed();
        return;
    }
    if (multiple() && m_digits != m_second)
        return finish("mismatch");
    // Look once more: the state is only as fresh as the last notice.
    read();
    if (m_phase != "entry")
        return;
    QByteArray line = "sim pin " + m_action.toLatin1() + ' ' + m_token + ' ';
    if (multiple())
        line += m_first + ' ' + m_second + ' ';
    line += m_digits;
    // Used up before anything is sent, also for a second tap.
    m_phase = "sending";
    forget();
    emit changed();
    send(line);
    wipe(line);
}

void SimSecurity::send(const QByteArray &line) {
    drop();
    auto *wire = new QLocalSocket(this);
    m_wire = wire;
    connect(wire, &QLocalSocket::readyRead, this, [this, wire] {
        if (!wire->canReadLine() && wire->bytesAvailable() < 2048)
            return;
        const QByteArray reply = wire->readLine(2048).trimmed();
        drop();
        handle(reply.startsWith("ok ") ? QJsonDocument::fromJson(reply.mid(3)).object() : QJsonObject());
    });
    const auto lost = [this] {
        drop();
        handle({});
    };
    connect(wire, &QLocalSocket::disconnected, this, lost);
    connect(wire, &QLocalSocket::errorOccurred, this, lost, Qt::QueuedConnection);
    m_deadline.start();
    wire->connectToServer(m_socket);
    wire->write(line + '\n');
}

void SimSecurity::handle(const QJsonObject &reply) {
    if (m_phase == "sending") {
        // Without a clear answer the code may have counted. Never repeat it.
        if (!reply["accepted"].toBool() || !reply["pending"].isBool())
            finish("uncertain");
        else
            finish(reply["pending"].toBool() ? "pending" : "done");
        return;
    }
    if (m_phase != "checking")
        return;
    const QString token = reply["token"].toString();
    const int attempts = reply["attempts"].toInt();
    const bool hex = token.size() == 32 && std::all_of(token.begin(), token.end(), [](QChar c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
    if (!hex || reply["state"].toString() != m_lock || attempts < 1 || attempts > (m_action == "unblock" ? 10 : 3))
        return finish("failed");
    m_token = token.toLatin1();
    m_attempts = attempts;
    m_phase = "entry";
    m_expiry.start();
    emit changed();
}
