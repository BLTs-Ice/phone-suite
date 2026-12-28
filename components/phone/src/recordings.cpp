#include "recordings.h"

#include "backend.h"
#include "callrecorder.h"
#include "callstore.h"
#include "contactbook.h"
#include "phoneclient.h"
#include "phonenumber.h"
#include "settingsfile.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

namespace {

const QStringList Roles{"recordingId", "callId", "peer", "name", "photo", "direction", "started", "seconds", "path"};

QStringList numbersOf(const QVariantList &phones) {
    QStringList numbers;
    for (const QVariant &phone : phones)
        numbers << phone.toMap().value("value").toString();
    return numbers;
}

QStringList keysOf(const QStringList &numbers) {
    QStringList keys;
    for (const QString &number : numbers)
        keys << PhoneNumber::key(number);
    keys.removeAll(QString());
    return keys;
}

} // namespace

Recordings::Recordings(CallStore *store, PhoneClient *client, Backend *backend, const QString &settings,
                       const QString &program, QObject *parent)
    : QObject(parent), m_store(store), m_client(client), m_backend(backend), m_settings(SettingsFile::path(settings)),
      m_program(program.isEmpty() ? CallRecorder::installedProgram() : program),
      m_downloads(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)),
      m_models(m_settings, store->directory() + "/models"),
      m_transcript(backend, &m_models, QFileInfo(m_program).absolutePath() + "/phone-transcribe"),
      m_rules(RecordingRules::load(m_settings)), m_all(Roles, "recordingId"), m_listed(Roles, "recordingId") {
    connect(m_client, &PhoneClient::recordingChanged, this, &Recordings::setState);
    connect(m_client, &PhoneClient::recordingsChanged, this, &Recordings::reload);
    const auto ask = [this] {
        if (m_client->available())
            m_client->recordingState([this](const QString &json) { setState(json); });
        else
            setState({});
    };
    connect(m_client, &PhoneClient::availableChanged, this, ask);
    connect(m_client, &PhoneClient::availableChanged, this, &Recordings::reload);
    connect(m_backend, &Backend::callChanged, this, [this] {
        // Nothing plays over a call.
        if (m_backend->inCall())
            pause();
        emit callChanged();
    });
    connect(m_backend, &Backend::contactBookChanged, this, [this] {
        reload();
        emit rulesChanged();
    });
    reload();
    ask();
}

Recordings::~Recordings() { pause(); }

void Recordings::setContactBook(ContactBook *book) {
    m_book = book;
    reload();
    emit rulesChanged();
}

// ------------------------------------------------------------------ the call

void Recordings::setState(const QString &json) {
    const QJsonObject state = QJsonDocument::fromJson(json.toUtf8()).object();
    m_available = state["available"].toBool();
    m_calls.clear();
    const double now = double(QDateTime::currentMSecsSinceEpoch());
    for (const auto value : state["calls"].toArray()) {
        const QJsonObject call = value.toObject();
        const double seconds = call["seconds"].toDouble();
        m_calls.insert(call["id"].toInt(), {call["state"].toString(), seconds, now - seconds * 1000});
    }
    emit callChanged();
}

QString Recordings::callState() const { return m_calls.value(m_backend->callId()).state; }

double Recordings::callSince() const {
    return callState() == QLatin1String("recording") ? m_calls.value(m_backend->callId()).since : 0;
}

double Recordings::callSeconds() const { return m_calls.value(m_backend->callId()).seconds; }

void Recordings::toggle() {
    if (m_available && m_backend->inCall())
        m_client->setRecording(m_backend->callId(), callState().isEmpty(), {});
}

// ------------------------------------------------------------------ the rules

RecordingRules::People &Recordings::people() {
    return m_rules.mode == RecordingRules::Except ? m_rules.except : m_rules.only;
}

int Recordings::chosenCount() const {
    // Not those deleted from the book since.
    int count = 0;
    for (const QString &key : people().keys)
        count += m_book && m_book->find(key);
    return count;
}

void Recordings::save() {
    m_unsaved = !m_rules.save(m_settings);
    // Show what counts, not what was asked for.
    if (m_unsaved)
        m_rules = RecordingRules::load(m_settings);
    emit rulesChanged();
}

void Recordings::setAutomatic(const QString &mode) {
    m_rules.mode = RecordingRules::modeNamed(mode);
    save();
}

void Recordings::setChosen(const QString &contact, bool on) {
    QStringList &keys = people().keys;
    keys.removeAll(contact);
    if (on)
        keys << contact;
    save();
}

void Recordings::setUnknownChosen(bool on) {
    people().unknown = on;
    save();
}

void Recordings::acceptNotice() {
    m_rules.noticed = true;
    save();
}

// ------------------------------------------------------------------ the list

void Recordings::reload() {
    m_rows = m_store->recordings();
    for (QVariantMap &row : m_rows) {
        const QString peer = row.value("peer").toString();
        row.insert("name", m_backend->displayName(peer));
        // displayName falls back to a phone number. Never use that fallback in a prompt.
        row.insert("contactName", m_book ? m_book->nameFor(peer) : QString());
        row.insert("photo", m_backend->photoFor(peer));
    }
    m_all.setRows(m_rows);
    if (!m_current.isEmpty()) {
        const auto same = [this](const QVariantMap &row) { return row.value("recordingId") == m_current.value("recordingId"); };
        const auto row = std::find_if(m_rows.cbegin(), m_rows.cend(), same);
        if (row == m_rows.cend())
            back();
        else
            m_current = *row;
    }
    showList();
    emit listChanged();
}

void Recordings::showList() {
    QList<QVariantMap> rows;
    for (const QVariantMap &row : std::as_const(m_rows))
        if (m_call ? row.value("callId").toDouble() == m_call : m_peers.contains(PhoneNumber::key(row.value("peer").toString())))
            rows << row;
    m_listed.setRows(rows);
    if (rows.isEmpty()) {
        m_call = 0;
        m_peers.clear();
    }
    emit viewChanged();
}

int Recordings::countFor(const QVariantList &phones) const {
    const QStringList peers = keysOf(numbersOf(phones));
    return int(std::count_if(m_rows.cbegin(), m_rows.cend(), [&](const QVariantMap &row) {
        return peers.contains(PhoneNumber::key(row.value("peer").toString()));
    }));
}

void Recordings::showPerson(const QString &name, const QVariantList &phones) {
    close();
    m_title = name;
    m_peers = keysOf(numbersOf(phones));
    showList();
}

void Recordings::showNumbers(const QStringList &numbers) {
    if (numbers.isEmpty())
        return;
    close();
    m_title = m_backend->displayName(numbers.first());
    m_peers = keysOf(numbers);
    showList();
}

void Recordings::showCall(double call) {
    close();
    m_call = call;
    showList();
    if (m_listed.rowCount() == 1) {
        const auto only = m_listed.get(0).value("recordingId").toDouble();
        close();
        open(only);
    } else {
        m_title = m_listed.get(0).value("name").toString();
        emit viewChanged();
    }
}

QString Recordings::view() const {
    if (!m_current.isEmpty())
        return QStringLiteral("player");
    return m_call || !m_peers.isEmpty() ? QStringLiteral("list") : QString();
}

void Recordings::open(double recording) {
    for (const QVariantMap &row : std::as_const(m_rows))
        if (row.value("recordingId").toDouble() == recording) {
            pause();
            m_current = row;
            m_length = row.value("seconds").toDouble();
            m_position = 0;
            m_transcript.show(row.value("path").toString(), m_length);
            say({});
            emit viewChanged();
            emit playerChanged();
        }
}

void Recordings::back() {
    pause();
    if (!m_current.isEmpty()) {
        m_current.clear();
        m_transcript.show({});
        say({});
    } else {
        m_call = 0;
        m_peers.clear();
    }
    emit viewChanged();
}

void Recordings::close() {
    if (view() == QLatin1String("player"))
        back();
    if (view() == QLatin1String("list"))
        back();
}

// ------------------------------------------------------------------ the player

void Recordings::playOrPause() {
    if (m_player)
        pause();
    else
        play();
}

// The player runs only while something is heard, so a page that is left open
// keeps neither the sound nor the phone awake.
void Recordings::play() {
    if (m_current.isEmpty() || m_backend->inCall())
        return;
    say({});
    if (m_position >= m_length - .1)
        m_position = 0;
    auto *player = new QProcess(this);
    m_player = player;
    player->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    const auto fail = [this, player] {
        if (m_player != player)
            return;
        pause();
        say(tr("This recording can't be played."), true);
    };
    connect(player, &QProcess::readyReadStandardOutput, this, [this, player] {
        while (m_player == player && player->canReadLine()) {
            const auto words = player->readLine().trimmed().split(' ');
            if (words[0] == "at") {
                m_position = words.value(1).toDouble();
            } else if (words[0] == "length") {
                m_length = words.value(1).toDouble();
            } else if (words[0] == "end") {
                pause();
                m_position = m_length;
            }
            emit playerChanged();
        }
    });
    connect(player, &QProcess::finished, this, fail);
    connect(player, &QProcess::errorOccurred, this, fail);
    if (m_keepAwake)
        m_awake = m_keepAwake();
    player->start(m_program, {"play", m_current.value("path").toString(), QString::number(m_position, 'f', 2),
                              QString::number(m_speed)});
    emit playerChanged();
}

void Recordings::pause() {
    if (!m_player)
        return;
    QProcess *player = std::exchange(m_player, nullptr);
    m_awake.reset();
    // It ends with its input.
    player->disconnect(this);
    player->closeWriteChannel();
    connect(player, &QProcess::finished, player, &QObject::deleteLater);
    if (player->state() == QProcess::NotRunning)
        player->deleteLater();
    emit playerChanged();
}

void Recordings::seek(double seconds) {
    m_position = qBound(0., seconds, m_length);
    if (m_player)
        m_player->write("seek " + QByteArray::number(m_position, 'f', 2) + '\n');
    emit playerChanged();
}

void Recordings::nextSpeed() {
    m_speed = m_speed >= 2 ? 1 : m_speed + .5;
    if (m_player)
        m_player->write("speed " + QByteArray::number(m_speed) + '\n');
    emit playerChanged();
}

void Recordings::remove() {
    if (m_current.isEmpty())
        return;
    pause();
    if (m_transcript.running())
        m_transcript.cancel();
    // The agent's signal takes it off the list, and closes this page.
    m_client->deleteRecording(m_current.value("recordingId").toLongLong(), [this](bool ok, const QString &) {
        if (!ok)
            say(tr("The recording could not be deleted."), true);
    });
}

void Recordings::copy() {
    if (m_current.isEmpty())
        return;
    QString name = m_current.value("name").toString();
    static const QRegularExpression unfit(QStringLiteral("[/\\\\:*?\"<>|\\x00-\\x1f]"));
    name.replace(unfit, " ");
    while (name.startsWith('.'))
        name.remove(0, 1);
    const auto time = QDateTime::fromMSecsSinceEpoch(m_current.value("started").toLongLong());
    const QString base = QDir(m_downloads).filePath(name.simplified().left(60) + time.toString(" yyyy-MM-dd HH.mm"));
    QString path = base + ".opus";
    for (int i = 2; QFile::exists(path); ++i)
        path = QStringLiteral("%1 (%2).opus").arg(base).arg(i);
    QDir().mkpath(m_downloads);
    if (QFile::copy(m_current.value("path").toString(), path))
        say(tr("Copied to Downloads"));
    else
        say(tr("The recording could not be copied."), true);
}

void Recordings::say(const QString &message, bool failed) {
    m_message = message;
    m_failed = failed;
    emit messageChanged();
}
