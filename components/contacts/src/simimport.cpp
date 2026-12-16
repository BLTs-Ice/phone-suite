#include "simimport.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

namespace {
constexpr qint64 MaxBytes = 8 * 1024 * 1024;
bool usable(const QString &text) {
    static const QRegularExpression unsafe("[\\p{Cc}\\x{2028}\\x{2029}\\x{202a}-\\x{202e}\\x{2066}-\\x{2069}]");
    return text.size() <= 768 && !text.contains(unsafe);
}
}

SimImport::SimImport(ContactBook *book, const QString &run, const QString &client, QObject *parent)
    : QObject(parent), m_book(book), m_run(run), m_client(client) {
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] { reset(tr("Could not read the SIM. Try again.")); });
}

SimImport::~SimImport() {
    if (m_events)
        m_events->disconnect(this);
    if (m_scan) {
        m_scan->disconnect(this);
        m_scan->kill();
        m_scan->waitForFinished(1000);
    }
}

QJsonObject SimImport::status() const {
    QFile file(m_run + "/status.json");
    if (!file.open(QIODevice::ReadOnly) || file.size() > 65536)
        return {};
    return QJsonDocument::fromJson(file.read(65536)).object();
}

bool SimImport::supported() const {
    return status()["capabilities"].toObject()["sim_contacts"].toBool() && QFileInfo(m_client).isExecutable();
}

void SimImport::reset(const QString &message) {
    m_timeout.stop();
    if (m_events) {
        m_events->disconnect(this);
        m_events->abort();
        m_events->deleteLater();
        m_events = nullptr;
    }
    if (m_scan) {
        m_scan->disconnect(this);
        m_scan->kill();
        m_scan->deleteLater();
        m_scan = nullptr;
    }
    m_subscribed = false;
    m_total = m_used = 0;
    m_rows.clear();
    m_cards.clear();
    m_selected.clear();
    m_message = message;
    m_phase = message.isEmpty() ? "idle" : "error";
    emit changed();
    emit selectionChanged();
}

void SimImport::cancel() { reset(); }

void SimImport::start() {
    if (m_phase != "idle" && m_phase != "error")
        return;
    if (!supported() || status()["sim_lock"] != "ready") {
        reset(tr("Insert and unlock your SIM in Mobile Data first."));
        return;
    }
    m_phase = "loading";
    m_message.clear();
    emit changed();
    // Subscribe before scanning. Any change (including a rapid swap between
    // two ready cards) discards the entire preview until a new explicit read.
    m_events = new QLocalSocket(this);
    m_events->setReadBufferSize(4096);
    connect(m_events, &QLocalSocket::connected, this, [this] { m_events->write("sim events\n"); });
    connect(m_events, &QLocalSocket::readyRead, this, &SimImport::readEvents);
    auto lost = [this] { reset(tr("SIM changed or disconnected. Read it again.")); };
    connect(m_events, &QLocalSocket::errorOccurred, this, lost);
    connect(m_events, &QLocalSocket::disconnected, this, lost);
    m_timeout.start(10000);
    m_events->connectToServer(m_run + "/control.sock");
}

void SimImport::readEvents() {
    while (m_events && m_events->canReadLine()) {
        const QByteArray line = m_events->readLine().trimmed();
        if (!m_subscribed && line == "ok") {
            m_subscribed = true;
            continue;
        }
        const auto event = QJsonDocument::fromJson(line).object();
        if (!m_subscribed || m_phase != "loading" || m_scan || event["event"] != "sim"
            || event["kind"] != "snapshot" || event["state"] != "ready") {
            reset(tr("SIM changed or disconnected. Read it again."));
            return;
        }
        readBook();
    }
    if (m_events && m_events->bytesAvailable() >= 4096)
        reset(tr("Could not read the SIM. Try again."));
}

void SimImport::readBook() {
    m_scan = new QProcess(this);
    m_scan->setStandardErrorFile(QProcess::nullDevice());
    m_scan->setStandardInputFile(QProcess::nullDevice());
    auto fail = [this] { reset(tr("Could not read the SIM. Try again.")); };
    connect(m_scan, &QProcess::errorOccurred, this, fail);
    connect(m_scan, &QProcess::readyReadStandardOutput, this, [this, fail] {
        if (m_scan->bytesAvailable() > MaxBytes)
            fail();
    });
    connect(m_scan, &QProcess::finished, this, [this, fail](int code, QProcess::ExitStatus exit) {
        if (code || exit != QProcess::NormalExit || !preview(m_scan->readAllStandardOutput())) {
            fail();
            return;
        }
        m_scan->deleteLater();
        m_scan = nullptr;
        m_timeout.stop();
        m_phase = "review";
        emit changed();
        emit selectionChanged();
    });
    m_timeout.start(120000);
    m_scan->start(m_client, {"sim", "contacts", "list"});
}

bool SimImport::preview(const QByteArray &result) {
    if (result.size() > MaxBytes || !result.startsWith("ok ") || status()["sim_lock"] != "ready")
        return false;
    const auto data = QJsonDocument::fromJson(result.mid(3)).object();
    m_total = data["total"].toInt(-1);
    m_used = data["used"].toInt(-1);
    if (m_total < 1 || m_total > 16 * 254 || data["scanned"].toInt(-1) != m_total || data.contains("next")
        || m_used < 0 || m_used > m_total || data["free"].toInt(-1) != m_total - m_used
        || !data["contacts"].isArray() || data["contacts"].toArray().size() != m_used)
        return false;

    QSet<QString> known;
    for (const auto &entry : m_book->entries())
        known.insert(ContactBook::fingerprint(entry.contact));
    int last = 0;
    static const QRegularExpression numberPattern("\\A\\+?[0-9*#]{1,20}\\z");
    for (const auto &item : data["contacts"].toArray()) {
        const auto row = item.toObject();
        const int slot = row["slot"].toInt();
        if (slot <= last || slot > m_total)
            return false;
        last = slot;
        if (!row["complete"].toBool() || row["hidden"].toBool() || row["extension"].toBool()
            || row["empty"].toBool() || !row["name"].isString() || !row["number"].isString())
            continue;
        Contact card;
        card.name = row["name"].toString().trimmed();
        const QString number = row["number"].toString();
        if (!usable(card.name) || (card.name.isEmpty() && number.isEmpty())
            || (!number.isEmpty() && !numberPattern.match(number).hasMatch()))
            continue;
        if (!number.isEmpty())
            card.phones << Contact::Field{"cell", number};
        QStringList emails;
        for (const auto &address : row["emails"].toArray()) {
            const QString mail = address.toString().trimmed();
            if (usable(mail) && mail.contains('@') && !emails.contains(mail, Qt::CaseInsensitive)) {
                emails << mail;
                card.emails << Contact::Field{"", mail};
            }
        }
        const auto key = ContactBook::fingerprint(card);
        if (known.contains(key))
            continue;
        known.insert(key);
        m_selected.insert(m_cards.size());
        m_cards << card;
        m_rows << QVariantMap{{"name", card.displayName()}, {"number", number},
                             {"emails", emails.join(", ")}, {"partial", row["email_incomplete"].toBool()}};
    }
    return true;
}

void SimImport::select(int row, bool value) {
    if (m_phase != "review" || row < 0 || row >= m_cards.size())
        return;
    if (value)
        m_selected.insert(row);
    else
        m_selected.remove(row);
    emit selectionChanged();
}

void SimImport::selectAll(bool value) {
    if (m_phase != "review")
        return;
    m_selected.clear();
    if (value)
        for (int i = 0; i < m_cards.size(); ++i)
            m_selected.insert(i);
    emit selectionChanged();
}

void SimImport::save() {
    if (m_phase != "review" || m_selected.isEmpty())
        return;
    if (!m_events || m_events->state() != QLocalSocket::ConnectedState || m_events->bytesAvailable()
        || status()["sim_lock"] != "ready") {
        reset(tr("SIM changed or disconnected. Read it again."));
        return;
    }
    QList<Contact> chosen;
    for (int i = 0; i < m_cards.size(); ++i)
        if (m_selected.contains(i))
            chosen << m_cards.at(i);
    reset();
    m_book->reload();
    const int count = m_book->importCards("phone", chosen);
    emit imported(count, m_book->error());
}
