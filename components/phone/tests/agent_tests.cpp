// The phone agent against a fake cellular service: a local socket that
// speaks the service's protocol (a subscription, then one command per connection).
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>
#include <cmath>

#include "agent.h"
#include "callrecorder.h"
#include "callstore.h"
#include "contactbook.h"
#include "modem/cellularlink.h"
#include "modem/endpoints.h"
#include "notifier.h"
#include "phonenumber.h"
#include "recordingrules.h"
#include "settingsfile.h"
#include "store.h"

namespace {

const QString Number = QStringLiteral("+15550100"); // a fictional number

class FakeNotifier : public Notifier {
public:
    struct Shown {
        QString key;
        Kind kind;
        QString summary, body;
        bool urgent;
    };
    void show(const QString &key, Kind kind, const QString &summary, const QString &body, bool urgent) override {
        shown << Shown{key, kind, summary, body, urgent};
        open.insert(key);
    }
    void withdraw(const QString &key) override { open.remove(key); }
    QList<Shown> shown;
    QSet<QString> open;
};

class FakeRinger : public Ringer {
public:
    void start() override { m_ringing = true; ++starts; }
    void stop() override { m_ringing = false; }
    int starts = 0;
};

// The cellular service's control socket. By default it is the first version,
// which knows neither `events all` nor the prefix `json`.
class FakeService : public QObject {
public:
    explicit FakeService(const QString &path) {
        QLocalServer::removeServer(path);
        server.listen(path);
        connect(&server, &QLocalServer::newConnection, this, [this] {
            while (QLocalSocket *conn = server.nextPendingConnection()) {
                connect(conn, &QLocalSocket::readyRead, this, [this, conn] {
                    if (!conn->canReadLine())
                        return;
                    const QString line = QString::fromUtf8(conn->readLine()).trimmed();
                    if (line == QLatin1String("events") || (current && line == QLatin1String("events all"))) {
                        conn->write("ok\n");
                        events = conn;
                        for (const auto &event : std::as_const(present))
                            emitEvent(event);
                        return;
                    }
                    if (line == QLatin1String("events all") || (!current && line.startsWith("json "))) {
                        conn->write("error: Unknown command\n");
                        conn->disconnectFromServer();
                        return;
                    }
                    if (current) {
                        serve(conn, line);
                        return;
                    }
                    commands << line;
                    if (line.startsWith(QLatin1String("sms-ack ")))
                        QFile::remove(spool + '/' + line.mid(8));
                    const QString command = line.section(' ', 0, 0);
                    conn->write((replies.value(command, QStringLiteral("ok")) + '\n').toUtf8());
                    conn->disconnectFromServer();
                });
            }
        });
    }
    void serve(QLocalSocket *conn, const QString &line) {
        QVERIFY2(line.startsWith("json "), qPrintable(line));
        commands << line.mid(5);
        const QString command = commands.last().section(' ', 0, 0);
        const QString record = commands.last().section(' ', 1);
        if (mute.contains(command)) {
            conn->disconnectFromServer();
            return;
        }
        QJsonObject answer{{"ok", true}, {"result", results.value(command)}};
        if (command == "sms-read" && !results.contains(command)) {
            QFile file(spool + '/' + record);
            answer = file.open(QIODevice::ReadOnly)
                ? QJsonObject{{"ok", true}, {"result", QJsonDocument::fromJson(file.readAll()).object()}}
                : QJsonObject{{"ok", false}, {"code", "bad_record"}, {"args", QJsonArray()}, {"message", "Not a message record name"}};
        }
        if (command == "sms-ack")
            QFile::remove(spool + '/' + record);
        if (errors.contains(command))
            answer = {{"ok", false}, {"code", errors[command]}, {"args", QJsonArray()}, {"message", "In the service's words"}};
        conn->write(QJsonDocument(answer).toJson(QJsonDocument::Compact) + '\n');
        conn->disconnectFromServer();
    }
    void emitEvent(const QJsonObject &event) {
        QVERIFY(events);
        events->write(QJsonDocument(event).toJson(QJsonDocument::Compact) + '\n');
        events->flush();
    }
    QLocalServer server;
    QPointer<QLocalSocket> events;
    QStringList commands;
    QHash<QString, QString> replies;
    QString spool;
    bool current = false;
    QList<QJsonObject> present; // what a new subscriber hears first
    QHash<QString, QJsonValue> results;
    QHash<QString, QString> errors;
    QSet<QString> mute; // closes these without an answer
};

QJsonObject smsRecord(const QString &text, const QJsonArray &part = {}) {
    QJsonObject sms{{"sender", Number}, {"text", text}, {"time", "2026-12-11T10:00:00+03:00"},
                    {"alphabet", "gsm7"}, {"part", part.isEmpty() ? QJsonValue() : QJsonValue(part)}};
    return {{"kind", "sms"}, {"time", 1796979545.0}, {"sms", sms}};
}

bool writeRecord(const QString &spool, const QString &name, const QJsonObject &record) {
    QFile file(spool + '/' + name);
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(record).toJson()) > 0;
}

QJsonObject call(int id, const QString &direction, const QString &state) {
    return {{"event", "call"}, {"id", id}, {"direction", direction}, {"state", state}, {"number", Number}, {"cause", 0}};
}

} // namespace

class AgentTests : public QObject {
    Q_OBJECT
    QTemporaryDir configHome;

private slots:
    void initTestCase() {
        QVERIFY(configHome.isValid());
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(configHome.path()));
        qputenv("XDG_CONFIG_DIRS", QFile::encodeName(configHome.path()));
        for (const auto key : {"PHONE_MODEM_CONFIG", "PHONE_CELLULAR_SOCKET", "PHONE_SPOOL"})
            qunsetenv(key);
    }
    void separateModemEndpoints();
    void rejectsIncompleteProfiles();
    void profileSelection();
    void bundledProfileUpgrade();
    void modemSwapDoesNotReuseSpool();
    void numbersAreNormalized();
    void storeImportsOnceAndAssemblesParts();
    void deliveryReportsUpdateTheSentMessage();
    void unreadableRecordsAreKept();
    void spoolIsImportedThenAcknowledged();
    void simTransitionsAreConfirmedOnce();
    void quickSwapRequiresFreshStatus();
    void callHandoverUpdatesOnlyTheBearer();
    void incomingCallRingsUntilAnswered();
    void refusesConcurrentDialRequests();
    void withoutAWindowTheCallIsANotification();
    void unansweredCallIsMissed();
    void sendSmsRecordsTheResult();
    void markReadClearsAConversation();
    void callSurvivesAServiceCrash();
    void callThatDidNotComeBackIsOver();
    void reusedCallIdIsANewCall();
    void serviceThatStaysAwayEndsItsCalls();
    void recordsAreReadOverTheSocket();
    void quickSwapAsksForTheCard();
    void statusEventsCarryModemAndBearer();
    void providerCanLimitCallsAndMessagesSeparately();
    void tabletAllowsSmsButNeverHandlesCalls();
    void disabledSmsStopsQueuedMessages();
    void bearerOutlastsASecondCall();
    void errorsAreExplained();
    void messageWithoutAnAnswerIsNotRepeated();
    void hangUpNamesTheCall();
    void incomingCallLightsTheScreen();
    void glyphsAreTheShellFontsEnvelopeAndHandsets();
    void ringtonesAreLoudAndEndQuietly();
    void ringerPlaysTheChosenTone();
    void recordingRulesChooseCalls();
    void ruleRecordsAnsweredCalls();
    void askedRecordingWaitsForTheAnswer();
    void heldCallPausesItsRecording();
    void failedRecordingsAreExplained();
    void interruptedRecordingsAreCompleted();
    void recordingsAreCountedAndDeleted();

private:
    struct Rig {
        QTemporaryDir dir;
        QString spool;
        std::unique_ptr<FakeService> service;
        std::unique_ptr<Store> store;
        std::unique_ptr<CellularLink> link;
        FakeNotifier notifier;
        FakeRinger ringer;
        std::unique_ptr<Agent> agent;
        std::unique_ptr<CallRecorder> recorder;
        std::shared_ptr<int> awake = std::make_shared<int>(0);
        bool covered = false; // by the recording rule
        QString recordings() const { return dir.filePath("recordings"); }
        // What the recorder was told.
        QStringList told() const {
            QFile file(dir.filePath("told"));
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts) : QStringList();
        }
        // Whether the phone window shows when asked, and how often it was.
        bool windowShows = true;
        int windowAsked = 0;
    };
    // With the present service, which reports everything over one connection.
    std::unique_ptr<Rig> currentRig(const QList<QJsonObject> &calls = {}) {
        auto r = rig();
        r->service->current = true;
        present(*r, calls);
        return r;
    }
    static void present(Rig &r, const QList<QJsonObject> &calls, const QString &modem = "ready") {
        r.service->present = {{{"event", "status"}, {"status", QJsonObject{{"modem_state", modem}}}},
                              {{"event", "sim"}, {"kind", "snapshot"}, {"state", "ready"}}};
        r.service->present << calls << QJsonObject{{"event", "ready"}};
    }
    static void dropped(Rig &r) {
        r.service->events->abort();
        QTRY_VERIFY(!r.link->connected());
    }
    std::unique_ptr<Rig> rig(bool allowCalls = true) {
        auto r = std::make_unique<Rig>();
        r->spool = r->dir.filePath("spool");
        QDir().mkpath(r->spool);
        const QString socket = r->dir.filePath("control.sock");
        r->service = std::make_unique<FakeService>(socket);
        r->service->spool = r->spool;
        r->store = std::make_unique<Store>(r->dir.filePath("phone.sqlite"));
        r->store->open();
        r->link = std::make_unique<CellularLink>(socket);
        r->agent = std::make_unique<Agent>(r->store.get(), r->link.get(), &r->notifier, &r->ringer, r->spool, nullptr, allowCalls);
        r->agent->setWindowOpener([rig = r.get()](std::function<void(bool)> done) {
            ++rig->windowAsked;
            done(rig->windowShows);
        });
        return r;
    }
    // With a recorder that writes no sound: it notes what it is told, and
    // answers with `last` when it is stopped, or at once if `early`.
    std::unique_ptr<Rig> recordingRig(const QByteArray &last = "saved 4.0", bool early = false) {
        auto r = rig();
        const QString program = r->dir.filePath("phone-recording");
        QFile file(program);
        if (file.open(QIODevice::WriteOnly))
            file.write("#!/bin/bash\nif [[ $1 == length ]]; then cat \"$2\"; exit; fi\n"
                       "echo 7.5 > \"$2\"; echo recording\n"
                       + QByteArray(early ? "" : "while read -r line; do echo \"$line\" >> \"${0%/*}/told\"; done\n")
                       + "echo '" + last + "'\n");
        file.close();
        file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        r->recorder = std::make_unique<CallRecorder>(r->store.get(), r->recordings(), program);
        r->recorder->setKeepAwake([awake = r->awake] { return awake; });
        r->agent->setRecorder(r->recorder.get(), [rig = r.get()](const QString &) { return rig->covered; });
        return r;
    }
    static QString recordingState(const Rig &r) {
        const auto state = QJsonDocument::fromJson(r.agent->RecordingState().toUtf8()).object();
        return state["calls"].toArray().at(0).toObject()["state"].toString();
    }
    static void started(Rig &r) {
        r.agent->start();
        QTRY_VERIFY(r.link->connected());
        QTRY_VERIFY(r.service->events);
    }
};

void AgentTests::separateModemEndpoints() {
    QTemporaryDir dir;
    const QString command = dir.filePath("commands.sock");
    const QString events = dir.filePath("events.sock");
    FakeService control(command), subscription(events);
    const auto json = QJsonDocument(QJsonObject{{"control", command}, {"events", events}}).toJson();
    QString why;
    auto profile = ModemEndpoints::parse(json, &why);
    QVERIFY2(profile.has_value(), qPrintable(why));
    QVERIFY(!profile->basebandAudio);
    QVERIFY(profile->spool.isEmpty());
    CellularLink link(profile->control, profile->events);
    Store store(dir.filePath("calls.sqlite"));
    QVERIFY(store.open());
    FakeRinger ringer;
    FakeNotifier notifier;
    Agent agent(&store, &link, &notifier, &ringer, profile->spool);
    agent.start();
    QTRY_VERIFY(link.connected());
    QVERIFY(subscription.events);
    QVERIFY(!control.events);
    QSignalSpy states(&agent, &Agent::CallStateChanged);
    agent.Dial(Number);
    QTRY_COMPARE(control.commands, QStringList{"dial " + Number});
    subscription.emitEvent(call(8, "outgoing", "active"));
    QTRY_COMPARE(states.size(), 1);
    agent.SendDtmf("1#");
    QTRY_COMPARE(control.commands.size(), 2);
    QCOMPARE(control.commands.last(), "dtmf 1#");
    agent.HangUp();
    QTRY_COMPARE(control.commands.size(), 3);
    QCOMPARE(control.commands.last(), "hang-up");
    subscription.emitEvent(call(8, "outgoing", "ended"));
    QTRY_COMPARE(states.size(), 2);
    QVERIFY(agent.SendSms(Number, "hello") > 0);
    QTRY_COMPARE(control.commands.size(), 4);
    QCOMPARE(control.commands.last(), "sms-send " + Number + " aGVsbG8=");
    QVERIFY(subscription.commands.isEmpty());
    bool refused = false;
    link.send({ModemRequest::Dtmf, "1\ninvalid"}, [&](const ModemReply &reply) { refused = !reply.ok; });
    QVERIFY(refused);
    QCOMPARE(control.commands.size(), 4);
}

void AgentTests::rejectsIncompleteProfiles() {
    QString why;
    for (auto input : {R"({})", R"({"control":"relative.sock"})", R"({"control":"/ok","events":""})",
                       R"({"control":"/ok","spool":"../old"})", R"({"control":"/ok","audio":"other"})",
                       R"({"control":"/ok","audio":"d211-pcm"})", R"({"control":"/ok","spool":1})",
                       R"({"control":"/ok","unknown":"typo"})", "invalid"}) {
        QVERIFY(!ModemEndpoints::parse(input, &why));
        QVERIFY(!why.isEmpty());
    }
    auto single = ModemEndpoints::parse(R"({"control":"/run/example/socket"})", &why);
    QVERIFY(single);
    QCOMPARE(single->control, single->events);
}

void AgentTests::profileSelection() {
    QString why;
    QTemporaryDir dir;
    const auto file = dir.filePath("modem.json");
    qputenv("PHONE_MODEM_CONFIG", QFile::encodeName(file));
    auto cleanup = qScopeGuard([] { qunsetenv("PHONE_MODEM_CONFIG"); });
    QVERIFY(!ModemEndpoints::load(&why));
    QFile config(file);
    QVERIFY(config.open(QIODevice::WriteOnly));
    config.write(R"({"control":"/run/test.sock","spool":"/var/lib/service/inbox"})");
    config.close();
    const auto alternate = ModemEndpoints::load(&why);
    QVERIFY(alternate);
    QCOMPARE(alternate->control, "/run/test.sock");
    QCOMPARE(alternate->spool, "/var/lib/service/inbox");
    QVERIFY(!alternate->basebandAudio);
    QVERIFY(alternate->status.isEmpty());
}

void AgentTests::bundledProfileUpgrade() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QDir root(dir.path());
    QString why;
    const auto defaults = ModemEndpoints::load(&why, root);
    QVERIFY(defaults);
    QCOMPARE(defaults->control, "/run/cellular/control.sock");
    QCOMPARE(defaults->events, defaults->control);
    QCOMPARE(defaults->spool, "/var/lib/cellular/incoming-sms");
    QCOMPARE(defaults->status, "/run/cellular/status.json");
    QVERIFY(!defaults->basebandAudio);

    QVERIFY(root.mkpath("proc/device-tree/sound/baseband"));
    QFile board(root.filePath("proc/device-tree/compatible"));
    QVERIFY(board.open(QIODevice::WriteOnly));
    board.write(QByteArrayLiteral("apple,d211\0apple,t8015"));
    board.close();
    QVERIFY(root.mkpath("run/d211-cellular"));
    const auto legacy = ModemEndpoints::load(&why, root);
    QVERIFY(legacy);
    QCOMPARE(legacy->control, "/run/d211-cellular/control.sock");
    QCOMPARE(legacy->events, legacy->control);
    QCOMPARE(legacy->spool, "/var/lib/d211-cellular/incoming-sms");
    QCOMPARE(legacy->status, "/run/d211-cellular/status.json");
    QVERIFY(legacy->basebandAudio);

    // A new package always wins over a stale old runtime, even before startup.
    QVERIFY(root.mkpath("usr/lib/systemd/system"));
    QFile unit(root.filePath("usr/lib/systemd/system/cellular.service"));
    QVERIFY(unit.open(QIODevice::WriteOnly));
    unit.close();
    const auto current = ModemEndpoints::load(&why, root);
    QVERIFY(current && current->basebandAudio);
    QCOMPARE(current->control, defaults->control);

    QVERIFY(QDir(configHome.path()).mkpath("phone"));
    QFile config(configHome.filePath("phone/modem.json"));
    auto clear = qScopeGuard([&] { qunsetenv("PHONE_MODEM_CONFIG"); config.remove(); });
    QByteArray old = R"({"control":"/run/d211-cellular/control.sock","audio":"d211-pcm",)"
                     R"("spool":"/var/lib/d211-cellular/incoming-sms","status":"/run/d211-cellular/status.json"})";
    QVERIFY(config.open(QIODevice::WriteOnly));
    config.write(old);
    config.close();
    const auto upgraded = ModemEndpoints::load(&why, root);
    QVERIFY(upgraded && upgraded->basebandAudio);
    QCOMPARE(upgraded->control, current->control);
    QCOMPARE(upgraded->events, current->events);
    QCOMPARE(upgraded->spool, current->spool);
    QCOMPARE(upgraded->status, current->status);

    qputenv("PHONE_MODEM_CONFIG", QFile::encodeName(config.fileName()));
    const auto pinned = ModemEndpoints::load(&why, root);
    QVERIFY(pinned);
    QCOMPARE(pinned->control, legacy->control);
    qunsetenv("PHONE_MODEM_CONFIG");
    QVERIFY(config.open(QIODevice::WriteOnly | QIODevice::Truncate));
    config.write(old.replace("/var/lib/d211-cellular/incoming-sms", "/custom/inbox"));
    config.close();
    const auto edited = ModemEndpoints::load(&why, root);
    QVERIFY(edited);
    QCOMPARE(edited->control, legacy->control);
    QCOMPARE(edited->spool, "/custom/inbox");
    QVERIFY(config.remove());

    QVERIFY(board.open(QIODevice::WriteOnly | QIODevice::Truncate));
    board.write("apple,n841");
    board.close();
    const auto xr = ModemEndpoints::load(&why, root);
    QVERIFY(xr && !xr->basebandAudio);
    QCOMPARE(xr->control, current->control);
}

void AgentTests::modemSwapDoesNotReuseSpool() {
    QString why;
    qputenv("PHONE_CELLULAR_SOCKET", "/tmp/other.sock");
    auto cleanup = qScopeGuard([] { qunsetenv("PHONE_CELLULAR_SOCKET"); });
    const auto alternate = ModemEndpoints::load(&why);
    QVERIFY(alternate);
    QVERIFY(alternate->spool.isEmpty());
    QVERIFY(!alternate->basebandAudio);
    QCOMPARE(alternate->events, alternate->control);
}

void AgentTests::numbersAreNormalized() {
    QCOMPARE(PhoneNumber::normalize("202 555 0100", ""), "2025550100");
    QCOMPARE(PhoneNumber::normalize("+1 202 555 0100", "90"), "+12025550100");
    qputenv("PHONE_COUNTRY_CODE", "1");
    const auto reset = qScopeGuard([] { qputenv("PHONE_COUNTRY_CODE", "90"); });
    QCOMPARE(PhoneNumber::normalize("202 555 0100"), "2025550100");
    qputenv("PHONE_COUNTRY_CODE", "90");
    QCOMPARE(PhoneNumber::normalize("0532 123 45 67"), QStringLiteral("+905321234567"));
    QCOMPARE(PhoneNumber::normalize("(532) 123-45-67"), QStringLiteral("+905321234567"));
    QCOMPARE(PhoneNumber::normalize("90 532 123 45 67"), QStringLiteral("+905321234567"));
    QCOMPARE(PhoneNumber::normalize("0049 30 1234567"), QStringLiteral("+49301234567"));
    QCOMPARE(PhoneNumber::normalize("+1 555 0100"), QStringLiteral("+15550100"));
    QCOMPARE(PhoneNumber::normalize("*100#"), QStringLiteral("*100#"));
    QCOMPARE(PhoneNumber::normalize("4440000"), QStringLiteral("4440000"));
    QCOMPARE(PhoneNumber::normalize("abc"), QString());
    QVERIFY(PhoneNumber::same("05321234567", "+90 532 123 45 67"));
    QCOMPARE(PhoneNumber::key("0532 123 45 67"), QStringLiteral("+905321234567"));
    QCOMPARE(PhoneNumber::key("Bank-2FA"), QStringLiteral("Bank-2FA"));
    QCOMPARE(PhoneNumber::key("TURKCELL"), QStringLiteral("TURKCELL"));
    QCOMPARE(PhoneNumber::display("+905321234567"), QStringLiteral("+90 532 123 45 67"));
    QCOMPARE(PhoneNumber::display("+15550100"), QStringLiteral("+15550100"));
    QCOMPARE(PhoneNumber::display("Bank-2FA"), QStringLiteral("Bank-2FA"));
    QVERIFY(!PhoneNumber::same("", ""));
}

void AgentTests::storeImportsOnceAndAssemblesParts() {
    QTemporaryDir dir;
    Store store(dir.filePath("phone.sqlite"));
    QVERIFY(store.open());
    Imported imported;
    QVERIFY(store.importRecord("1.json", smsRecord("Hello"), &imported));
    QCOMPARE(imported.kind, Imported::Message);
    QCOMPARE(imported.body, QStringLiteral("Hello"));
    // The same record again (the agent crashed before the ack) adds nothing.
    QVERIFY(store.importRecord("1.json", smsRecord("Hello"), &imported));
    QCOMPARE(imported.kind, Imported::Nothing);
    QCOMPARE(store.count("messages"), 1);

    // A long message, its parts out of order and one part repeated.
    QVERIFY(store.importRecord("2.json", smsRecord("world", {7, 3, 2}), &imported));
    QCOMPARE(imported.kind, Imported::Nothing);
    QVERIFY(store.importRecord("3.json", smsRecord("Hello ", {7, 3, 1}), &imported));
    QVERIFY(store.importRecord("4.json", smsRecord("Hello ", {7, 3, 1}), &imported));
    QCOMPARE(imported.kind, Imported::Nothing);
    QVERIFY(store.importRecord("5.json", smsRecord("!", {7, 3, 3}), &imported));
    QCOMPARE(imported.kind, Imported::Message);
    QCOMPARE(imported.body, QStringLiteral("Hello world!"));
    QCOMPARE(store.count("messages"), 2);
    QCOMPARE(store.count("parts"), 0);
    // The file and SQLite's files beside it are the user's alone.
    for (const QString &suffix : {QString(), QStringLiteral("-wal"), QStringLiteral("-shm")}) {
        QVERIFY(QFile::exists(store.path() + suffix));
        QCOMPARE(QFile::permissions(store.path() + suffix) & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
    }
}

void AgentTests::deliveryReportsUpdateTheSentMessage() {
    QTemporaryDir dir;
    Store store(dir.filePath("phone.sqlite"));
    QVERIFY(store.open());
    const qint64 id = store.addOutgoing(Number, "Two parts", QDateTime::currentDateTimeUtc());
    QCOMPARE(store.messageStatus(id), QStringLiteral("sending"));
    QVERIFY(store.setOutgoingResult(id, "sent", {41, 42}));
    auto report = [](int reference, bool delivered) {
        return QJsonObject{{"kind", "sms"}, {"time", 1796979546.0},
                           {"report", QJsonObject{{"reference", reference}, {"status", delivered ? 0 : 70},
                                                  {"delivered", delivered}, {"final", true},
                                                  {"time", "2026-12-11T10:00:05+03:00"}}}};
    };
    Imported imported;
    QVERIFY(store.importRecord("10.json", report(41, true), &imported));
    QCOMPARE(imported.kind, Imported::Report);
    QCOMPARE(imported.messageId, id);
    QCOMPARE(store.messageStatus(id), QStringLiteral("sent"));
    QVERIFY(store.importRecord("11.json", report(42, true), &imported));
    QCOMPARE(store.messageStatus(id), QStringLiteral("delivered"));

    const qint64 other = store.addOutgoing(Number, "Lost", QDateTime::currentDateTimeUtc());
    QVERIFY(store.setOutgoingResult(other, "sent", {43}));
    QVERIFY(store.importRecord("12.json", report(43, false), &imported));
    QCOMPARE(store.messageStatus(other), QStringLiteral("failed"));
    // A report for a message this store never sent is kept, and changes nothing.
    QVERIFY(store.importRecord("13.json", report(99, true), &imported));
    QCOMPARE(imported.messageId, 0);
}

void AgentTests::unreadableRecordsAreKept() {
    QTemporaryDir dir;
    Store store(dir.filePath("phone.sqlite"));
    QVERIFY(store.open());
    Imported imported;
    QVERIFY(store.importRecord("20.json", QJsonObject{{"kind", "sms"}, {"time", 1.0}, {"fields", QJsonObject{}}}, &imported));
    QCOMPARE(imported.kind, Imported::Raw);
    QCOMPARE(store.count("raw_records"), 1);
}

void AgentTests::spoolIsImportedThenAcknowledged() {
    auto r = rig();
    QVERIFY(writeRecord(r->spool, "100.json", smsRecord("Before the agent started")));
    QVERIFY(writeRecord(r->spool, ".101.json.tmp", smsRecord("Still being written")));
    QSignalSpy changed(r->agent.get(), &Agent::MessagesChanged);
    started(*r);
    QTRY_COMPARE(r->service->commands, QStringList({"sms-ack 100.json"}));
    QCOMPARE(changed.size(), 1);
    QCOMPARE(r->notifier.shown.size(), 1);
    QCOMPARE(r->notifier.shown[0].body, QStringLiteral("Before the agent started"));
    QCOMPARE(r->notifier.shown[0].kind, Notifier::Message);

    // A record announced on the events stream.
    QVERIFY(writeRecord(r->spool, "102.json", smsRecord("While running")));
    r->service->emitEvent({{"event", "sms"}, {"record", "102.json"}});
    QTRY_VERIFY(r->service->commands.contains("sms-ack 102.json"));
    QCOMPARE(r->store->count("messages"), 2);
    QVERIFY(QDir(r->spool).entryList({"*.json"}, QDir::Files).isEmpty());
}

void AgentTests::simTransitionsAreConfirmedOnce() {
    auto r = rig();
    started(*r);
    QSignalSpy changes(r->agent.get(), &Agent::RadioChanged);
    auto event = [&](const QString &kind, const QString &state = {}) {
        r->service->emitEvent({{"event","sim"},{"kind",kind},{"state",state},
                               {"pin_attempts",3},{"subscriber","private"}});
    };
    event("snapshot","ready");
    QTRY_VERIFY(!changes.isEmpty());
    QVERIFY(r->notifier.shown.isEmpty());
    event("edge-out");
    event("removed");
    event("state","absent");
    QTRY_COMPARE(r->notifier.shown.size(), 1);
    QCOMPARE(r->notifier.shown.first().kind, Notifier::Sim);
    QCOMPARE(r->notifier.shown.first().summary, "SIM tray removed");
    QCOMPARE(r->agent->SendSms(Number,"test"), 0);
    r->agent->Dial(Number);
    event("edge-in");
    event("debounce");
    event("inserted");
    event("state","initializing");
    event("state","absent");
    event("edge-in");
    event("state","pin");
    QTRY_VERIFY(r->agent->RadioState().contains("\"sim\":\"pin\""));
    QCOMPARE(r->notifier.shown.size(), 2);
    QCOMPARE(r->notifier.shown.last().summary, "SIM card inserted");
    QVERIFY(r->notifier.shown.last().body.contains("PIN"));
    QVERIFY(!r->agent->RadioState().contains("private"));
    QVERIFY(!r->agent->RadioState().contains("attempts"));
    QCOMPARE(r->agent->SendSms(Number,"test"), 0);
    QVERIFY(!r->agent->RetrySms(1));
    event("refresh");
    event("state","ready");
    event("state","ready");
    QTRY_VERIFY(r->agent->RadioState().contains("\"sim\":\"ready\""));
    QCOMPARE(r->notifier.shown.size(), 2);
    QVERIFY(r->service->commands.isEmpty());
    // Poll-only firmware may report confirmed changes without tray edges.
    event("state","absent");
    event("state","ready");
    QTRY_COMPARE(r->notifier.shown.size(), 4);
    QVERIFY(!r->ringer.ringing());
    QCOMPARE(r->windowAsked,0);
    r->service->events->abort();
    QTRY_VERIFY(!r->link->connected());
    QCOMPARE(r->notifier.shown.size(), 4);
}

void AgentTests::quickSwapRequiresFreshStatus() {
    auto r = rig();
    const QJsonObject ready{{"modem", true}, {"sim_lock", "ready"},
                            {"capabilities", QJsonObject{{"sim_pin", true}}}};
    r->agent->setStatusPath(r->dir.filePath("status.json"));
    r->agent->setDelays(350, 20000);
    QVERIFY(writeRecord(r->dir.path(), "status.json", ready));
    started(*r);
    auto edge = [&](const QString &kind) {
        r->service->emitEvent({{"event", "sim"}, {"kind", kind}});
    };
    edge("edge-out");
    edge("edge-in");
    QTRY_VERIFY(r->agent->RadioState().contains("initializing"));
    QTest::qWait(500);
    // A report that pre-dates the swap must not enable calls or messages.
    QVERIFY(r->agent->RadioState().contains("initializing"));
    QCOMPARE(r->notifier.shown.size(), 1);
    edge("edge-out");
    QTRY_VERIFY(r->agent->RadioState().contains("absent"));
    edge("edge-in");
    QTRY_VERIFY(r->agent->RadioState().contains("initializing"));
    QTest::qWait(15);
    QVERIFY(writeRecord(r->dir.path(), "status.json", ready));
    QTRY_VERIFY(r->agent->RadioState().contains("ready"));
    edge("inserted");
    QTest::qWait(100);
    QVERIFY(r->agent->RadioState().contains("ready"));
    QCOMPARE(r->notifier.shown.size(), 2);
    QVERIFY(r->service->commands.isEmpty());
}

void AgentTests::callHandoverUpdatesOnlyTheBearer() {
    auto r = rig();
    r->agent->setStatusPath(r->dir.filePath("status.json"));
    QVERIFY(writeRecord(r->dir.path(), "status.json", {{"modem",true},{"sim_lock","pin"},
                                                       {"capabilities", QJsonObject{{"sim_pin",true}}}}));
    started(*r);
    QVERIFY(r->agent->RadioState().contains("\"sim\":\"pin\""));
    QVERIFY(r->notifier.shown.isEmpty());
    r->service->emitEvent({{"event","sim"},{"kind","state"},{"state","ready"}});
    QSignalSpy calls(r->agent.get(), &Agent::CallStateChanged);
    auto active = call(256,"outgoing","active");
    active["bearer"] = "volte";
    r->service->emitEvent(active);
    QTRY_VERIFY(r->agent->RadioState().contains("volte"));
    // Simulate the provider's atomic status-file replacement.
    for (const auto *access : {"wificalling","volte"}) {
        QVERIFY(writeRecord(r->dir.path(),"next.json",{{"call_id",256},{"ims_call",access}}));
        QVERIFY(QFile::remove(r->dir.filePath("status.json")));
        QVERIFY(QFile::rename(r->dir.filePath("next.json"),r->dir.filePath("status.json")));
        QTRY_VERIFY(r->agent->RadioState().contains(access));
    }
    QCOMPARE(calls.size(),1);
    QCOMPARE(r->store->count("calls"),1);
    r->service->emitEvent(call(256,"outgoing","ended"));
    QTRY_COMPARE(r->agent->Calls(),QString("[]"));
    QVERIFY(!r->agent->RadioState().contains("volte"));
    QVERIFY(r->service->commands.isEmpty());
}

void AgentTests::incomingCallRingsUntilAnswered() {
    auto r = rig();
    started(*r);
    QSignalSpy states(r->agent.get(), &Agent::CallStateChanged);
    r->service->emitEvent(call(1, "incoming", "incoming"));
    QTRY_VERIFY(r->ringer.ringing());
    // The window shows the call; no notification covers it.
    QCOMPARE(r->windowAsked, 1);
    QVERIFY(r->notifier.shown.isEmpty());
    // The service repeats the indication while it rings: one ring, one log entry.
    r->service->emitEvent(call(1, "incoming", "incoming"));
    r->service->emitEvent(call(1, "incoming", "active"));
    QTRY_VERIFY(!r->ringer.ringing());
    QCOMPARE(r->ringer.starts, 1);
    r->service->emitEvent(call(1, "incoming", "ended"));
    QTRY_COMPARE(states.size(), 3);
    QCOMPARE(states.last().at(2).toString(), QStringLiteral("ended"));
    QCOMPARE(r->agent->Calls(), QStringLiteral("[]"));
    QCOMPARE(r->store->count("calls"), 1);
    QVERIFY(r->notifier.shown.isEmpty()); // answered: no missed call
    QCOMPARE(r->windowAsked, 1);
}

void AgentTests::refusesConcurrentDialRequests() {
    auto r = rig();
    started(*r);
    QSignalSpy states(r->agent.get(), &Agent::CallStateChanged);
    const QString number = QStringLiteral("+15550100");
    r->agent->Dial(number);
    r->agent->Dial(number);
    QTRY_COMPARE(r->service->commands.size(), 1);
    r->service->emitEvent(call(1, "outgoing", "active"));
    QTRY_COMPARE(states.size(), 1);
    r->agent->Dial(number);
    r->service->emitEvent(call(1, "outgoing", "ended"));
    QTRY_COMPARE(states.size(), 2);
    r->agent->Dial(number);
    QTRY_COMPARE(r->service->commands.size(), 2);
    QCOMPARE(r->service->commands, QStringList({"dial +15550100", "dial +15550100"}));
}

void AgentTests::withoutAWindowTheCallIsANotification() {
    auto r = rig();
    r->windowShows = false;
    started(*r);
    r->service->emitEvent(call(1, "incoming", "incoming"));
    QTRY_VERIFY(r->notifier.open.contains("call-1"));
    QVERIFY(r->notifier.shown.last().urgent);
    QCOMPARE(r->notifier.shown.last().kind, Notifier::Call);
    QCOMPARE(r->notifier.shown.last().body, Number);
    QVERIFY(r->ringer.ringing());
    r->service->emitEvent(call(1, "incoming", "active"));
    QTRY_VERIFY(!r->notifier.open.contains("call-1"));
}

void AgentTests::unansweredCallIsMissed() {
    auto r = rig();
    started(*r);
    r->service->emitEvent(call(2, "incoming", "incoming"));
    QTRY_VERIFY(r->ringer.ringing());
    r->service->emitEvent(call(2, "incoming", "ended"));
    QTRY_VERIFY(!r->ringer.ringing());
    QCOMPARE(r->notifier.shown.last().summary, QStringLiteral("Missed call"));
    QCOMPARE(r->notifier.shown.last().kind, Notifier::MissedCall);
    QCOMPARE(r->notifier.shown.last().body, Number);
    // Named, once the contacts app knows the number.
    r->agent->setNamer([](const QString &number) { return number == Number ? QStringLiteral("Ada Lovelace") : QString(); });
    r->service->emitEvent(call(4, "incoming", "incoming"));
    QTRY_VERIFY(r->ringer.ringing());
    r->service->emitEvent(call(4, "incoming", "ended"));
    QTRY_VERIFY(!r->ringer.ringing());
    QCOMPARE(r->notifier.shown.last().body, QStringLiteral("Ada Lovelace"));
    r->agent->setNamer({});

    // The service going away ends what it had reported.
    r->service->emitEvent(call(3, "incoming", "incoming"));
    QTRY_VERIFY(r->ringer.ringing());
    r->service->events->abort();
    QTRY_VERIFY(!r->link->connected());
    QVERIFY(!r->ringer.ringing());
    QCOMPARE(r->agent->Calls(), QStringLiteral("[]"));
}

void AgentTests::sendSmsRecordsTheResult() {
    auto r = rig();
    started(*r);
    r->service->replies.insert("sms-send", "ok reference=41,42");
    QSignalSpy changed(r->agent.get(), &Agent::MessagesChanged);
    const qint64 id = r->agent->SendSms("0532 123 45 67", QStringLiteral("Günaydın"));
    QVERIFY(id > 0);
    QTRY_COMPARE(r->store->messageStatus(id), QStringLiteral("sent"));
    QCOMPARE(r->service->commands.last(),
             "sms-send +905321234567 " + QString::fromLatin1(QStringLiteral("Günaydın").toUtf8().toBase64()));

    r->service->replies.insert("sms-send", "error: SMS part 1/1 was not sent (result 3)");
    const qint64 failed = r->agent->SendSms(Number, "No network");
    QTRY_COMPARE(r->store->messageStatus(failed), QStringLiteral("failed"));
    QCOMPARE(r->notifier.shown.last().summary, QStringLiteral("Message not sent"));
    QVERIFY(changed.size() >= 4);
    QCOMPARE(r->agent->SendSms("", "text"), 0);

    // Sent again, the same message goes out and is marked sent.
    r->service->replies.insert("sms-send", "ok reference=50");
    QVERIFY(r->agent->RetrySms(failed));
    QTRY_COMPARE(r->store->messageStatus(failed), QStringLiteral("sent"));
    QCOMPARE(r->service->commands.last(), "sms-send " + Number + ' ' + QString::fromLatin1(QByteArray("No network").toBase64()));
    QVERIFY(!r->agent->RetrySms(failed)); // only a failed message
    QVERIFY(!r->agent->RetrySms(id));
}

void AgentTests::markReadClearsAConversation() {
    auto r = rig();
    QVERIFY(writeRecord(r->spool, "200.json", smsRecord("One")));
    QVERIFY(writeRecord(r->spool, "201.json", smsRecord("Two")));
    started(*r);
    QTRY_COMPARE(r->store->count("messages"), 2);
    QSignalSpy changed(r->agent.get(), &Agent::MessagesChanged);
    r->agent->MarkRead("+1 555 0100");
    QCOMPARE(changed.size(), 1);
    r->agent->MarkRead(Number); // nothing left unread: no signal
    QCOMPARE(changed.size(), 1);
}

void AgentTests::callSurvivesAServiceCrash() {
    auto r = currentRig();
    started(*r);
    QSignalSpy states(r->agent.get(), &Agent::CallStateChanged);
    r->service->emitEvent(call(1, "incoming", "incoming"));
    r->service->emitEvent(call(1, "incoming", "active"));
    r->service->emitEvent(call(2, "incoming", "incoming"));
    QTRY_COMPARE(states.size(), 3);
    present(*r, {call(1, "incoming", "active"), call(2, "incoming", "incoming")});
    dropped(*r);
    QVERIFY(r->ringer.ringing());
    QTRY_VERIFY_WITH_TIMEOUT(r->link->connected(), 8000);
    QTest::qWait(50);
    QCOMPARE(states.size(), 3);
    QCOMPARE(r->ringer.starts, 2);
    QCOMPARE(r->store->count("calls"), 2);
    QVERIFY(r->notifier.shown.isEmpty()); // nothing was missed
    r->service->emitEvent(call(2, "incoming", "ended"));
    r->service->emitEvent(call(1, "incoming", "ended"));
    QTRY_COMPARE(r->agent->Calls(), QString("[]"));
}

void AgentTests::callThatDidNotComeBackIsOver() {
    auto r = currentRig();
    started(*r);
    r->service->emitEvent(call(1, "outgoing", "active"));
    r->service->emitEvent(call(2, "incoming", "incoming"));
    QTRY_VERIFY(r->ringer.ringing());
    present(*r, {call(1, "outgoing", "active")});
    dropped(*r);
    QTRY_VERIFY_WITH_TIMEOUT(!r->ringer.ringing(), 8000);
    QVERIFY(r->link->connected());
    QCOMPARE(r->notifier.shown.last().kind, Notifier::MissedCall);
    const QString calls = r->agent->Calls();
    QVERIFY(calls.contains("\"id\":1") && !calls.contains("\"id\":2"));
}

void AgentTests::reusedCallIdIsANewCall() {
    auto r = currentRig();
    started(*r);
    r->service->emitEvent(call(1, "incoming", "active"));
    QTRY_COMPARE(r->store->count("calls"), 1);
    present(*r, {call(1, "incoming", "incoming")});
    dropped(*r);
    QTRY_COMPARE_WITH_TIMEOUT(r->store->count("calls"), 2, 8000);
    QVERIFY(r->ringer.ringing());
}

void AgentTests::serviceThatStaysAwayEndsItsCalls() {
    auto r = currentRig();
    r->agent->setDelays(16000, 200);
    started(*r);
    r->service->emitEvent(call(1, "outgoing", "active"));
    QTRY_VERIFY(r->agent->Calls() != "[]");
    r->service->server.close();
    dropped(*r);
    QTRY_COMPARE(r->agent->Calls(), QString("[]"));
    QVERIFY(r->agent->RadioState().contains("\"modem\":\"offline\""));
}

void AgentTests::recordsAreReadOverTheSocket() {
    auto r = currentRig();
    // The agent cannot read the service's directory.
    r->service->spool = r->dir.filePath("private");
    QVERIFY(QDir().mkpath(r->service->spool));
    QVERIFY(writeRecord(r->service->spool, "100.json", smsRecord("Before the agent started")));
    r->service->present.insert(2, {{"event", "sms"}, {"record", "99.json"}}); // deleted meanwhile
    r->service->present.insert(3, {{"event", "sms"}, {"record", "100.json"}});
    started(*r);
    QTRY_COMPARE(r->service->commands, QStringList({"sms-read 99.json", "sms-read 100.json", "sms-ack 100.json"}));
    QCOMPARE(r->notifier.shown.size(), 1);
    QVERIFY(writeRecord(r->service->spool, "102.json", smsRecord("While running")));
    r->service->emitEvent({{"event", "sms"}, {"record", "102.json"}});
    QTRY_VERIFY(r->service->commands.contains("sms-ack 102.json"));
    r->service->emitEvent({{"event", "sms"}, {"record", "../102.json"}});
    QTest::qWait(50);
    QCOMPARE(r->service->commands.size(), 5);
    QCOMPARE(r->store->count("messages"), 2);
}

void AgentTests::quickSwapAsksForTheCard() {
    auto r = currentRig();
    r->agent->setDelays(150, 20000);
    r->service->results["sim"] = QJsonObject{{"state", "initializing"}};
    started(*r);
    QTRY_VERIFY(r->agent->RadioState().contains("\"sim\":\"ready\""));
    r->service->emitEvent({{"event", "sim"}, {"kind", "edge-out"}});
    r->service->emitEvent({{"event", "sim"}, {"kind", "edge-in"}});
    QTRY_VERIFY(!r->service->commands.isEmpty());
    QCOMPARE(r->service->commands.first(), "sim pin status");
    QVERIFY(r->agent->RadioState().contains("initializing"));
    r->service->results["sim"] = QJsonObject{{"state", "ready"}};
    QTRY_VERIFY(r->agent->RadioState().contains("\"sim\":\"ready\""));
    QCOMPARE(r->notifier.shown.last().summary, "SIM card inserted");
}

void AgentTests::tabletAllowsSmsButNeverHandlesCalls() {
    auto r = rig(false);
    r->service->current = true;
    present(*r, {call(4, "incoming", "incoming")});
    started(*r);
    QTRY_VERIFY(r->agent->RadioState().contains("\"sim\":\"ready\""));
    const QJsonObject features{{"calls", true}, {"sms", true}};
    const QJsonObject status{{"modem_state", "ready"}, {"capabilities", features}};
    r->service->emitEvent({{"event","status"}, {"status",status}});
    r->service->emitEvent(call(4, "incoming", "ended"));
    emit r->link->statusEvent(status);
    QVERIFY(r->agent->RadioState().contains("\"calls\":false"));
    r->agent->Dial(Number);
    r->agent->Answer();
    r->agent->HangUp();
    r->agent->HangUp(4);
    r->agent->SendDtmf("1");
    QVERIFY(r->agent->SendSms(Number, "hello") > 0);
    QTRY_COMPARE(r->service->commands, QStringList{"sms-send " + Number + " aGVsbG8="});
    QCOMPARE(r->windowAsked, 0);
    QCOMPARE(r->ringer.starts, 0);
    QCOMPARE(r->store->count("calls"), 0);
    QCOMPARE(r->store->count("messages"), 1);
    QVERIFY(r->notifier.shown.isEmpty());
}

void AgentTests::providerCanLimitCallsAndMessagesSeparately() {
    auto r = currentRig();
    started(*r);
    QTRY_VERIFY(r->agent->RadioState().contains("\"sim\":\"ready\""));
    auto announce = [&](const QJsonObject &features) {
        const QJsonObject status{{"modem_state", "ready"}, {"capabilities", features}};
        r->service->emitEvent({{"event","status"},{"status",status}});
    };
    auto supports = [&](const char *name) {
        const auto radio = QJsonDocument::fromJson(r->agent->RadioState().toUtf8()).object();
        return radio["capabilities"].toObject()[name].toBool();
    };
    QVERIFY(supports("calls") && supports("sms")); // old service
    announce({{"calls", false}, {"sms", false}, {"private", "not for D-Bus"}});
    QTRY_VERIFY(!supports("calls") && !supports("sms"));
    QVERIFY(!r->agent->RadioState().contains("private"));
    r->agent->Dial(Number);
    QCOMPARE(r->agent->SendSms(Number, "Do not send"), 0);
    QVERIFY(!r->agent->RetrySms(123));
    QCOMPARE(r->store->count("messages"), 0);
    announce({{"calls", "true"}, {"sms", true}});
    QTRY_VERIFY(!supports("calls") && supports("sms"));
    r->agent->Dial(Number);
    QVERIFY(r->agent->SendSms(Number, "hello") > 0);
    QTRY_COMPARE(r->service->commands, QStringList{"sms-send " + Number + " aGVsbG8="});
    announce({{"calls", true}, {"sms", false}});
    QTRY_VERIFY(supports("calls") && !supports("sms"));
    QCOMPARE(r->agent->SendSms(Number, "Do not send"), 0);
    r->agent->Dial(Number);
    QTRY_COMPARE(r->service->commands.size(), 2);
    QCOMPARE(r->service->commands.last(), "dial " + Number);
}

void AgentTests::disabledSmsStopsQueuedMessages() {
    auto r = currentRig();
    started(*r);
    const auto sent = r->agent->SendSms(Number, "first");
    const auto queued = r->agent->SendSms(Number, "second");
    QVERIFY(sent > 0 && queued > sent);
    // The first command has already left. Remove SMS before it can reply.
    emit r->link->statusEvent({{"modem_state", "ready"}, {"capabilities", QJsonObject{{"sms", false}}}});
    QCOMPARE(r->store->messageStatus(queued), QString("failed"));
    QTRY_COMPARE(r->store->messageStatus(sent), QString("sent"));
    emit r->link->statusEvent({{"modem_state", "ready"}, {"capabilities", QJsonObject{{"sms", true}}}});
    const auto next = r->agent->SendSms(Number, "third");
    QTRY_COMPARE(r->store->messageStatus(next), QString("sent"));
    QCOMPARE(r->store->messageStatus(queued), QString("failed"));
    QCOMPARE(r->service->commands.size(), 2);
}

void AgentTests::statusEventsCarryModemAndBearer() {
    auto r = currentRig();
    present(*r, {}, "starting");
    started(*r);
    QTRY_VERIFY(r->agent->RadioState().contains("starting"));
    auto active = call(256, "outgoing", "active");
    active["bearer"] = "wificalling";
    r->service->emitEvent(active);
    QTRY_VERIFY(r->agent->RadioState().contains("wificalling"));
    r->service->emitEvent({{"event", "status"},
                           {"status", QJsonObject{{"modem_state", "ready"}, {"call_id", 256}, {"ims_call", "volte"}}}});
    QTRY_VERIFY(r->agent->RadioState().contains("volte"));
    QVERIFY(r->agent->RadioState().contains("\"modem\":\"ready\""));
}

void AgentTests::bearerOutlastsASecondCall() {
    auto r = currentRig();
    auto active = call(256, "outgoing", "active");
    active["bearer"] = "wificalling";
    // The agent starts during a call over Wi-Fi while a second one rings.
    present(*r, {call(3, "incoming", "incoming"), active});
    started(*r);
    const auto bearer = [&] {
        const auto radio = QJsonDocument::fromJson(r->agent->RadioState().toUtf8()).object();
        return QString("%1 %2").arg(radio["call"].toInt()).arg(radio["bearer"].toString());
    };
    const auto status = [&](int id, const QString &access, const QString &modem) {
        r->service->emitEvent({{"event", "status"},
                               {"status", QJsonObject{{"modem_state", modem}, {"call_id", id}, {"ims_call", access}}}});
        QTRY_VERIFY(r->agent->RadioState().contains('"' + modem + '"'));
    };
    QTRY_COMPARE(bearer(), "256 wificalling");
    status(3, "", "silent");
    QCOMPARE(bearer(), "256 wificalling");
    status(3, "wificalling", "ready");
    QCOMPARE(bearer(), "256 wificalling");
    r->service->emitEvent(call(3, "incoming", "ended"));
    QTRY_VERIFY(!r->agent->Calls().contains("\"id\":3"));
    status(256, "volte", "silent");
    QCOMPARE(bearer(), "256 volte");
}

void AgentTests::errorsAreExplained() {
    auto r = currentRig();
    started(*r);
    const auto sent = [&](const QString &code) {
        r->service->errors["sms-send"] = code;
        const qint64 id = r->agent->SendSms(Number, "Hello");
        QTRY_COMPARE(r->store->messageStatus(id), QString("failed"));
        QCOMPARE(r->notifier.shown.last().summary, "Message not sent");
    };
    sent("modem_dead");
    QCOMPARE(r->notifier.shown.last().body, "The modem does not respond. Restart the phone.\nHello");
    sent("sms_failed");
    QCOMPARE(r->notifier.shown.last().body, "The network did not accept the message\nHello");
    // One that is newer than this app.
    sent("something_new");
    QCOMPARE(r->notifier.shown.last().body, "In the service's words\nHello");
}

void AgentTests::messageWithoutAnAnswerIsNotRepeated() {
    auto r = currentRig();
    started(*r);
    r->service->mute << "sms-send";
    const qint64 id = r->agent->SendSms(Number, "Hello");
    QTRY_COMPARE(r->store->messageStatus(id), QString("failed"));
    QCOMPARE(r->notifier.shown.last().summary, "Message may not have been sent");
    QTest::qWait(100);
    QCOMPARE(r->service->commands.size(), 1);
}

void AgentTests::hangUpNamesTheCall() {
    auto r = currentRig();
    started(*r);
    r->service->emitEvent(call(1, "outgoing", "active"));
    r->service->emitEvent(call(2, "incoming", "incoming"));
    QTRY_VERIFY(r->ringer.ringing());
    r->agent->HangUp(1);
    QTRY_COMPARE(r->service->commands, QStringList{"hang-up 1"});
    r->service->emitEvent(call(1, "outgoing", "ended"));
    QTRY_VERIFY(!r->agent->Calls().contains("\"id\":1"));
    r->agent->HangUp(1); // too late: the other call must go on
    QTest::qWait(50);
    QCOMPARE(r->service->commands.size(), 1);
}

void AgentTests::incomingCallLightsTheScreen() {
    auto r = currentRig();
    int lit = 0;
    r->agent->setScreenLight([&lit] { ++lit; });
    started(*r);
    r->service->emitEvent(call(1, "outgoing", "dialing"));
    r->service->emitEvent(call(2, "incoming", "incoming"));
    r->service->emitEvent(call(2, "incoming", "incoming"));
    QTRY_VERIFY(r->ringer.ringing());
    QTest::qWait(50);
    QCOMPARE(lit, 1);
}

void AgentTests::glyphsAreTheShellFontsEnvelopeAndHandsets() {
    // One code point each, in the Nerd Font's Material Design range, which the
    // shell's safeGlyph() accepts (up to 16 UTF-16 units, no control characters).
    QCOMPARE(Notifier::glyph(Notifier::Message).toUcs4(), QList<uint>({0xF01EE}));
    QCOMPARE(Notifier::glyph(Notifier::Call).toUcs4(), QList<uint>({0xF03F2}));
    QCOMPARE(Notifier::glyph(Notifier::MissedCall).toUcs4(), QList<uint>({0xF03FA}));
}

void AgentTests::ringtonesAreLoudAndEndQuietly() {
    QSet<QByteArray> seen;
    const auto tones = Ringtones::builtIn();
    QCOMPARE(tones.size(), 11);
    QCOMPARE(tones.constFirst().id, Ringtones::standard());
    for (const auto &tone : tones) {
        const QByteArray wave = Ringtones::wave(tone.id);
        const char *id = qPrintable(tone.id);
        QVERIFY2(wave.startsWith("RIFF") && wave.mid(8, 8) == "WAVEfmt ", id);
        QVERIFY2(!seen.contains(wave), id);
        seen.insert(wave);
        const int rate = qFromLittleEndian<qint32>(wave.constData() + 24);
        const auto *samples = reinterpret_cast<const qint16 *>(wave.constData() + 44);
        const int n = int((wave.size() - 44) / 2);
        const double seconds = double(n) / rate;
        QVERIFY2(seconds >= 2.5 && seconds <= 6, id);
        // The loudest third of a second, against the full scale.
        double sum = 0, loudest = 0;
        for (int i = 0; i < n; ++i) {
            QVERIFY2(qAbs(int(samples[i])) < 31000, id);
            sum += double(samples[i]) * samples[i];
            if (i >= rate / 3)
                sum -= double(samples[i - rate / 3]) * samples[i - rate / 3];
            loudest = qMax(loudest, sum);
        }
        QVERIFY2(std::sqrt(loudest / (rate / 3)) / 32767 > 0.35, id);
        // The next round starts after a silence, with no click.
        for (int i = n - rate / 100; i < n; ++i)
            QVERIFY2(qAbs(int(samples[i])) < 400, id);
    }
    QVERIFY(Ringtones::wave("nothing").isEmpty());
}

void AgentTests::ringerPlaysTheChosenTone() {
    QTemporaryDir dir;
    const Ringtones tones(dir.filePath("config/settings.json"), dir.filePath("own"), dir.path());
    // Writes down what it plays. It refuses a file named "broken" and is
    // done at once with one named "empty".
    const QString program = dir.filePath("player");
    QFile script(program);
    QVERIFY(script.open(QIODevice::WriteOnly));
    script.write("#!/bin/sh\necho \"$1\" >> '" + QFile::encodeName(dir.filePath("played")) + "'\n"
                 "case $1 in *broken*) exit 1 ;; *empty*) exit 0 ;; esac\nexec sleep 0.2\n");
    script.close();
    script.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    const auto played = [&] {
        QFile file(dir.filePath("played"));
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts) : QStringList();
    };
    const QString standard = tones.file(Ringtones::standard());
    QVERIFY(QFileInfo(standard).size() > 1000);

    // Round after round, until it is stopped.
    Ringer ringer(tones);
    ringer.setProgram(program);
    ringer.start();
    QTRY_VERIFY(played().size() >= 2);
    ringer.stop();
    QCOMPARE(played().constFirst(), standard);
    // A choice counts from the next call on, without a restart.
    QVERIFY(tones.setCurrent("neon"));
    QFile::remove(dir.filePath("played"));
    ringer.start();
    QTRY_COMPARE(played().value(0), tones.file("neon"));
    ringer.stop();

    // A file that cannot be played, or has no sound, must not cost the call.
    for (const char *name : {"broken.mp3", "empty.mp3"}) {
        QFile own(dir.filePath(name));
        QVERIFY(own.open(QIODevice::WriteOnly) && own.write("x") == 1);
        own.close();
        QString error;
        const QString id = tones.add(own.fileName(), &error);
        QCOMPARE(id, "own:" + QString::fromLatin1(name));
        QVERIFY(tones.setCurrent(id));
        QFile::remove(dir.filePath("played"));
        ringer.start();
        QTRY_VERIFY(played().size() >= 3);
        QVERIFY(ringer.ringing());
        ringer.stop();
        QCOMPARE(played().mid(0, 3), QStringList({tones.file(id), standard, standard}));
    }
    // Nor one that is gone.
    QVERIFY(tones.remove("own:empty.mp3"));
    QCOMPARE(tones.current(), Ringtones::standard());
}

void AgentTests::recordingRulesChooseCalls() {
    QTemporaryDir dir;
    ContactBook book(dir.filePath("contacts"));
    Contact ada, grace;
    ada.name = "Ada";
    ada.phones = {{"cell", "+1 202 555 0101"}, {"work", "+1 202 555 0102"}};
    grace.name = "Grace";
    grace.phones = {{"cell", "+12025550103"}};
    QVERIFY(book.save("local", ada) && book.save("local", grace));
    book.reload();
    const QString settings = dir.filePath("phone/settings.json");
    const auto covered = [&] {
        const auto rules = RecordingRules::load(settings);
        QString who;
        for (const char *number : {"+12025550101", "+12025550102", "+12025550103", "+12025550109", ""})
            who += rules.covers(number, book) ? 'y' : 'n';
        return who;
    };
    QCOMPARE(covered(), QString("nnnnn")); // off without a file
    QVERIFY(SettingsFile::write(settings, "ringtone", "marimba"));
    RecordingRules rules;
    rules.mode = RecordingRules::All;
    QVERIFY(rules.save(settings));
    QCOMPARE(covered(), QString("yyyyy"));
    // Every number of a chosen person. The two lists are separate.
    rules.mode = RecordingRules::Only;
    rules.only.keys = QStringList{"local/" + ada.uid};
    rules.except.keys = QStringList{"local/" + grace.uid};
    QVERIFY(rules.save(settings));
    QCOMPARE(covered(), QString("yynnn"));
    rules.only.unknown = true;
    QVERIFY(rules.save(settings));
    QCOMPARE(covered(), QString("yynyy"));
    rules.mode = RecordingRules::Except;
    QVERIFY(rules.save(settings));
    QCOMPARE(covered(), QString("yynyy"));
    rules.except.unknown = true;
    QVERIFY(rules.save(settings));
    QCOMPARE(covered(), QString("yynnn"));
    QCOMPARE(SettingsFile::read(settings)["ringtone"].toString(), QString("marimba"));
    // Something else in the file never turns recording on.
    QVERIFY(SettingsFile::write(settings, "recording", "all"));
    QCOMPARE(covered(), QString("nnnnn"));
}

void AgentTests::ruleRecordsAnsweredCalls() {
    auto r = recordingRig();
    started(*r);
    r->covered = true;
    QSignalSpy recordings(r->agent.get(), &Agent::RecordingsChanged);
    r->service->emitEvent(call(1, "incoming", "incoming"));
    QTRY_COMPARE(recordingState(*r), QString("armed"));
    QCOMPARE(r->store->count("recordings"), 0);
    // It is decided when the call comes in.
    r->covered = false;
    r->service->emitEvent(call(1, "incoming", "active"));
    QTRY_COMPARE(recordingState(*r), QString("recording"));
    QCOMPARE(r->awake.use_count(), 3);
    QCOMPARE(QFile::permissions(r->recordings()) & (QFile::ReadGroup | QFile::ReadOther | QFile::ExeOther), QFile::Permissions());
    QCOMPARE(CallStore(r->store->path()).recordings().size(), 0); // not before it is complete
    r->service->emitEvent(call(1, "incoming", "ended"));
    QTRY_COMPARE(recordings.size(), 1);
    QCOMPARE(r->awake.use_count(), 2);
    QCOMPARE(r->told(), QStringList{"stop"});
    const auto rows = CallStore(r->store->path()).recordings();
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows[0]["peer"].toString(), Number);
    QCOMPARE(rows[0]["direction"].toString(), QString("incoming"));
    QCOMPARE(rows[0]["seconds"].toDouble(), 4.);
    QVERIFY(QFile::exists(rows[0]["path"].toString()));
    QVERIFY(!rows[0]["path"].toString().contains("555"));
    QVERIFY(r->notifier.shown.isEmpty());
    // A call that nobody answers is not recorded.
    r->covered = true;
    r->service->emitEvent(call(1, "incoming", "incoming"));
    r->service->emitEvent(call(1, "incoming", "ended"));
    QTRY_COMPARE(r->store->count("calls"), 2);
    QTest::qWait(50);
    QCOMPARE(r->store->count("recordings"), 1);
}

void AgentTests::askedRecordingWaitsForTheAnswer() {
    auto r = recordingRig();
    started(*r);
    r->agent->SetRecording(1, true); // no such call
    r->service->emitEvent(call(1, "outgoing", "dialing"));
    QTRY_VERIFY(r->agent->Calls() != "[]");
    QCOMPARE(recordingState(*r), QString());
    r->agent->SetRecording(1, true);
    QCOMPARE(recordingState(*r), QString("armed"));
    r->service->emitEvent(call(1, "outgoing", "alerting"));
    r->service->emitEvent(call(1, "outgoing", "active"));
    QTRY_COMPARE(recordingState(*r), QString("recording"));
    // Stopped and started again: two recordings of one call.
    r->agent->SetRecording(1, false);
    QCOMPARE(recordingState(*r), QString());
    r->agent->SetRecording(1, true);
    QTRY_COMPARE(recordingState(*r), QString("recording"));
    r->service->emitEvent(call(1, "outgoing", "ended"));
    QTRY_COMPARE(CallStore(r->store->path()).recordings().size(), 2);
    QCOMPARE(CallStore(r->store->path()).recents().first()["recorded"].toInt(), 2);
    // The user can also turn off what the rule turned on.
    r->covered = true;
    r->service->emitEvent(call(2, "outgoing", "dialing"));
    QTRY_COMPARE(recordingState(*r), QString("armed"));
    r->agent->SetRecording(2, false);
    r->service->emitEvent(call(2, "outgoing", "active"));
    r->service->emitEvent(call(2, "outgoing", "ended"));
    QTRY_COMPARE(r->agent->Calls(), QString("[]"));
    QCOMPARE(r->store->count("recordings"), 2);
}

void AgentTests::heldCallPausesItsRecording() {
    auto r = recordingRig();
    started(*r);
    r->covered = true;
    r->service->emitEvent(call(1, "outgoing", "active"));
    QTRY_COMPARE(recordingState(*r), QString("recording"));
    r->service->emitEvent(call(1, "outgoing", "held"));
    QTRY_COMPARE(recordingState(*r), QString("paused"));
    const double seconds = r->recorder->seconds(1);
    QTest::qWait(60);
    QCOMPARE(r->recorder->seconds(1), seconds);
    r->service->emitEvent(call(1, "outgoing", "active"));
    QTRY_COMPARE(recordingState(*r), QString("recording"));
    r->service->emitEvent(call(1, "outgoing", "ended"));
    QTRY_COMPARE(r->told(), QStringList({"pause", "resume", "stop"}));
}

void AgentTests::failedRecordingsAreExplained() {
    struct Case { const char *last; bool early; int notices, kept; };
    for (const auto &c : {Case{"failed full", true, 1, 0}, Case{"saved 9.0 full", true, 1, 1}, Case{"", true, 1, 1},
                          Case{"failed silent", false, 0, 0}, Case{"failed file", false, 1, 0}}) {
        auto r = recordingRig(c.last, c.early);
        started(*r);
        r->covered = true;
        r->service->emitEvent(call(1, "outgoing", "active"));
        if (c.early) {
            QTRY_COMPARE(r->notifier.shown.size(), c.notices);
            QCOMPARE(recordingState(*r), QString()); // the button shows it too
        } else {
            QTRY_COMPARE(recordingState(*r), QString("recording"));
        }
        r->service->emitEvent(call(1, "outgoing", "ended"));
        QTRY_COMPARE(r->agent->Calls(), QString("[]"));
        QTRY_COMPARE(CallStore(r->store->path()).recordings().size(), c.kept);
        QTRY_COMPARE(r->store->count("recordings"), c.kept);
        QCOMPARE(QDir(r->recordings()).entryList(QDir::Files).size(), c.kept);
        QTRY_COMPARE(r->notifier.shown.size(), c.notices);
    }
    // Without the program there is no button, and no rule either.
    auto r = rig();
    CallRecorder none(r->store.get(), r->recordings(), r->dir.filePath("missing"));
    r->agent->setRecorder(&none, [](const QString &) { return true; });
    started(*r);
    r->service->emitEvent(call(1, "outgoing", "active"));
    QTRY_VERIFY(r->agent->Calls() != "[]");
    r->agent->SetRecording(1, true);
    QCOMPARE(r->agent->RecordingState(), QString("{\"available\":false,\"calls\":[]}"));
    QVERIFY(r->notifier.shown.isEmpty());
}

void AgentTests::interruptedRecordingsAreCompleted() {
    auto r = recordingRig();
    const auto now = QDateTime::currentDateTimeUtc();
    const auto row = r->store->callStarted(Number, "incoming", now);
    QVERIFY(r->store->addRecording(row, "kept.opus", now) && r->store->addRecording(row, "gone.opus", now));
    QDir().mkpath(r->recordings());
    QFile kept(r->recordings() + "/kept.opus");
    QVERIFY(kept.open(QIODevice::WriteOnly) && kept.write("7.5\n") > 0);
    kept.close();
    r->recorder->repair();
    QTRY_COMPARE(r->store->count("recordings"), 1);
    QTRY_COMPARE(CallStore(r->store->path()).recordings().size(), 1);
    QCOMPARE(CallStore(r->store->path()).recordings()[0]["seconds"].toDouble(), 7.5);
}

void AgentTests::recordingsAreCountedAndDeleted() {
    auto r = recordingRig();
    started(*r);
    r->covered = true;
    r->service->emitEvent(call(1, "outgoing", "active"));
    QTRY_COMPARE(recordingState(*r), QString("recording"));
    QVERIFY(!r->agent->DeleteRecording(1)); // still being written
    r->service->emitEvent(call(1, "outgoing", "ended"));
    QTRY_COMPARE(r->agent->RecordingCount({"+1 555 0100"}), 1);
    QCOMPARE(r->agent->RecordingCount({"+15550199"}), 0);
    QVERIFY(r->agent->DeleteRecording(1));
    QVERIFY(!r->agent->DeleteRecording(1));
    QCOMPARE(r->agent->RecordingCount({Number}), 0);
    QVERIFY(QDir(r->recordings()).isEmpty());
    QCOMPARE(r->store->count("calls"), 1); // the log keeps the call
}

QTEST_GUILESS_MAIN(AgentTests)
#include "agent_tests.moc"
