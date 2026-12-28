#include <QDir>
#include <cmath>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtTest>

#include "appservice.h"
#include "backend.h"
#include "callrecorder.h"
#include "callstore.h"
#include "contactbook.h"
#include "contactphoto.h"
#include "earscreen.h"
#include "keytones.h"
#include "phoneclient.h"
#include "proximity.h"
#include "recordings.h"
#include "ringtonepicker.h"
#include "rowsmodel.h"
#include "settingsfile.h"
#include "simsecurity.h"
#include <QSqlDatabase>
#include <QSqlQuery>
#include "theme.h"
#include "translator.h"
#include "updates.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr" && word != "QT_TR_NOOP") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

class FakeClient : public PhoneClient {
public:
    using PhoneClient::setVoice;
    void setAudio(int id, Control control, bool on, Done done) override {
        auto state = voice();
        QCOMPARE(id, state.id);
        ++controls;
        state.pending = true;
        setVoice(state);
        confirm = [this, state, done, control, on](bool accepted) mutable {
            state.pending = false;
            if (accepted) {
                if (control == Control::Mute)
                    state.muted = on;
                else
                    state.speaker = on;
            }
            setVoice(state);
            done(accepted, {});
        };
    }
    int controls = 0;
    std::function<void(bool)> confirm;
    bool available() const override { return up; }
    void sendSms(const QString &, const QString &, Done done) override { done(true, {}); }
    void retrySms(qlonglong, Done done) override { done(true, {}); }
    void markRead(const QString &) override {}
    void dial(const QString &number, Done done) override {
        dialled << number;
        done(dialOk, dialOk ? QString() : QStringLiteral("No network"));
    }
    void answer(Done done) override {
        ++answers;
        done(true, {});
    }
    void hangUp(int id, Done done) override {
        ++hangUps;
        hungUp = id;
        done(true, {});
    }
    void sendDtmf(const QString &digits, Done done) override {
        tones << digits;
        done(true, {});
    }
    void calls(std::function<void(const QString &)> done) override { done(current); }
    void recordingState(std::function<void(const QString &)> done) override { done(recording); }
    void setRecording(int id, bool on, Done done) override {
        asked << (on ? id : -id);
        if (done)
            done(true, {});
    }
    void deleteRecording(qlonglong id, Done done) override {
        deleted << id;
        done(deleteOk, {});
    }
    bool up = true;
    bool dialOk = true;
    QString current = QStringLiteral("[]");
    QStringList dialled, tones;
    int answers = 0, hangUps = 0, hungUp = -1;
    QString recording;
    QList<int> asked; // calls to record, or not (negative)
    QList<qlonglong> deleted;
    bool deleteOk = true;
};

class FakeTones : public KeyTones {
public:
    void play(const QString &key) override { played << key; }
    QStringList played;
};

// How strongly a frequency sounds in 16-bit samples (the Goertzel filter).
double strength(const QByteArray &wave, double frequency) {
    const auto *samples = reinterpret_cast<const qint16 *>(wave.constData() + 44);
    const qsizetype n = (wave.size() - 44) / 2;
    const double k = 2 * std::cos(2 * M_PI * frequency / 16000);
    double a = 0, b = 0;
    for (qsizetype i = 0; i < n; ++i) {
        const double c = samples[i] / 32768.0 + k * a - b;
        b = a;
        a = c;
    }
    return std::sqrt(a * a + b * b - k * a * b) / n;
}

// The service's control socket, as far as the SIM's PIN goes: it writes down
// each line and gives the next of the prepared answers.
class SimService : public QLocalServer {
public:
    explicit SimService(const QString &path) {
        listen(path);
        connect(this, &QLocalServer::newConnection, this, [this] {
            auto *wire = nextPendingConnection();
            connect(wire, &QLocalSocket::readyRead, this, [this, wire] {
                if (!wire->canReadLine())
                    return;
                lines << QString::fromUtf8(wire->readLine()).trimmed();
                const QByteArray answer = answers.isEmpty() ? QByteArray() : answers.takeFirst();
                if (answer != "silence") {
                    wire->write(answer);
                    wire->disconnectFromServer();
                }
            });
        });
    }
    QStringList lines;
    QList<QByteArray> answers;
};

const QByteArray Token(32, 'a');
QByteArray simReply(const QByteArray &state, int attempts) {
    return "ok {\"token\":\"" + Token + "\",\"state\":\"" + state + "\",\"attempts\":" + QByteArray::number(attempts) + "}\n";
}
QByteArray simStatus(const QByteArray &lock, bool enabled, const QByteArray &more = {}) {
    return R"({"hardware":true,"modem":true,"modem_state":"ready","call":"idle","capabilities":{"sim_pin":true},"sim_lock":")"
           + lock + R"(","sim_pin_enabled":)" + (enabled ? "true" : "false") + more + "}";
}

const qint64 Minute = 60 * 1000;

// A call log as the phone agent writes it (store.cpp): peer, direction,
// minutes ago, and how many seconds it was connected (-1: never answered).
struct Call {
    QString peer, direction;
    int minutesAgo, seconds;
};

QString makeStore(const QString &directory, const QList<Call> &calls) {
    const QString path = directory + "/phone.sqlite";
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "fixture");
        db.setDatabaseName(path);
        db.open();
        QSqlQuery query(db);
        query.exec("CREATE TABLE calls (id INTEGER PRIMARY KEY, peer TEXT NOT NULL, direction TEXT NOT NULL,"
                   " started INTEGER NOT NULL, answered INTEGER, ended INTEGER)");
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (const Call &call : calls) {
            const qint64 started = now - call.minutesAgo * Minute;
            query.prepare("INSERT INTO calls (peer, direction, started, answered, ended) VALUES (?, ?, ?, ?, ?)");
            query.addBindValue(call.peer);
            query.addBindValue(call.direction);
            query.addBindValue(started);
            query.addBindValue(call.seconds >= 0 ? QVariant(started + 5000) : QVariant(QMetaType(QMetaType::LongLong)));
            query.addBindValue(started + 5000 + qMax(0, call.seconds) * 1000);
            query.exec();
        }
        db.close();
    }
    QSqlDatabase::removeDatabase("fixture");
    return path;
}

// Recordings as the agent writes them: the calls' rows, and seconds of each.
void addRecordings(const QString &path, const QList<QPair<int, double>> &recordings) {
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "fixture");
        db.setDatabaseName(path);
        db.open();
        QSqlQuery query(db);
        query.exec("CREATE TABLE IF NOT EXISTS recordings (id INTEGER PRIMARY KEY, call INTEGER NOT NULL REFERENCES calls(id),"
                   " file TEXT NOT NULL UNIQUE, started INTEGER NOT NULL, seconds REAL)");
        for (const auto &[call, seconds] : recordings) {
            query.exec(QString("INSERT INTO recordings (call, file, started, seconds) SELECT id, id || '-%2.opus', answered, %2"
                               " FROM calls WHERE id = %1").arg(call).arg(seconds));
        }
        db.close();
    }
    QSqlDatabase::removeDatabase("fixture");
}

QVariantMap row(QObject *model, int index) {
    QVariantMap value;
    QMetaObject::invokeMethod(model, "get", Q_RETURN_ARG(QVariantMap, value), Q_ARG(int, index));
    return value;
}

} // namespace

class PhoneTests : public QObject {
    Q_OBJECT

private slots:
    // A start's number: plain, or a tel: link with its escapes and parameters.
    void startNumbers() {
        QCOMPARE(AppService::numberFrom({"05555550110"}), QString("05555550110"));
        QCOMPARE(AppService::numberFrom({"tel:+90%20555%20555%2001%2010"}), QString("+90 555 555 01 10"));
        QCOMPARE(AppService::numberFrom({"tel:+905555550110;phone-context=x"}), QString("+905555550110"));
        QCOMPARE(AppService::numberFrom({"agent"}), QString());
        QCOMPARE(AppService::numberFrom({}), QString());
    }

    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void keypadBuildsTheNumber() {
        QTemporaryDir dir;
        CallStore store(dir.path() + "/none.sqlite");
        FakeClient client;
        Backend backend(&store, &client);
        for (const char *key : {"+", "9", "0", "+", "5", "x", "55"})
            backend.press(QString::fromLatin1(key));
        QCOMPARE(backend.entry(), QString("+905"));
        backend.backspace();
        QCOMPARE(backend.entry(), QString("+90"));
        backend.clearEntry();
        QVERIFY(!backend.callEntry());
        QVERIFY(client.dialled.isEmpty());

        for (const QChar c : QString("05555550100"))
            backend.press(c);
        QVERIFY(backend.callEntry());
        QCOMPARE(client.dialled, QStringList{"+905555550100"});
        QCOMPARE(backend.entry(), QString());
    }

    void keysSoundTheirTones() {
        QTemporaryDir dir;
        CallStore store(dir.path() + "/none.sqlite");
        FakeClient client;
        FakeTones tones;
        Backend backend(&store, &client, &tones);
        for (const char *key : {"+", "5", "#", "x"})
            backend.press(QString::fromLatin1(key));
        QCOMPARE(tones.played, (QStringList{"+", "5", "#"}));

        // During a call, each tone sent is heard here too.
        tones.played.clear();
        emit client.callStateChanged(1, "outgoing", "active", "+905555550101");
        backend.tone("9");
        QCOMPARE(tones.played, QStringList{"9"});

        // Each key is its own pair: 5 is 770 and 1336 Hz, # is 941 and 1477.
        const QByteArray five = KeyTones::wave("5");
        QVERIFY(five.startsWith("RIFF"));
        QCOMPARE(five.size(), 44 + int(0.15 * 16000) * 2);
        QVERIFY(strength(five, 770) > 0.1);
        QVERIFY(strength(five, 1336) > 0.1);
        QVERIFY(strength(five, 697) < 0.05);
        QVERIFY(strength(five, 1477) < 0.05);
        const QByteArray hash = KeyTones::wave("#");
        QVERIFY(strength(hash, 941) > 0.1 && strength(hash, 1477) > 0.1);
        QVERIFY(KeyTones::wave("+").isEmpty());
    }

    void emergencyNumbersAreRefused() {
        QTemporaryDir dir;
        CallStore store(dir.path() + "/none.sqlite");
        FakeClient client;
        Backend backend(&store, &client);
        QVERIFY(Backend::isEmergency("112"));
        QVERIFY(Backend::isEmergency("911"));
        QVERIFY(!Backend::isEmergency("*112#"));
        QVERIFY(!Backend::isEmergency("05555550112"));
        QVERIFY(!backend.call("112"));
        QVERIFY(client.dialled.isEmpty());
        QVERIFY(backend.error().contains("Emergency"));
        backend.clearError();

        client.up = false;
        QVERIFY(!backend.call("05555550101"));
        QVERIFY(!backend.error().isEmpty());
        backend.clearError();
        client.up = true;
        client.dialOk = false;
        QVERIFY(backend.call("05555550101"));
        QCOMPARE(backend.error(), QString("No network"));
    }

    void simLockPreventsDialing() {
        QTemporaryDir dir;
        CallStore store(dir.path() + "/none.sqlite");
        FakeClient client;
        Backend backend(&store, &client);
        client.radio.receive(R"({"sim":"ready","capabilities":{"calls":false,"sms":true}})");
        QVERIFY(client.radio.blocked());
        QCOMPARE(client.radio.warning(), "This service does not support calls");
        QVERIFY(!backend.call("+12025550102"));
        QVERIFY(client.dialled.isEmpty());
        client.radio.receive(R"({"sim":"ready","capabilities":{"calls":true,"sms":false}})");
        QVERIFY(!client.radio.blocked() && client.radio.warning().isEmpty());
        client.radio.receive(R"({"sim":"pin"})");
        QVERIFY(client.radio.canUnlock());
        QVERIFY(!backend.call("+12025550102"));
        QVERIFY(client.dialled.isEmpty());
        client.radio.receive(R"({"sim":"ready","modem":"offline"})");
        QCOMPARE(client.radio.warning(), "The cellular service is not running");
        QVERIFY(!backend.call("+12025550102"));
        client.radio.receive(R"({"sim":"ready","modem":"ready"})");
        QVERIFY(client.radio.warning().isEmpty());
        // Wi-Fi Calling can work without an answer of the modem.
        client.radio.receive(R"({"sim":"ready","modem":"silent"})");
        QVERIFY(!client.radio.warning().isEmpty());
        QVERIFY(backend.call("+12025550102"));
        QCOMPARE(client.dialled.size(),1);
    }

    void oneCallFromOneUserAction() {
        QTemporaryDir dir;
        CallStore store(dir.path() + "/none.sqlite");
        FakeClient client;
        Backend backend(&store, &client);
        const QString peer = QStringLiteral("05555550101");
        QVERIFY(backend.call(peer));
        QVERIFY(!backend.call(peer)); // reply arrived before the first indication
        for (auto state : {"dialing", "alerting", "active", "held", "ending", "ended"}) {
            emit client.callStateChanged(256, "outgoing", state, peer);
            QVERIFY(!backend.call("05555550102"));
        }
        QCOMPARE(client.dialled.size(), 1);
        QTRY_VERIFY(!backend.inCall());
        QVERIFY(backend.call(peer));
        QCOMPARE(client.dialled.size(), 2);
    }

    void recentsAreNewestFirstWithMissedCalls() {
        QTemporaryDir dir;
        CallStore store(makeStore(dir.path(), {{"+905555550101", "incoming", 90, 125},
                                               {"+905555550102", "incoming", 30, -1},
                                               {"+905555550103", "outgoing", 5, -1}}));
        FakeClient client;
        Backend backend(&store, &client);
        QObject *recents = backend.recents();
        QCOMPARE(recents->property("count").toInt(), 3);
        QCOMPARE(row(recents, 0).value("peer").toString(), QString("+905555550103"));
        QCOMPARE(row(recents, 0).value("missed").toBool(), false); // outgoing, not answered
        QCOMPARE(row(recents, 1).value("missed").toBool(), true);
        QCOMPARE(row(recents, 2).value("seconds").toInt(), 125);
        QCOMPARE(row(recents, 2).value("name").toString(), QString("+90 555 555 01 01"));
    }

    // The contacts app's book names numbers, however the call log wrote them,
    // and a contact added later names them at once.
    void recentsAndCallsShowContactNames() {
        QTemporaryDir dir;
        CallStore store(makeStore(dir.path(), {{"+905555550101", "incoming", 90, 125},
                                               {"+905555550102", "incoming", 30, -1}}));
        FakeClient client;
        Backend backend(&store, &client);
        ContactBook book(dir.path() + "/contacts");
        backend.setContactBook(&book);
        Contact ada;
        ada.name = "Ada Lovelace";
        ada.phones = {{"cell", "0555 555 01 01"}};
        QVERIFY(book.save("phone", ada));
        QObject *recents = backend.recents();
        QTRY_COMPARE(row(recents, 1).value("name").toString(), QString("Ada Lovelace"));
        QCOMPARE(row(recents, 0).value("name").toString(), QString("+90 555 555 01 02"));
        QCOMPARE(backend.displayName("05555550101"), QString("Ada Lovelace"));
        QCOMPARE(row(recents, 1).value("known").toBool(), true);
        QCOMPARE(row(recents, 0).value("known").toBool(), false);
    }

    void contactsFilterAndWatchTheSharedBook() {
        QTemporaryDir dir;
        CallStore store(dir.path() + "/none.sqlite");
        FakeClient client;
        ContactBook book(dir.path() + "/contacts");
        Backend backend(&store, &client);
        backend.setContactBook(&book);
        Contact first, second, third;
        first.name = "İpek Işıl";
        first.phones = {{"cell", "0555 555 01 01"}, {"work", "+905555550102"}, {"", "+905555550101"}};
        second.name = "Ada";
        third.name = "Çiğdem";
        QVERIFY(book.save("phone", first));
        QVERIFY(book.save("phone", second));
        QVERIFY(book.save("phone", third));
        QObject *model = backend.contacts();
        QCOMPARE(model->property("count").toInt(), 0);
        backend.filterContacts("");
        QCOMPARE(model->property("count").toInt(), 3);
        QCOMPARE(row(model, 0).value("name").toString(), second.name);
        QVERIFY(row(model, 0).value("numbers").toStringList().isEmpty());
        for (const auto &query : {"ipek", "ISIL", "05 55", "+90 (555) 555 01 02", "0102"}) {
            backend.filterContacts(query);
            QCOMPARE(model->property("count").toInt(), 1);
            QCOMPARE(row(model, 0).value("name").toString(), first.name);
            QCOMPARE(row(model, 0).value("numbers").toStringList(),
                     QStringList({"+90 555 555 01 01", "+90 555 555 01 02"}));
        }
        backend.filterContacts(" cIgdem ");
        QCOMPARE(row(model, 0).value("name").toString(), third.name);
        backend.filterContacts("yilmaz");
        QCOMPARE(model->property("count").toInt(), 0);
        first.name = "İpek Yılmaz";
        QVERIFY(book.save("phone", first));
        QTRY_COMPARE(model->property("count").toInt(), 1);
        QCOMPARE(row(model, 0).value("name").toString(), first.name);
        QVERIFY(book.remove("phone/" + first.uid));
        QTRY_COMPARE(model->property("count").toInt(), 0);
        QVERIFY(client.dialled.isEmpty());
    }

    void theCallScreenFollowsTheAgent() {
        QTemporaryDir dir;
        CallStore store(dir.path() + "/none.sqlite");
        FakeClient client;
        // A call already ringing when the window opens.
        client.current = R"([{"id":1,"direction":"incoming","state":"incoming","number":"+905555550104"}])";
        Backend backend(&store, &client);
        QVERIFY(backend.inCall());
        QCOMPARE(backend.callState(), QString("incoming"));
        QCOMPARE(backend.callNumber(), QString("+905555550104"));
        backend.answer();
        QCOMPARE(client.answers, 1);

        // Tones only once connected.
        backend.tone("5");
        QVERIFY(client.tones.isEmpty());
        emit client.callStateChanged(1, "incoming", "active", "+905555550104");
        QCOMPARE(backend.callState(), QString("active"));
        QVERIFY(backend.callSince() > 0);
        backend.tone("5");
        backend.tone("#");
        QCOMPARE(client.tones, (QStringList{"5", "#"}));
        QCOMPARE(backend.tones(), QString("5#"));

        // A second call ringing takes the screen; the first stays underneath.
        emit client.callStateChanged(2, "incoming", "incoming", "+905555550105");
        QCOMPARE(backend.callId(), 2);
        QCOMPARE(backend.tones(), QString());
        emit client.callStateChanged(2, "incoming", "ended", "+905555550105");
        QCOMPARE(backend.callId(), 1);

        // The ended call stays on screen a moment.
        emit client.callStateChanged(1, "incoming", "ended", "+905555550104");
        QVERIFY(backend.inCall());
        QCOMPARE(backend.callState(), QString("ended"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend.inCall(), 4000);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void bundledLanguagesFollowSettings() {
        const QMap<QString, QString> titles{
            {"de", "Telefon"}, {"en", "Phone"}, {"es-MX", "Teléfono"}, {"fr", "Téléphone"},
            {"it", "Telefono"}, {"pt", "Telefone"}, {"ru", "Телефон"}, {"tr", "Telefon"}
        };
        QTemporaryDir dir;
        const QString path = dir.path() + "/language";
        Translator translator(path);
        for (auto it = titles.begin(); it != titles.end(); ++it) {
            QVERIFY(write(path, it.key().toUtf8()));
            QTRY_COMPARE(translator.language(), it.key());
            QCOMPARE(translator.translate("Main", "Phone"), it.value());
            if (it.key() != "en")
                QVERIFY(translator.translate("Main", "Quit") != "Quit");
        }
        QVERIFY(write(path, "pt-BR"));
        QTRY_COMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Phone"), titles.value("pt"));
        QVERIFY(write(path, "zz"));
        QTRY_COMPARE(translator.language(), QString("zz"));
        QCOMPARE(translator.translate("Main", "Phone"), titles.value("en"));
    }

    void catalogsMatchTheEnglishOne() {
        // Every shipped catalog must be complete, embedded and preserve
        // placeholders and each language's plural forms.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            if (readCatalog(":/i18n/" + file.fileName()) != catalog)
                problems << code + ": resource missing or stale";
            for (const QString &key : english.keys())
                if (!catalog.contains(key))
                    problems << code + ": missing " + key;
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void contactsTabSearchAndDial() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        CallStore store(makeStore(dir.path(), {}));
        FakeClient client;
        ContactBook book(dir.path() + "/contacts");
        Backend backend(&store, &client);
        backend.setContactBook(&book);
        Contact person;
        person.name = "Quinn";
        person.phones = {{"cell", "0555 555 01 01"}, {"work", "+905555550102"}};
        person.emails = {{"home", "demo@example.invalid"}};
        person.note = "Example note";
        QImage picture(160, 160, QImage::Format_RGB32);
        picture.fill(QColor("#3366cc"));
        const QString path = dir.path() + "/sample.jpg";
        QVERIFY(picture.save(path));
        QVERIFY(ContactPhoto::replace(person, ContactPhoto::fromFile(path)));
        QVERIFY(book.save("phone", person));

        QStringList warnings;
        QQmlApplicationEngine engine;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        RingtonePicker ringtones(Ringtones(dir.path() + "/settings.json", dir.path() + "/own", dir.path()));
        ringtones.setProgram("/bin/true");
        SimSecurity sim;
        engine.rootContext()->setContextProperty("ringtones", &ringtones);
        Recordings recordings(&store, &client, &backend, dir.path() + "/settings.json", "/bin/true");
        engine.rootContext()->setContextProperty("recordings", &recordings);
        engine.rootContext()->setContextProperty("sim", &sim);
        Proximity proximity(dir.path() + "/iio");
        engine.rootContext()->setContextProperty("proximity", &proximity);
        Updates updates({"/none", "/none"});
        engine.rootContext()->setContextProperty("updates", &updates);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(320, 480);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto find = [window](const QString &name) { return item(window->contentItem(), name); };
        auto tap = [window](QQuickItem *control) {
            QVERIFY(control && control->isVisible());
            const auto center = control->mapToScene(QPointF(control->width() / 2, control->height() / 2));
            QTest::mouseClick(window, Qt::LeftButton, {}, center.toPoint());
        };
        QTRY_VERIFY(find("keypadPage")->isVisible());
        QTRY_VERIFY(find("contactsTab"));
        const auto *tab = find("contactsTab");
        // The second of four equal tabs.
        QTRY_VERIFY(qAbs(tab->mapToScene(QPointF(tab->width() / 2, 0)).x() - 120) <= 1);
        backend.setEntry("046");
        tap(find("contactsTab"));
        auto *search = find("contactSearch");
        QVERIFY(search);
        QTRY_VERIFY(search->isVisible());
        tap(search);
        QTRY_VERIFY(search->hasActiveFocus());
        QTest::keyClick(window, 'q');
        QTest::keyClick(window, '5');
        QCOMPARE(search->property("text").toString(), QString("q5"));
        QCOMPARE(find("contacts")->property("count").toInt(), 0);
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(find("contacts")->property("count").toInt(), 1);
        QCOMPARE(search->property("text").toString(), QString("q"));
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.entry(), QString("046"));
        QVERIFY(client.dialled.isEmpty());
        QTRY_VERIFY(find("contactRowName") && find("contactRowName")->width() > 60);
        QTRY_VERIFY(find("contactAvatar")->property("hasPhoto").toBool());
        tap(find("contactRowName"));
        QTRY_VERIFY_WITH_TIMEOUT(find("phoneContactDetails"), 1200);
        QTRY_VERIFY(!find("contacts")->isEnabled());
        QCOMPARE(find("contactName")->property("text").toString(), QString("Quinn"));
        QVERIFY(find("detailsAvatar")->property("hasPhoto").toBool());
        QVERIFY(find("editButton")->isVisible());
        QVERIFY(find("messageButton")->isVisible());
        const auto data = find("phoneContactDetails")->property("contact").toMap();
        QCOMPARE(data.value("note").toString(), person.note);
        QCOMPARE(data.value("emails").toList().size(), 1);
        QCOMPARE(data.value("phones").toList().size(), 2);
        person.name = "Quinn Q.";
        QVERIFY(book.save("phone", person));
        QTRY_COMPARE(find("contactName")->property("text").toString(), person.name);
        QTRY_VERIFY(find("backButton")->width() > 20);
        tap(find("backButton"));
        QTRY_VERIFY(!find("phoneContactDetails"));
        QCOMPARE(search->property("text").toString(), QString("q"));
        QTRY_VERIFY(find("contactAvatar") && find("contactAvatar")->isVisible());
        tap(find("contactAvatar"));
        QTRY_VERIFY(find("phoneContactDetails"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!find("phoneContactDetails"));
        QVERIFY(client.dialled.isEmpty());
        tap(find("clearSearch"));
        QCOMPARE(search->property("text").toString(), QString());
        tap(search);
        backend.setEntry("046"); // opening tel: even with the same digits
        QTRY_VERIFY(find("keypadPage")->isVisible());
        QVERIFY(!search->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(find("settingsPage")->isVisible());
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(find("recentsPage")->isVisible());
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(search->isVisible());
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(find("keypadPage")->isVisible());
        QTest::keyClick(window, Qt::Key_Tab, Qt::ShiftModifier);
        QTRY_VERIFY(search->isVisible());
        QTRY_VERIFY(find("callContact1") && find("callContact1")->isVisible());
        auto *button = find("callContact1");
        QTRY_VERIFY(button->width() >= 48 && button->height() >= 48);
        tap(button);
        tap(button);
        QCOMPARE(client.dialled, QStringList{"+905555550102"});
        emit client.callStateChanged(4, "outgoing", "active", "+905555550102");
        QTRY_VERIFY(!button->isEnabled() && !search->isEnabled());
        QTRY_VERIFY(find("callAvatar")->property("hasPhoto").toBool());
        QVERIFY(!find("openContact0")->isEnabled());
        QTest::keyClick(window, '2');
        QCOMPARE(client.tones, QStringList{"2"});
        QCOMPARE(client.dialled.size(), 1);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void audioFollowsOnlyTheActiveCall() {
        QTemporaryDir dir;
        CallStore store(dir.path() + "/none.sqlite");
        FakeClient client;
        Backend backend(&store, &client);
        client.setVoice({1, true, true});
        QVERIFY(!backend.muted() && !backend.speaker());
        backend.callEvent(256, "incoming", "incoming", {});
        backend.setMuted(true);
        backend.callEvent(256, "incoming", "active", {});
        backend.setSpeaker(true);
        QCOMPARE(client.controls, 0);
        client.setVoice({256});
        QVERIFY(backend.audioReady());
        backend.setMuted(true);
        backend.setMuted(true);
        backend.setSpeaker(true);
        QCOMPARE(client.controls, 1);
        QVERIFY(!backend.muted() && !backend.audioReady());
        client.confirm(false);
        QVERIFY(!backend.muted() && !backend.error().isEmpty());
        backend.clearError();
        backend.setMuted(true);
        client.confirm(true);
        backend.setSpeaker(true);
        client.confirm(true);
        QVERIFY(backend.muted() && backend.speaker());
        backend.callEvent(256, "incoming", "active", {});
        QCOMPARE(client.controls, 3);
        QVERIFY(backend.muted() && backend.speaker());
        backend.callEvent(256, "incoming", "ended", {});
        QVERIFY(!backend.audioReady() && !backend.muted() && !backend.speaker());
        backend.setMuted(false);
        QCOMPARE(client.controls, 3);
        client.setVoice({});
        backend.callEvent(256, "outgoing", "active", {});
        QVERIFY(!backend.audioReady());
        client.setVoice({256});
        QVERIFY(backend.audioReady() && !backend.muted() && !backend.speaker());
    }

    void proximityReadsTheFirstSensorThatKnowsNear() {
        QTemporaryDir dir;
        const QString devices = dir.path();
        QVERIFY(QDir(devices).mkdir("iio:device0") && QDir(devices).mkdir("iio:device1"));
        // No level: it can't tell what is near.
        QVERIFY(write(devices + "/iio:device0/in_proximity_raw", "900\n"));
        QVERIFY(!Proximity(devices).available());
        const QString value = devices + "/iio:device1/in_proximity_raw";
        QVERIFY(write(value, "100\n"));
        QVERIFY(write(devices + "/iio:device1/in_proximity_nearlevel", "50\n"));

        Proximity sensor(devices);
        QSignalSpy changed(&sensor, &Proximity::coveredChanged);
        QVERIFY(sensor.available() && !sensor.watching());
        // Nobody reads it, so it can stay off.
        QTest::qWait(250);
        QVERIFY(!sensor.covered() && changed.isEmpty());
        sensor.setWatching(true);
        QVERIFY(sensor.covered());
        QVERIFY(write(value, "0\n"));
        QTRY_VERIFY(!sensor.covered());
        QVERIFY(write(value, "100\n"));
        QTRY_VERIFY(sensor.covered());
        // A few readings that fail change nothing. A sensor that stays silent
        // gives the call back, and is trusted again once it answers.
        QVERIFY(QFile::remove(value));
        QTest::qWait(250);
        QVERIFY(sensor.covered());
        QTRY_VERIFY(!sensor.covered());
        QVERIFY(sensor.watching() && write(value, "100\n"));
        QTRY_VERIFY(sensor.covered());
        sensor.setWatching(false);
        QVERIFY(!sensor.covered() && !sensor.watching());
        QCOMPARE(changed.size(), 6);
    }

    void theScreenIsAskedOffWhileCovered() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir("iio:device0"));
        const QString value = dir.path() + "/iio:device0/in_proximity_raw";
        QVERIFY(write(value, "0\n"));
        QVERIFY(write(dir.path() + "/iio:device0/in_proximity_nearlevel", "50\n"));
        const QString program = dir.path() + "/powerctl", log = dir.path() + "/told";
        // Slow, as a busy service may be: a request must not overtake the one before.
        const auto service = [&](const QByteArray &ending) {
            return write(program, "#!/bin/sh\nsleep 0.3\necho \"$*\" >>'" + log.toLocal8Bit() + "'\n" + ending)
                && QFile::setPermissions(program, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        };
        const auto told = [&] {
            QFile file(log);
            return file.open(QIODevice::ReadOnly) ? QString(file.readAll()).split('\n', Qt::SkipEmptyParts) : QStringList();
        };
        Proximity sensor(dir.path());
        QVERIFY(service("exit 0\n"));
        EarScreen screen(&sensor, program);
        sensor.setWatching(true);
        QTest::qWait(400);
        QVERIFY(told().isEmpty());

        // Said again for as long as it holds.
        QVERIFY(write(value, "100\n"));
        QTRY_COMPARE(told(), (QStringList{"near", "near", "near"}));
        sensor.setWatching(false);
        QTRY_COMPARE(told().last(), QString("far"));
        const auto said = told().size();
        QTest::qWait(1500);
        QCOMPARE(told().size(), said);

        // Moved away again while the first request is still on its way.
        QVERIFY(QFile::remove(log));
        sensor.setWatching(true);
        QVERIFY(sensor.covered());
        sensor.setWatching(false);
        QTRY_COMPARE(told(), (QStringList{"near", "far"}));

        // A service that doesn't know the request is asked once each time.
        QVERIFY(QFile::remove(log));
        QVERIFY(service("echo unknown\nexit 1\n"));
        sensor.setWatching(true);
        QTest::qWait(2000);
        QCOMPARE(told(), QStringList{"near"});
        sensor.setWatching(false);
        QTRY_COMPARE(told(), (QStringList{"near", "far"}));

        // No such service: nothing to say, and the cover works without it.
        QVERIFY(QFile::remove(log) && QFile::remove(program));
        sensor.setWatching(true);
        QVERIFY(sensor.covered());
        QTest::qWait(1500);
        QVERIFY(service("exit 0\n"));
        sensor.setWatching(false);
        QTRY_COMPARE(told(), QStringList{"far"});
    }

    void theEarCantTouchTheCall() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "en_US"));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        CallStore store(dir.path() + "/none.sqlite");
        FakeClient client;
        Backend backend(&store, &client);
        const QString value = dir.path() + "/iio:device0/in_proximity_raw";
        QVERIFY(QDir(dir.path()).mkdir("iio:device0"));
        QVERIFY(write(value, "0\n"));
        QVERIFY(write(dir.path() + "/iio:device0/in_proximity_nearlevel", "50\n"));
        Proximity proximity(dir.path());
        RingtonePicker ringtones(Ringtones(dir.path() + "/settings.json", dir.path() + "/own", dir.path()));
        ringtones.setProgram("/bin/true");
        SimSecurity sim;
        QStringList warnings;
        QQmlApplicationEngine engine;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("ringtones", &ringtones);
        Recordings recordings(&store, &client, &backend, dir.path() + "/settings.json", "/bin/true");
        engine.rootContext()->setContextProperty("recordings", &recordings);
        engine.rootContext()->setContextProperty("sim", &sim);
        engine.rootContext()->setContextProperty("proximity", &proximity);
        Updates updates({"/none", "/none"});
        engine.rootContext()->setContextProperty("updates", &updates);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *cover = window->findChild<QObject *>("earCover");
        QVERIFY(cover);
        const auto covered = [cover] { return cover->property("visible").toBool(); };
        const auto touchHangUp = [window] {
            auto *button = item(window->contentItem(), "hangUpButton");
            const QPoint at = button->mapToScene(button->boundingRect().center()).toPoint();
            QTest::mouseClick(window, Qt::LeftButton, {}, at);
        };
        const auto before = window->visibility();

        // No call: a hand over the sensor is nobody's business.
        QVERIFY(!proximity.watching());
        // One that rings must stay answerable, in a pocket as well.
        backend.callEvent(1, "in", "incoming", "+905555550104");
        QVERIFY(!proximity.watching());
        backend.callEvent(1, "in", "active", "+905555550104");
        QTRY_VERIFY(proximity.watching());
        QVERIFY(!covered());

        QVERIFY(write(value, "100\n"));
        QTRY_VERIFY(covered());
        // A window that changes its size here comes back with a title bar on the phone.
        QCOMPARE(window->visibility(), before);
        QCOMPARE(window->grabWindow().pixelColor(window->width() / 2, 8), QColor(Qt::black));
        touchHangUp();
        QCOMPARE(client.hangUps, 0);

        QVERIFY(write(value, "0\n"));
        QTRY_VERIFY(!covered());
        QCOMPARE(window->visibility(), before);
        QTRY_VERIFY((touchHangUp(), client.hangUps > 0));

        // On the speaker the phone lies on the table or in the hand.
        client.setVoice({1, false, true, false});
        QTRY_VERIFY(!proximity.watching());
        client.setVoice({1, false, false, false});
        QTRY_VERIFY(proximity.watching());
        // The other side hangs up while the phone is at the ear.
        QVERIFY(write(value, "100\n"));
        QTRY_VERIFY(covered());
        backend.callEvent(1, "in", "ended", "+905555550104");
        QTRY_VERIFY(!covered() && !proximity.watching());
        QCOMPARE(window->visibility(), before);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void callControlsFitWithAndWithoutKeypad_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QString>("language");
        QTest::newRow("compact") << QSize(320,480) << QString("tr");
        for (const char *code : {"de", "es-MX", "fr", "it", "pt", "ru"})
            QTest::newRow(code) << QSize(320,480) << QString(code);
        QTest::newRow("short") << QSize(390,640) << QString("en");
        QTest::newRow("D211") << QSize(432,768) << QString("tr");
        QTest::newRow("large") << QSize(1080,1920) << QString("en");
    }

    void callControlsFitWithAndWithoutKeypad() {
        QFETCH(QSize, size);
        QFETCH(QString, language);
        QTemporaryDir dir;
        const auto preview = qEnvironmentVariable("PHONE_CALL_PREVIEWS");
        if (!preview.isEmpty() && QFile::exists(preview + "/colors.toml")) {
            QVERIFY(QDir(dir.path()).mkdir("theme"));
            QVERIFY(QFile::copy(preview + "/colors.toml", dir.path() + "/theme/colors.toml"));
        }
        QVERIFY(write(dir.path() + "/language", language.toUtf8()));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        CallStore store(dir.path() + "/none.sqlite");
        FakeClient client;
        Backend backend(&store, &client);
        ContactBook book(dir.path() + "/contacts");
        Contact person;
        person.name = "Deniz Yılmaz";
        person.phones = {{"cell", "+905555550104"}};
        QVERIFY(book.save("phone", person));
        backend.setContactBook(&book);
        QStringList warnings;
        QQmlApplicationEngine engine;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        RingtonePicker ringtones(Ringtones(dir.path() + "/settings.json", dir.path() + "/own", dir.path()));
        ringtones.setProgram("/bin/true");
        SimSecurity sim;
        engine.rootContext()->setContextProperty("ringtones", &ringtones);
        Recordings recordings(&store, &client, &backend, dir.path() + "/settings.json", "/bin/true");
        engine.rootContext()->setContextProperty("recordings", &recordings);
        engine.rootContext()->setContextProperty("sim", &sim);
        Proximity proximity(dir.path() + "/iio");
        engine.rootContext()->setContextProperty("proximity", &proximity);
        Updates updates({"/none", "/none"});
        engine.rootContext()->setContextProperty("updates", &updates);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(size);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto find = [window](const QString &name) { return item(window->contentItem(), name); };
        const auto shot = [&](QString tag) {
            if (!preview.isEmpty())
                QVERIFY(window->grabWindow().save(preview + "/" + QTest::currentDataTag() + "-" + tag + ".png"));
        };
        auto tap = [window](QQuickItem *control) {
            QVERIFY(control && control->isVisible() && control->isEnabled());
            QTest::mouseClick(window, Qt::LeftButton, {}, control->mapToScene(control->boundingRect().center()).toPoint());
        };
        client.recording = R"({"available":true,"calls":[]})";
        emit client.availableChanged();
        auto *mute = find("muteToggle"), *speaker = find("speakerToggle"), *pad = find("keypadToggle");
        auto *record = find("recordToggle");
        auto *status = find("audioStatus"), *hang = find("hangUpButton");
        QVERIFY(mute && speaker && pad && status && hang);
        backend.callEvent(256, "incoming", "incoming", "+905555550104");
        QVERIFY(!mute->isVisible() && !speaker->isVisible());
        backend.callEvent(256, "incoming", "active", "+905555550104");
        QVERIFY(!mute->isEnabled() && !speaker->isEnabled());
        client.setVoice({256});
        QTRY_VERIFY(mute->mapToScene({}).y() > size.height()/2);
        shot("active");
        tap(mute);
        QCOMPARE(client.controls, 1);
        QVERIFY(!mute->isEnabled() && !backend.muted());
        client.confirm(true);
        tap(speaker);
        QCOMPARE(client.controls, 2);
        client.confirm(true);
        QVERIFY(backend.muted() && backend.speaker());
        const QJsonObject catalog = readCatalog(":/i18n/" + language + ".json");
        const auto label = catalog["Speaker"].toString() + "  ·  " + catalog["Microphone off"].toString();
        QTRY_COMPARE(status->property("text").toString(), label);
        auto bounds = [](QQuickItem *control) { return control->mapRectToScene(control->boundingRect()); };
        QTRY_VERIFY(bounds(mute).right() < bounds(pad).left());
        QVERIFY(bounds(pad).right() < bounds(speaker).left());
        QVERIFY(bounds(speaker).right() < bounds(record).left() && bounds(record).right() <= size.width());
        emit client.recordingChanged(R"({"available":true,"calls":[{"id":256,"state":"recording","seconds":754}]})");
        QTRY_VERIFY(find("recordingStatus")->isVisible());
        QVERIFY(find("recordingStatus")->property("text").toString().endsWith("12:34"));
        QVERIFY(bounds(hang).bottom() <= size.height());
        shot("muted");
        tap(pad);
        auto *keys = find("callKeypad");
        QTRY_VERIFY(keys->isVisible() && bounds(keys).top() > 0 && bounds(keys).bottom() < bounds(mute).top());
        QTRY_VERIFY(qAbs(bounds(item(keys, "key5")).center().x() - size.width()/2) < 2);
        tap(item(keys, "key5"));
        QCOMPARE(client.tones, QStringList{"5"});
        QTRY_VERIFY(bounds(find("sentTones")).bottom() <= bounds(keys).top());
        QTRY_VERIFY(bounds(mute).bottom() < bounds(hang).top());
        QVERIFY(bounds(hang).bottom() <= size.height());
        QVERIFY(bounds(find("callStatus")).top() >= 0);
        QVERIFY(status->isVisible() && backend.muted());
        shot("keypad");
        tap(speaker);
        client.confirm(true);
        QVERIFY(backend.muted() && !backend.speaker());
        tap(mute);
        client.confirm(true);
        QVERIFY(!backend.muted() && !backend.speaker());
        tap(pad);
        QTRY_VERIFY(!keys->isVisible());
        QVERIFY(client.dialled.isEmpty());
        QCOMPARE(client.hangUps, 0);
        QCOMPARE(client.controls, 4);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void updatesFromTheSettings() {
        QTemporaryDir dir;
        const auto preview = qEnvironmentVariable("PHONE_CALL_PREVIEWS");
        if (!preview.isEmpty() && QFile::exists(preview + "/colors.toml"))
            QVERIFY(QDir(dir.path()).mkdir("theme") && QFile::copy(preview + "/colors.toml", dir.path() + "/theme/colors.toml"));
        QVERIFY(write(dir.path() + "/language", qEnvironmentVariable("PHONE_CALL_LANGUAGE", "en").toUtf8()));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        const auto done = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
        Theme theme(dir.path());
        CallStore store(makeStore(dir.path(), {}));
        FakeClient client;
        Backend backend(&store, &client);
        const QString settings = dir.path() + "/settings.json";
        Recordings recordings(&store, &client, &backend, settings, "/bin/true");
        translator.followSettings(settings);

        // An updater that says what the file "step" tells it to.
        const Updates::Places places{dir.path() + "/updater", dir.path() + "/lock", dir.path() + "/known",
                                     dir.path() + "/state", settings, dir.path() + "/told"};
        QVERIFY(write(places.program, "#!/bin/bash\ncd \"${0%/*}\"; echo \"$1\" >> ran\n"
                                      "if [[ $1 == check ]]; then [[ -e answer ]] || exit 3; cp answer known; exit; fi\n"
                                      "for ((i = 0; i < 600; i++)); do read -r phase progress problem < step\n"
                                      "echo \"{\\\"phase\\\":\\\"$phase\\\",\\\"progress\\\":$progress,\\\"problem\\\":\\\"$problem\\\",\\\"pid\\\":$$}\" > new; mv new state\n"
                                      "[[ $phase != done && $phase != failed ]] || exit 0; sleep 0.05; done\n"));
        QFile::setPermissions(places.program, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        const auto step = [&](const QByteArray &text) { return write(dir.path() + "/step.new", text + "\n")
            && ::rename(qPrintable(dir.path() + "/step.new"), qPrintable(dir.path() + "/step")) == 0; };
        const auto finish = qScopeGuard([&] { step("failed 0 install"); }); // whatever happens, it ends
        const auto ran = [&] {
            QFile file(dir.path() + "/ran");
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts) : QStringList();
        };
        const auto answer = [&](const char *version, qint64 checked) {
            return QJsonDocument(QJsonObject{{"version", version}, {"size", 3355443}, {"checked", checked},
                {"news", QJsonObject{{"en", QJsonArray{"Update Phone Suite from Phone's settings", "Both sides of a call are equally loud"}},
                                     {"tr", QJsonArray{"Phone Suite artık ayarlardan güncellenir", "Aramada iki taraf da aynı yükseklikte duyulur"}}}}}).toJson();
        };
        const qint64 now = QDateTime::currentSecsSinceEpoch();

        // Phone built alone has nothing to update.
        QVERIFY(!Updates(places).available());
        QVERIFY(write(places.installed, R"({"version":"0.1.11"})"));
        Updates updates(places);
        QVERIFY(updates.available());
        QVERIFY(!updates.automatic()); // asked of nobody unless the user wants it
        updates.setLanguage(translator.language());
        QSignalSpy restarts(&updates, &Updates::restartRequested);

        QStringList warnings;
        QQmlApplicationEngine engine;
        connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        RingtonePicker ringtones(Ringtones(settings, dir.path() + "/own", dir.path()));
        ringtones.setProgram("/bin/true");
        SimSecurity sim;
        Proximity proximity(dir.path() + "/iio");
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("ringtones", &ringtones);
        engine.rootContext()->setContextProperty("recordings", &recordings);
        engine.rootContext()->setContextProperty("sim", &sim);
        engine.rootContext()->setContextProperty("proximity", &proximity);
        engine.rootContext()->setContextProperty("updates", &updates);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const auto find = [&](const QString &name) { return item(window->contentItem(), name); };
        const auto tap = [&](const QString &name) {
            QTRY_VERIFY2(find(name) && find(name)->isVisible() && find(name)->height() > 20, qPrintable(name));
            QTest::qWait(30); // for the layout around it
            QQuickItem *target = find(name);
            QTest::mouseClick(window, Qt::LeftButton, {}, target->mapToScene(target->boundingRect().center()).toPoint());
        };
        const auto back = [&](const QString &name) {
            QQuickItem *target = item(find(name), "settingsBack");
            QVERIFY(target);
            QTest::mouseClick(window, Qt::LeftButton, {}, target->mapToScene(target->boundingRect().center()).toPoint());
            QTRY_VERIFY(!find(name));
        };
        const auto shot = [&](const QString &name) {
            if (!preview.isEmpty()) {
                QTest::qWait(250);
                QVERIFY(window->grabWindow().save(preview + "/" + name + ".png"));
            }
        };

        // The language changes under the finger, and back.
        tap("settingsTab");
        tap("languageRow");
        QTRY_VERIFY(find("language-system") && find("language-system")->property("chosen").toBool());
        shot("language");
        tap("language-tr");
        QTRY_VERIFY(find("language-tr")->property("chosen").toBool() && !find("language-system")->property("chosen").toBool());
        QCOMPARE(translator.language(), QString("tr"));
        shot("language-tr");
        back("languagePage");
        shot("settings-tr");
        tap("languageRow");
        tap("language-system");
        QTRY_COMPARE(translator.choice(), QString());
        back("languagePage");

        // Opening the page looks. GitHub does not answer at first.
        QTRY_VERIFY(find("updateRow") && find("updateRow")->isVisible());
        QVERIFY(ran().isEmpty());
        shot("update-settings");
        tap("updateRow");
        QTRY_COMPARE(updates.phase(), QString("failed"));
        QCOMPARE(updates.problem(), QString("network"));
        QVERIFY(updates.unchecked()); // no update failed, only the look
        QCOMPARE(find("updateTitle")->property("text").toString(), translator.language() == "en" ? QString("Could not check for updates")
            : translator.translate("UpdatePage", "Could not check for updates"));
        QCOMPARE(ran(), QStringList{"check"});
        shot("update-network");
        QVERIFY(write(dir.path() + "/answer", answer("0.1.11", now)));
        tap("updateAction");
        QTRY_COMPARE(updates.phase(), QString("latest"));
        shot("update-latest");
        tap("updateAutomatic");
        QTRY_VERIFY(updates.automatic());
        QCOMPARE(SettingsFile::read(settings).value("updates").toObject().value("automatic").toBool(), true);
        QVERIFY(write(dir.path() + "/answer", answer("0.1.12", now)));
        tap("updateAction");
        QTRY_COMPARE(updates.phase(), QString("available"));
        QCOMPARE(updates.news().size(), 2);
        shot("update-available");

        // The password was not given. The button then tries the same again.
        QVERIFY(step("failed 0 password"));
        tap("updateAction");
        QTRY_COMPARE(updates.phase(), QString("failed"));
        QCOMPARE(updates.problem(), QString("password"));
        QVERIFY(!updates.unchecked());
        shot("update-password");
        QVERIFY(step("downloading 62"));
        tap("updateAction");
        QTRY_COMPARE(updates.progress(), 0.62);
        QCOMPARE(updates.phase(), QString("downloading"));
        QCOMPARE(ran().filter("install").size(), 2);
        QVERIFY(!find("updateAction")->isVisible());
        shot("update-downloading");
        // Another window finds the installation that is under way.
        Updates second(places);
        QTRY_COMPARE(second.phase(), QString("downloading"));
        QVERIFY(step("installing 100"));
        QTRY_COMPARE(updates.phase(), QString("installing"));
        shot("update-installing");
        QVERIFY(write(places.installed, R"({"version":"0.1.12"})"));
        QVERIFY(step("done 100"));
        QTRY_COMPARE(updates.phase(), QString("done"));
        QTRY_COMPARE(second.phase(), QString("done"));
        QCOMPARE(updates.installed(), QString("0.1.12"));
        shot("update-done");
        tap("updateAction");
        QTRY_COMPARE(restarts.size(), 1);
        // The restarted app starts afresh, whatever the last one left behind.
        QCOMPARE(Updates(places).phase(), QString("latest"));
        // An installation that died does not go on for ever.
        QVERIFY(write(places.state, R"({"phase":"installing","progress":100,"pid":999999999})"));
        QCOMPARE(Updates(places).phase(), QString("latest"));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void ownLanguageComesBeforeOmarchys() {
        QTemporaryDir dir;
        const QString system = dir.path() + "/language", settings = dir.path() + "/phone/settings.json";
        QVERIFY(write(system, "tr\n"));
        QVERIFY(QDir(dir.path()).mkdir("phone") && write(settings, R"({"ringtone":"/x.ogg"})"));
        Translator translator(system);
        translator.followSettings(settings);
        QCOMPARE(translator.choice(), QString());
        QCOMPARE(translator.translate("Main", "Settings"), QString("Ayarlar"));
        // The agent, which reads the same file, follows the window.
        Translator agent(system);
        agent.followSettings(settings);
        translator.setChoice("de");
        QCOMPARE(translator.language(), QString("de")); // at once
        QTRY_COMPARE(agent.language(), QString("de"));
        QCOMPARE(SettingsFile::read(settings).value("ringtone").toString(), QString("/x.ogg"));
        // Omarchy's language no longer matters, but is known.
        QVERIFY(write(system, "fr\n"));
        QTRY_COMPARE(translator.systemLanguage(), QString("fr"));
        QCOMPARE(translator.language(), QString("de"));
        QCOMPARE(Translator(system).language(), QString("fr"));
        translator.setChoice("");
        QCOMPARE(translator.language(), QString("fr"));
        QTRY_COMPARE(agent.language(), QString("fr"));
        // What makes no sense is no choice.
        QVERIFY(write(settings, R"({"language":"../../etc"})"));
        QTRY_COMPARE(agent.choice(), QString());
        QCOMPARE(agent.language(), QString("fr"));

        // Each language is there under its own name.
        const QVariantList languages = translator.languages();
        QCOMPARE(languages.size(), 8);
        QSet<QString> names;
        for (const QVariant &language : languages)
            names << language.toMap().value("name").toString();
        QCOMPARE(names.size(), 8);
        QVERIFY(names.contains("English") && names.contains("Türkçe") && !names.contains(""));
        QCOMPARE(translator.nameOf("pt-BR"), QString("Português"));
        QCOMPARE(translator.nameOf("da"), QString("English")); // which is what one gets
    }

    void newVersionsAreToldOnce() {
        QTemporaryDir dir;
        const Updates::Places places{dir.path() + "/updater", dir.path() + "/lock", dir.path() + "/known",
                                     dir.path() + "/state", dir.path() + "/settings.json", dir.path() + "/told"};
        QVERIFY(write(places.installed, R"({"version":"0.1.9"})"));
        QVERIFY(write(places.program, "#!/bin/bash\ncd \"${0%/*}\"; echo \"$1\" >> ran\n"
                                      "echo '{\"version\":\"0.1.10\",\"size\":1,\"checked\":'$(date +%s)',\"news\":{}}' > known\n"));
        QFile::setPermissions(places.program, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QStringList told;
        const auto agent = [&] {
            auto updates = std::make_unique<Updates>(places);
            updates->tellWhenNew([&](const QString &version) { told << version; });
            return updates;
        };
        {
            const auto off = agent();
            QTest::qWait(150);
            QVERIFY(!QFile::exists(dir.path() + "/ran")); // GitHub is not asked
        }
        Updates(places).setAutomatic(true);
        const auto first = agent();
        QTRY_COMPARE(told, QStringList{"0.1.10"}); // which is newer than 0.1.9
        const auto again = agent();
        QTest::qWait(150);
        QCOMPARE(told.size(), 1);
        QFile ran(dir.path() + "/ran");
        QVERIFY(ran.open(QIODevice::ReadOnly));
        QCOMPARE(ran.readAll(), QByteArray("check\n")); // once a day
    }

    void modelDownloadsAreExplicitAndAtomic() {
        QTemporaryDir dir;
        const auto settings = dir.filePath("settings.json"), models = dir.filePath("models");
        const auto source = QUrl::fromLocalFile(dir.path() + "/");
        SpeechModels files(settings, models, source);
        QCOMPARE(files.catalog().size(), 3);
        QVERIFY(files.selected().isEmpty());
        QVERIFY(!QFile::exists(models));
        files.download("unknown");
        files.choose("Small");
        QVERIFY(files.downloading().isEmpty());
        QVERIFY(!QFile::exists(settings));
        const auto *base = Speech::named("Base");
        QVERIFY(write(dir.filePath(base->file), "incomplete"));
        files.download("Base");
        QCOMPARE(files.downloading(), "Base");
        files.download("Medium");
        QCOMPARE(files.downloading(), "Base");
        files.cancel();
        QVERIFY(files.downloading().isEmpty());
        QVERIFY(QDir(models).isEmpty());
        files.download("Base");
        QTRY_VERIFY(files.downloading().isEmpty());
        QCOMPARE(files.problem(), "invalid");
        QVERIFY(QDir(models).isEmpty());
        files.download("Small");
        QTRY_VERIFY(files.downloading().isEmpty());
        QCOMPARE(files.problem(), "network");
        QVERIFY(QDir(models).isEmpty());

        // Same length as a real download, wrong digest. No partial file
        // becomes selectable and no existing setting is disturbed.
        QFile wrong(dir.filePath(base->file));
        QVERIFY(wrong.open(QFile::WriteOnly) && wrong.resize(base->bytes));
        wrong.close();
        QVERIFY(SettingsFile::write(settings, "language", "tr"));
        files.download("Base");
        QTRY_VERIFY_WITH_TIMEOUT(files.downloading().isEmpty(), 10000);
        QCOMPARE(files.problem(), "invalid");
        QVERIFY(QDir(models).isEmpty());
        QVERIFY(files.installed().isEmpty());
        QCOMPARE(SettingsFile::read(settings)["language"].toString(), "tr");
        const auto installed = QDir(models).filePath(base->file);
        QVERIFY(QFile::link(wrong.fileName(), installed));
        files.refresh();
        QVERIFY(files.installed().isEmpty());
        files.download("Base");
        QCOMPARE(files.problem(), "storage");
        QVERIFY(QFile::remove(installed));
        QVERIFY(wrong.rename(installed));
        files.refresh();
        files.choose("Base");
        QCOMPARE(files.path(), installed);
        QCOMPARE(SpeechModels(settings, models, source).selected(), "Base");
        files.remove("Base");
        QVERIFY(!QFileInfo::exists(installed));
        QVERIFY(files.selected().isEmpty());
        QCOMPARE(SettingsFile::read(settings)["language"].toString(), "tr");
    }

    void transcriptsFollowTheirRecording() {
        QTemporaryDir dir;
        CallStore store(dir.filePath("phone.sqlite"));
        FakeClient client;
        Backend backend(&store, &client);
        SpeechModels models(dir.filePath("settings.json"), dir.path());
        const auto *base = Speech::named("Base");
        QFile weights(dir.filePath(base->file));
        QVERIFY(weights.open(QFile::WriteOnly) && weights.resize(base->bytes));
        weights.close();
        models.refresh();
        const auto first = dir.filePath("first.opus"), second = dir.filePath("second.opus");
        const auto saved = CallRecorder::transcriptPath(first);
        QVERIFY(write(first, "one") && write(second, "two"));
        const auto program = dir.filePath("worker");
        QVERIFY(write(program, R"SH(#!/bin/sh
echo "progress 20"
case "$3" in
  de) exec sleep 30 ;;
  fr) echo '[]' ;;
  it) echo 'not JSON' ;;
  pt) echo '[{"side":"other","language":"pt","start":50,"end":2,"text":"bad"}]' ;;
  es) exit 3 ;;
  ru) exit 4 ;;
  *) test "$4" = "tr" || exit 2
     echo '[{"side":"me","language":"tr","start":200,"end":950,"text":"Merhaba"}]' ;;
esac
)SH"));
        QVERIFY(QFile::setPermissions(program, QFile::ReadOwner | QFile::ExeOwner));
        Transcript text(&backend, &models, program);
        auto awake = std::make_shared<int>(0);
        text.setKeepAwake([&awake] { return awake; });
        text.show(first, 1);
        text.start("auto", "tr");
        QCOMPARE(text.problem(), "model");
        models.choose("Base");
        text.start("auto", "tr");
        QVERIFY(text.running());
        QCOMPARE(awake.use_count(), 2);
        text.show(second, 1);
        QVERIFY(text.busy() && !text.running());
        text.start("de", "tr");
        QTRY_VERIFY(!text.busy());
        QCOMPARE(awake.use_count(), 1);
        QVERIFY(text.entries().isEmpty());
        QVERIFY(!QFileInfo::exists(CallRecorder::transcriptPath(second)));
        text.show(first, 1);
        QCOMPARE(text.entries().size(), 1);
        QCOMPARE(text.entries()[0].toMap()["text"].toString(), "Merhaba");
        models.remove("Base");
        text.show(first, 1);
        QCOMPARE(text.entries().size(), 1);
        QVERIFY(write(first, "a different recording"));
        text.show(first, 1);
        QVERIFY(text.entries().isEmpty());
        text.remove();
        QVERIFY(!QFileInfo::exists(saved) && QFileInfo::exists(first));
        QVERIFY(weights.open(QFile::WriteOnly) && weights.resize(base->bytes));
        weights.close();
        models.refresh();
        models.choose("Base");
        const QMap<QString, QString> errors{{"fr", "empty"}, {"it", "failed"}, {"pt", "failed"},
                                            {"es", "audio"}, {"ru", "model"}};
        for (auto it = errors.begin(); it != errors.end(); ++it) {
            text.start(it.key(), "tr");
            QTRY_VERIFY(!text.busy());
            QCOMPARE(text.problem(), it.value());
            QVERIFY(!QFileInfo::exists(saved));
        }
        text.start("de", "tr");
        QTRY_COMPARE(text.progress(), 20);
        text.cancel();
        QVERIFY(!text.busy() && text.problem().isEmpty());
        text.start("en", "tr");
        QVERIFY(QFile::remove(first)); // deleted by the agent before completion
        QTRY_VERIFY(!text.busy());
        QCOMPARE(text.problem(), "audio");
        QVERIFY(!QFileInfo::exists(saved));
        text.show(second, 1);
        text.start("de", "tr");
        QTRY_COMPARE(text.progress(), 20);
        emit client.callStateChanged(9, "incoming", "incoming", "+12025550101");
        QTRY_VERIFY(!text.busy());
        QCOMPARE(text.problem(), "call");
        QCOMPARE(awake.use_count(), 1);
        text.start("en", "tr");
        QCOMPARE(text.problem(), "call");
        QVERIFY(!text.busy());
    }

    void agentRequestIsBoundToTheRecording() {
        QTemporaryDir dir;
        const auto home = qgetenv("HOME");
        const auto restore = qScopeGuard([&] { qputenv("HOME", home); });
        qputenv("HOME", dir.path().toUtf8());
        const auto folder = dir.filePath(".config/omarchy/defaults");
        QVERIFY(QDir().mkpath(folder) && write(folder + "/agent", "opencode\n"));
        const auto program = dir.filePath("worker");
        QVERIFY(write(program, "#!/bin/sh\nexit 1\n"));
        const auto helper = program + "-agent";
        QVERIFY(write(helper, R"SH(#!/bin/sh
cat > "$HOME/request"
pwd > "$HOME/directory"
exec sleep 30
)SH"));
        for (const auto &p : {program, helper})
            QVERIFY(QFile::setPermissions(p, QFile::ReadOwner | QFile::ExeOwner));
        const auto input = dir.filePath("one.opus");
        QVERIFY(write(input, "one"));
        CallStore store(dir.filePath("phone.sqlite"));
        FakeClient client;
        Backend backend(&store, &client);
        SpeechModels models(dir.filePath("settings.json"), dir.path());
        Transcript text(&backend, &models, program);
        text.show(input, 2);
        QVERIFY(models.selected().isEmpty());
        text.ask("opencode", "Other person", "You", "auto", "auto");
        QTRY_VERIFY(!readCatalog(dir.filePath("request")).isEmpty());
        const auto request = readCatalog(dir.filePath("request"));
        QCOMPARE(request["audio"].toString(), input);
        QVERIFY(!request.contains("entries"));
        QVERIFY(text.asking());
        QFile marker(dir.filePath("directory"));
        QTRY_VERIFY(marker.size() > 1);
        QVERIFY(marker.open(QIODevice::ReadOnly));
        const auto work = QString::fromUtf8(marker.readAll().trimmed());
        QVERIFY(!work.isEmpty() && QDir(work).exists());
        text.dismiss();
        QTRY_VERIFY(!QDir(work).exists());
        QVERIFY(!text.busy() && text.entries().isEmpty());
        QVERIFY(!QFileInfo::exists(CallRecorder::transcriptPath(input)));
        QVERIFY(QFile::remove(dir.filePath("request")));
        QVERIFY(write(input, "replaced"));
        text.ask("opencode", "Other person", "You", "auto", "auto");
        QCOMPARE(text.problem(), "audio");
        QVERIFY(!text.busy() && !QFileInfo::exists(dir.filePath("request")));
    }

    void recordingsFromTheCallToThePlayer() {
        QTemporaryDir dir;
        const auto home = qgetenv("HOME");
        const auto restore = qScopeGuard([&] { qputenv("HOME", home); });
        qputenv("HOME", dir.path().toUtf8());
        const QString defaults = dir.filePath(".config/omarchy/defaults");
        QVERIFY(QDir().mkpath(defaults));
        QVERIFY(write(defaults + "/agent", "codex\n"));
        const auto preview = qEnvironmentVariable("PHONE_CALL_PREVIEWS");
        if (!preview.isEmpty() && QFile::exists(preview + "/colors.toml"))
            QVERIFY(QDir(dir.path()).mkdir("theme") && QFile::copy(preview + "/colors.toml", dir.path() + "/theme/colors.toml"));
        QVERIFY(write(dir.path() + "/language", qEnvironmentVariable("PHONE_CALL_LANGUAGE", "en").toUtf8()));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        const auto done = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
        Theme theme(dir.path());
        // Ada has two recorded calls, one of them in two parts.
        const QString path = makeStore(dir.path(), {{"+12025550101", "outgoing", 12, 760}, {"+12025550102", "incoming", 95, -1},
                                                    {"+12025550103", "incoming", 300, 45}, {"+12025550101", "incoming", 1560, 615},
                                                    {"+12025550104", "outgoing", 4000, 200}});
        addRecordings(path, {{1, 754}, {3, 42}, {4, 200}, {4, 380.5}});
        CallStore store(path);
        QVERIFY(QDir(dir.path()).mkdir("recordings"));
        QVERIFY(write(dir.path() + "/recordings/1-754.opus", "sound"));
        // A player that notes what it is told.
        const QString program = dir.path() + "/player";
        QVERIFY(write(program, "#!/bin/bash\necho \"$1 ${2##*/} $3 $4\" >> \"${0%/*}/told\"\n"
                               "[[ -e $2 ]] || { echo failed; exit 1; }\necho length 754.0\necho at 30.00\n"
                               "while read -r line; do echo \"$line\" >> \"${0%/*}/told\"; [[ $line != \"seek 754.00\" ]] || echo end; done\n"));
        QFile::setPermissions(program, QFile::ReadOwner | QFile::ExeOwner);
        const auto told = [&] {
            QFile file(dir.path() + "/told");
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts) : QStringList();
        };
        // A controlled worker for the user interface. The inference test
        // runs the real helper against a generated stereo Opus file.
        const auto worker = dir.path() + "/phone-transcribe";
        QVERIFY(write(worker, R"SH(#!/bin/sh
test "${1##*/} ${2##*/} $3 $4" = "ggml-small-q5_1.bin 1-754.opus auto auto" || exit 2
echo 'progress 11'
echo '[{"start":650,"end":6230,"side":"other","language":"en","text":"Good morning, thank you for calling. I will see you at the train station tomorrow."},{"start":7400,"end":13750,"side":"me","language":"tr","text":"Merhaba, nasılsın? Yarın sabah saat 9’da İstanbul için yola çıkacağız."},{"start":14600,"end":18160,"side":"other","language":"en","text":"Please remember to bring your ticket and your passport."},{"start":19280,"end":23890,"side":"me","language":"tr","text":"Tamam, çok teşekkür ederim. O zaman yarın görüşürüz."}]'
)SH"));
        QVERIFY(QFile::setPermissions(worker, QFile::ReadOwner | QFile::ExeOwner));
        const QString helper = worker + "-agent";
        QVERIFY(write(helper, R"SH(#!/bin/sh
test "$#" -eq 0 || exit 2
cat > "$HOME/submitted"
echo '[{"start":650,"end":6230,"side":"other","language":"en","text":"Good morning!"}]'
)SH"));
        QVERIFY(QFile::setPermissions(helper, QFile::ReadOwner | QFile::ExeOwner));
        ContactBook book(dir.path() + "/contacts");
        Contact ada, grace;
        ada.name = "Ada Lovelace";
        ada.phones = {{"cell", "+12025550101"}, {"work", "+12025550109"}};
        grace.name = "Grace Hopper";
        grace.phones = {{"cell", "+12025550102"}};
        QVERIFY(book.save("phone", ada) && book.save("phone", grace));
        FakeClient client;
        client.recording = R"({"available":true,"calls":[]})";
        Backend backend(&store, &client);
        backend.setContactBook(&book);
        const QString settings = dir.path() + "/settings.json";
        Recordings recordings(&store, &client, &backend, settings, program);
        recordings.setContactBook(&book);
        recordings.setDownloads(dir.path() + "/Downloads");
        auto awake = std::make_shared<int>(0);
        recordings.setKeepAwake([awake] { return awake; });

        QStringList warnings;
        RingtonePicker ringtones(Ringtones(settings, dir.path() + "/own", dir.path()));
        ringtones.setProgram("/bin/true");
        SimSecurity sim;
        Proximity proximity(dir.path() + "/iio");
        Updates updates({"/none", "/none"});
        QQmlApplicationEngine engine;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("ringtones", &ringtones);
        engine.rootContext()->setContextProperty("recordings", &recordings);
        engine.rootContext()->setContextProperty("sim", &sim);
        engine.rootContext()->setContextProperty("proximity", &proximity);
        engine.rootContext()->setContextProperty("updates", &updates);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        const auto find = [&](const QString &name) { return item(window->contentItem(), name); };
        const auto press = [&](QQuickItem *target) {
            QTRY_VERIFY(target->isVisible() && target->isEnabled() && target->width() > 20 && target->height() > 20);
            QTest::qWait(30); // for the layout around it
            QTest::mouseClick(window, Qt::LeftButton, {}, target->mapToScene(target->boundingRect().center()).toPoint());
        };
        const auto tap = [&](const QString &name) {
            QTRY_VERIFY2(find(name), qPrintable(name));
            press(find(name));
        };
        // A popup is not among the window's items. Its content is.
        const auto choose = [&](const char *popup, const QString &button) {
            auto *asked = window->findChild<QObject *>(popup);
            QTRY_VERIFY(asked && asked->property("opened").toBool());
            press(item(asked->property("contentItem").value<QQuickItem *>(), button));
            QTRY_VERIFY(!asked->property("visible").toBool());
        };
        const auto shot = [&](const QString &name) {
            if (!preview.isEmpty()) {
                QTest::qWait(250);
                QVERIFY(window->grabWindow().save(preview + "/" + name + ".png"));
            }
        };

        // The settings: nothing is on before the notice has been read.
        tap("settingsTab");
        shot("settings");
        tap("transcriptRow");
        QTRY_VERIFY(find("speechModel-Small"));
        QVERIFY(recordings.models()->selected().isEmpty());
        QVERIFY(recordings.models()->downloading().isEmpty());
        shot("models");
        // A side-loaded model becomes selectable after refresh. The real
        // helper also checks the complete file digest before using it.
        QVERIFY(QDir(dir.path()).mkdir("models"));
        QFile model(dir.path() + "/models/ggml-small-q5_1.bin");
        QVERIFY(model.open(QFile::WriteOnly));
        QVERIFY(model.resize(Speech::named("Small")->bytes));
        model.close();
        recordings.models()->refresh();
        tap("speechModel-Small");
        QCOMPARE(recordings.models()->selected(), "Small");
        shot("selected-model");
        QTest::keyClick(window, Qt::Key_Escape);
        tap("recordingRow");
        tap("record-only");
        QTRY_VERIFY(window->findChild<QObject *>("recordingNotice")->property("opened").toBool());
        shot("notice");
        choose("recordingNotice", "askCancel");
        QCOMPARE(recordings.automatic(), QString("off"));
        tap("record-only");
        choose("recordingNotice", "askAccept");
        QCOMPARE(recordings.automatic(), QString("only"));
        tap("recordingPeople");
        tap("person-Ada Lovelace");
        tap("unknownPeople");
        QCOMPARE(recordings.chosen(), QStringList{"phone/" + ada.uid});
        shot("people");
        // Letters typed here search. They are not shortcuts.
        tap("peopleSearch");
        QTest::keyClick(window, Qt::Key_Q);
        QTRY_COMPARE(find("people")->property("count").toInt(), 0);
        QTest::keyClick(window, Qt::Key_Backspace);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(find("recordingPeople") && find("recordingPeople")->isVisible());
        shot("rules");
        tap("record-except");
        QTRY_COMPARE(recordings.chosenCount(), 0); // a list of its own
        const auto rules = RecordingRules::load(settings);
        QVERIFY(rules.noticed && rules.mode == RecordingRules::Except && rules.only.unknown && !rules.except.unknown);
        QCOMPARE(rules.only.keys, QStringList{"phone/" + ada.uid});

        // The log. A recorded call has a button, and the row still calls.
        tap("recentsTab");
        QTRY_VERIFY(find("openRecordings") && find("openRecordings")->isVisible());
        shot("recents");
        tap("onlyRecordings");
        QTRY_COMPARE(find("recordings")->property("count").toInt(), 4);
        shot("recordings");
        tap("allCalls");
        QTRY_VERIFY(find("recents")->isVisible());
        tap("openRecordings");
        QVERIFY(client.dialled.isEmpty());

        // The one recording of that call opens at once, and stays quiet.
        QTRY_VERIFY(find("recordingName")->isVisible());
        QCOMPARE(find("recordingName")->property("text").toString(), QString("Ada Lovelace"));
        QVERIFY(!recordings.playing() && told().isEmpty());
        tap("playRecording");
        QTRY_COMPARE(recordings.position(), 30.);
        QCOMPARE(told(), QStringList{"play 1-754.opus 0.00 1"});
        QCOMPARE(awake.use_count(), 3);
        tap("recordingSpeed");
        tap("forward10");
        QTRY_COMPARE(told().mid(1), QStringList({"speed 1.5", "seek 40.00"}));
        shot("player");
        QTest::keyClick(window, Qt::Key_Space);
        QVERIFY(!recordings.playing());
        QCOMPARE(awake.use_count(), 2);
        QTest::keyClick(window, Qt::Key_Right);
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(told().last(), QString("play 1-754.opus 50.00 1.5"));
        recordings.seek(9999);
        QTRY_VERIFY(!recordings.playing()); // over
        QCOMPARE(recordings.position(), 754.);
        tap("copyRecording");
        const auto copies = QDir(dir.path() + "/Downloads").entryList(QDir::Files);
        QCOMPARE(copies.size(), 1);
        QVERIFY2(copies[0].startsWith("Ada Lovelace 20") && copies[0].endsWith(".opus"), qPrintable(copies[0]));
        shot("copied");

        tap("openTranscript");
        QTRY_VERIFY(find("transcribe"));
        QVERIFY(!recordings.transcript()->busy());
        shot("transcribe");
        auto *choices = find("myLanguageChoice");
        QVERIFY(choices);
        QCOMPARE(choices->property("count").toInt(), translator.languages().size() + 1);
        int languageIndex = 1;
        for (const QVariant &language : translator.languages()) {
            choices->setProperty("currentIndex", languageIndex++);
            QCOMPARE(find("myLanguage")->property("code").toString(),
                     language.toMap()["code"].toString().section('-', 0, 0));
        }
        choices->setProperty("currentIndex", 0);
        tap("chooseSpeechModel");
        QTRY_VERIFY(find("speechModel-Small"));
        QTest::keyClick(window, Qt::Key_Escape);
        tap("transcribe");
        QTRY_VERIFY(!recordings.transcript()->busy());
        QCOMPARE(recordings.transcript()->problem(), "");
        QCOMPARE(recordings.transcript()->entries().size(), 4);
        QCOMPARE(recordings.transcript()->model(), "Small");
        const auto cache = CallRecorder::transcriptPath(dir.path() + "/recordings/1-754.opus");
        QVERIFY(QFileInfo::exists(cache));
        QCOMPARE(QFile::permissions(cache) & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions{});
        QTRY_VERIFY(find("transcriptLine-1"));
        shot("transcript");
        const auto submitted = dir.filePath("submitted");
        QVERIFY(!QFileInfo::exists(submitted));
        tap("reviewTranscript");
        shot("consent");
        choose("confirmAgent", "askCancel");
        QVERIFY(!QFileInfo::exists(submitted));
        // A default change between the popup and confirmation requires fresh consent.
        tap("reviewTranscript");
        QVERIFY(write(defaults + "/agent", "claude\n"));
        choose("confirmAgent", "askAccept");
        QCOMPARE(recordings.transcript()->problem(), "agent");
        QVERIFY(!QFileInfo::exists(submitted));
        tap("reviewTranscript");
        choose("confirmAgent", "askAccept");
        QTRY_COMPARE(recordings.transcript()->replyFrom(), QString("claude"));
        QCOMPARE(recordings.transcript()->entries().size(), 1);
        const auto sent = readCatalog(submitted);
        QCOMPARE(sent["speakers"].toObject()["other"].toString(), ada.name);
        QCOMPARE(sent["speakers"].toObject()["me"].toString(), translator.translate("TranscriptPage", "You"));
        QVERIFY(!sent.contains("audio") && !sent.contains("peer"));
        QCOMPARE(sent["entries"].toArray().size(), 4);
        QCOMPARE(readCatalog(cache)["entries"].toArray().size(), 4);
        shot("agent-reply");
        tap("reviewTranscript");
        QCOMPARE(recordings.transcript()->entries().size(), 4);
        QVERIFY(recordings.transcript()->replyFrom().isEmpty());
        tap("transcriptLine-1");
        QTRY_COMPARE(told().last(), QString("play 1-754.opus 7.40 1.5"));
        tap("playTranscript");
        QTRY_VERIFY(!recordings.playing());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!find("transcriptPage"));
        recordings.back();
        tap("openRecordings");
        QCOMPARE(recordings.transcript()->entries().size(), 4);
        tap("openTranscript");
        tap("deleteTranscript");
        choose("confirmDeleteTranscript", "askCancel");
        QVERIFY(QFileInfo::exists(cache));
        tap("deleteTranscript");
        choose("confirmDeleteTranscript", "askAccept");
        QVERIFY(!QFileInfo::exists(cache));
        QVERIFY(recordings.transcript()->entries().isEmpty());
        tap("askAgent");
        choose("confirmAgent", "askAccept");
        QTRY_COMPARE(recordings.transcript()->replyFrom(), QString("claude"));
        QVERIFY(!QFileInfo::exists(cache));
        tap("reviewTranscript");
        QVERIFY(recordings.transcript()->entries().isEmpty());
        tap("chooseSpeechModel");
        tap("removeModel-Small");
        choose("confirmRemoveModel", "askAccept");
        QVERIFY(!model.exists());
        QVERIFY(recordings.models()->selected().isEmpty());
        QTest::keyClick(window, Qt::Key_Escape);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(find("playRecording")->isVisible());

        // A call ends the playing.
        tap("playRecording");
        QVERIFY(recordings.playing());
        emit client.callStateChanged(9, "outgoing", "dialing", "+12025550101");
        QTRY_VERIFY(!recordings.playing());
        // It can be recorded before it is answered.
        tap("recordToggle");
        QCOMPARE(client.asked, QList<int>{9});
        QVERIFY(!find("muteToggle")->isVisible());
        emit client.recordingChanged(R"({"available":true,"calls":[{"id":9,"state":"armed","seconds":0}]})");
        QTRY_VERIFY(find("recordingStatus")->isVisible());
        shot("armed");
        emit client.callStateChanged(9, "outgoing", "active", "+12025550101");
        client.setVoice({9});
        emit client.recordingChanged(R"({"available":true,"calls":[{"id":9,"state":"recording","seconds":83}]})");
        shot("recording");
        QTest::keyClick(window, Qt::Key_R);
        QCOMPARE(client.asked, QList<int>({9, -9}));
        emit client.callStateChanged(9, "outgoing", "ended", "+12025550101");
        QTRY_VERIFY_WITH_TIMEOUT(!backend.inCall(), 4000);
        // A call that comes in is answered first.
        emit client.callStateChanged(10, "incoming", "incoming", "+12025550101");
        QTRY_VERIFY(find("answerButton")->isVisible());
        QVERIFY(!find("recordToggle")->isVisible());
        shot("incoming");
        // With automatic recording off, Record is there once it is answered.
        emit client.callStateChanged(10, "incoming", "active", "+12025550101");
        client.setVoice({10});
        emit client.recordingChanged(R"({"available":true,"calls":[]})");
        QTRY_VERIFY(find("recordToggle")->isVisible() && find("muteToggle")->isEnabled());
        QVERIFY(!find("recordingStatus")->isVisible());
        shot("answered");
        tap("recordToggle");
        QCOMPARE(client.asked.last(), 10);
        emit client.recordingChanged(R"({"available":true,"calls":[{"id":10,"state":"recording","seconds":4}]})");
        QTRY_VERIFY(find("recordingStatus")->isVisible());
        shot("answered-recording");
        emit client.callStateChanged(10, "incoming", "ended", "+12025550101");
        QTRY_VERIFY_WITH_TIMEOUT(!backend.inCall(), 4000);

        // Deleting asks first. The agent deletes, and its signal ends the page.
        QCOMPARE(recordings.view(), QString("player"));
        tap("deleteRecording");
        shot("delete");
        choose("confirmDelete", "askCancel");
        QVERIFY(client.deleted.isEmpty());
        client.deleteOk = false;
        tap("deleteRecording");
        choose("confirmDelete", "askAccept");
        QCOMPARE(client.deleted, QList<qlonglong>{1});
        QVERIFY(recordings.failed());
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "agent");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery(db).exec("DELETE FROM recordings WHERE id = 1");
        }
        QSqlDatabase::removeDatabase("agent");
        emit client.recordingsChanged();
        QTRY_VERIFY(!find("recordingView")->isVisible());
        QCOMPARE(row(backend.recents(), 0)["recorded"].toInt(), 0);

        // From the person: both parts of the other call, and back again.
        tap("contactsTab");
        tap("openContact0");
        tap("contactRecordings");
        QTRY_COMPARE(find("personRecordings")->property("count").toInt(), 2);
        shot("person");
        const auto parts = qobject_cast<RowsModel *>(recordings.listed());
        recordings.open(parts->get(0)["recordingId"].toDouble());
        // Its file is gone.
        tap("playRecording");
        QTRY_VERIFY(recordings.failed() && !recordings.playing());
        QTest::keyClick(window, Qt::Key_Escape);
        QCOMPARE(recordings.view(), QString("list"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(find("contactRecordings")->isVisible());
        QCOMPARE(recordings.view(), QString());
        // Contacts asks for a person by the numbers. One without any does nothing.
        recordings.showNumbers({"+12025550102"});
        QCOMPARE(recordings.view(), QString());
        recordings.showNumbers({"+12025550109", "+1 202 555 0101"});
        QCOMPARE(recordings.view(), QString("list"));
        tap("recentsTab");
        QTRY_COMPARE(recordings.view(), QString());
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void ringtonesAreChosenAndRemembered() {
        QTemporaryDir dir;
        const Ringtones tones(dir.path() + "/config/settings.json", dir.path() + "/own", dir.path());
        // Plays until stopped, but refuses a file that says so.
        const QString program = dir.path() + "/player";
        QVERIFY(write(program, "#!/bin/sh\ngrep -q bad \"$1\" && exit 1\nexec sleep 20\n"));
        QFile::setPermissions(program, QFile::ReadOwner | QFile::ExeOwner);
        RingtonePicker picker(tones);
        picker.setProgram(program);
        QCOMPARE(picker.current(), QString("classic"));
        QCOMPARE(picker.tones().size(), 11);

        // A tap chooses and plays, a second one stops.
        picker.choose("aurora");
        QCOMPARE(picker.playing(), QString("aurora"));
        QCOMPARE(tones.current(), QString("aurora"));
        picker.choose("aurora");
        QCOMPARE(picker.playing(), QString());
        QCOMPARE(RingtonePicker(tones).currentName(), QString("Aurora"));
        // Other settings in the file stay.
        QVERIFY(write(dir.path() + "/config/settings.json", R"({"other":1,"ringtone":"aurora"})"));
        picker.choose("tiles");
        QCOMPARE(readCatalog(dir.path() + "/config/settings.json"), (QJsonObject{{"other", 1}, {"ringtone", "tiles"}}));

        // An added file is copied, chosen and played, also if its name is taken.
        QVERIFY(write(dir.path() + "/My Song.mp3", "good"));
        picker.add(dir.path() + "/My Song.mp3");
        QCOMPARE(picker.current(), QString("own:My Song.mp3"));
        QCOMPARE(picker.playing(), picker.current());
        QCOMPARE(picker.currentName(), QString("My Song"));
        QVERIFY(QFile::remove(dir.path() + "/My Song.mp3"));
        QVERIFY(QFile::exists(tones.file(picker.current())));
        QVERIFY(write(dir.path() + "/My Song.mp3", "good too"));
        picker.add(dir.path() + "/My Song.mp3");
        QCOMPARE(picker.current(), QString("own:My Song 2.mp3"));
        QCOMPARE(picker.tones().size(), 13);

        // One that does not play is not kept, and the choice stays.
        QVERIFY(write(dir.path() + "/noise.mp3", "bad"));
        picker.add(dir.path() + "/noise.mp3");
        QTRY_COMPARE(picker.error(), QString("This sound can't be played."));
        QCOMPARE(picker.current(), QString("own:My Song 2.mp3"));
        QCOMPARE(picker.tones().size(), 13);
        // Nor anything that is no sound file.
        picker.add(dir.path() + "/player");
        QCOMPARE(picker.error(), QString("This is not a sound file that can ring."));
        picker.add(dir.path() + "/nowhere.mp3");
        QCOMPARE(picker.error(), QString("This file can't be read."));

        // Without the chosen file the standard tone rings.
        picker.remove("own:My Song 2.mp3");
        QCOMPARE(picker.current(), QString("classic"));
        QCOMPARE(tones.current(), QString("classic"));
        QVERIFY(picker.error().isEmpty());
        // No id leads out of the directory.
        QVERIFY(tones.file("own:../config/settings.json").isEmpty());
        QVERIFY(!tones.remove("own:../config/settings.json"));
        QVERIFY(!tones.setCurrent("own:../config/settings.json"));
    }

    void soundsOnThePhoneAreFound() {
        QTemporaryDir dir;
        const QString home = dir.path() + "/home", music = home + "/Music", disk = dir.path() + "/disk";
        QVERIFY(QDir().mkpath(music + "/Album/One") && QDir().mkpath(home + "/.cache") && QDir().mkpath(disk));
        QVERIFY(QDir().mkpath(home + "/projects") && QDir().mkpath(music + "/.hidden"));
        const QStringList files{home + "/a.mp3", music + "/Album/One/b.OGG", disk + "/c.flac"};
        for (int i = 0; i < files.size(); ++i) {
            QVERIFY(write(files[i], "x"));
            QFile file(files[i]);
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(QDateTime::currentDateTime().addSecs(-60 * i), QFileDevice::FileModificationTime));
        }
        // Not a sound, hidden, or in a place where nobody keeps music.
        for (const QString &other : {home + "/notes.txt", home + "/.cache/d.mp3", music + "/.hidden/e.mp3", home + "/projects/f.wav"})
            QVERIFY(write(other, "x"));
        QStringList found, folders;
        for (const auto &sound : Ringtones::soundsIn(home, {music, home, disk, dir.path() + "/none"})) {
            found << sound.path;
            folders << sound.folder;
        }
        QCOMPARE(found, files);
        QCOMPARE(folders, QStringList({".", "Music/Album/One", "../disk"}));
    }

    void simPinIsSentOnce() {
        QTemporaryDir dir;
        const QString status = dir.path() + "/status.json";
        QVERIFY(write(status, simStatus("pin", true)));
        SimService service(dir.path() + "/control.sock");
        SimSecurity sim(service.fullServerName(), status);
        const auto type = [&](const char *digits) {
            for (const char *d = digits; *d; ++d)
                sim.press(QString(QLatin1Char(*d)));
        };
        QVERIFY(!sim.available());

        // A locked card goes straight to its code. Leading zeros stay.
        service.answers = {simReply("pin", 3), "ok {\"accepted\":true,\"pending\":true}\n"};
        sim.open();
        QTRY_COMPARE(sim.phase(), QString("entry"));
        QCOMPARE(sim.attempts(), 3);
        type("001");
        QVERIFY(!sim.complete());
        sim.proceed();
        QCOMPARE(service.lines, QStringList{"sim pin unlock"});
        type("78x9");
        sim.erase();
        QCOMPARE(sim.digits(), 5);
        sim.proceed();
        sim.proceed();
        QCOMPARE(sim.digits(), 0);
        QTRY_COMPARE(sim.result(), QString("pending"));
        QCOMPARE(service.lines, QStringList({"sim pin unlock", "sim pin unlock " + Token + " 00178"}));

        // Changing it asks for the old one and twice for the new one.
        QVERIFY(write(status, simStatus("ready", true)));
        QTRY_COMPARE(sim.lock(), QString("ready"));
        service.lines.clear();
        sim.cancel();
        sim.begin("enable"); // it is on already
        QCOMPARE(sim.phase(), QString("menu"));
        service.answers = {simReply("ready", 3), "ok {\"accepted\":true,\"pending\":false}\n"};
        sim.begin("change");
        QTRY_COMPARE(sim.phase(), QString("entry"));
        QCOMPARE(sim.field(), QString("current"));
        type("1234");
        sim.proceed();
        QCOMPARE(sim.field(), QString("new"));
        type("5678");
        sim.proceed();
        QCOMPARE(sim.field(), QString("repeat"));
        type("5678");
        sim.proceed();
        QTRY_COMPARE(sim.result(), QString("done"));
        QCOMPARE(service.lines.value(1), "sim pin change " + Token + " 1234 5678 5678");

        // Two different new ones: nothing is sent.
        service.lines.clear();
        service.answers = {simReply("ready", 3)};
        sim.cancel();
        sim.begin("change");
        QTRY_COMPARE(sim.phase(), QString("entry"));
        for (const char *digits : {"1234", "5678", "5679"}) {
            type(digits);
            sim.proceed();
        }
        QCOMPARE(sim.result(), QString("mismatch"));
        QCOMPARE(service.lines.size(), 1);
    }

    void simPinStopsWhenInDoubt() {
        QTemporaryDir dir;
        const QString status = dir.path() + "/status.json";
        QVERIFY(write(status, simStatus("puk", true)));
        SimService service(dir.path() + "/control.sock");
        SimSecurity sim(service.fullServerName(), status);
        const auto type = [&](const char *digits) {
            for (const char *d = digits; *d; ++d)
                sim.press(QString(QLatin1Char(*d)));
        };
        // A PUK has eight digits.
        service.answers = {simReply("puk", 10)};
        sim.open();
        QTRY_COMPARE(sim.phase(), QString("entry"));
        QCOMPARE(sim.field(), QString("puk"));
        type("1234567");
        QVERIFY(!sim.complete());
        type("8");
        QVERIFY(sim.complete());

        // Another state of the card ends an entry.
        QVERIFY(write(status, simStatus("absent", true)));
        QTRY_COMPARE(sim.result(), QString("stale"));
        QCOMPARE(sim.digits(), 0);
        sim.proceed();
        QCOMPARE(service.lines.size(), 1);

        // So does a call, and none can start during one.
        QVERIFY(write(status, simStatus("ready", false)));
        QTRY_VERIFY(sim.available());
        service.answers = {simReply("ready", 3)};
        sim.cancel();
        sim.begin("enable");
        QTRY_COMPARE(sim.phase(), QString("entry"));
        type("1234");
        QVERIFY(write(status, simStatus("ready", false).replace("idle", "active")));
        sim.proceed(); // reads the state once more
        QCOMPARE(sim.result(), QString("stale"));
        sim.cancel();
        sim.begin("enable");
        QCOMPARE(sim.phase(), QString("menu"));
        QCOMPARE(service.lines.size(), 2);

        // A bad first answer costs no attempt. A lost second one is not
        // repeated, because the code may have counted.
        QVERIFY(write(status, simStatus("ready", false)));
        QTRY_VERIFY(sim.ready());
        for (const QByteArray &answer : {QByteArray("err busy\n"), QByteArray(), simReply("pin", 3), simReply("ready", 0)}) {
            service.answers = {answer};
            sim.begin("enable");
            QTRY_COMPARE(sim.result(), QString("failed"));
            sim.cancel();
        }
        service.lines.clear();
        service.answers = {simReply("ready", 2), QByteArray()};
        sim.begin("enable");
        QTRY_COMPARE(sim.phase(), QString("entry"));
        type("1234");
        sim.proceed();
        QTRY_COMPARE(sim.result(), QString("uncertain"));
        QCOMPARE(service.lines.size(), 2);

        // Leaving the page forgets the digits and hangs up.
        service.answers = {simReply("ready", 2)};
        sim.cancel();
        sim.begin("enable");
        QTRY_COMPARE(sim.phase(), QString("entry"));
        type("12");
        sim.setWatching(false);
        QCOMPARE(sim.phase(), QString("menu"));
        QCOMPARE(sim.digits(), 0);
    }

    void settingsHoldTheRingtoneAndTheSim() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        CallStore store(dir.path() + "/none.sqlite");
        FakeClient client;
        Backend backend(&store, &client);
        const QString status = dir.path() + "/status.json";
        QVERIFY(write(status, simStatus("ready", false)));
        SimService service(dir.path() + "/control.sock");
        SimSecurity sim(service.fullServerName(), status);
        QVERIFY(write(dir.path() + "/Song.mp3", "sound"));
        const QString program = dir.path() + "/player";
        QVERIFY(write(program, "#!/bin/sh\nexec sleep 20\n"));
        QFile::setPermissions(program, QFile::ReadOwner | QFile::ExeOwner);
        RingtonePicker ringtones(Ringtones(dir.path() + "/settings.json", dir.path() + "/own", dir.path()));
        ringtones.setProgram(program);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("ringtones", &ringtones);
        Recordings recordings(&store, &client, &backend, dir.path() + "/settings.json", "/bin/true");
        engine.rootContext()->setContextProperty("recordings", &recordings);
        engine.rootContext()->setContextProperty("sim", &sim);
        Proximity proximity(dir.path() + "/iio");
        engine.rootContext()->setContextProperty("proximity", &proximity);
        Updates updates({"/none", "/none"});
        engine.rootContext()->setContextProperty("updates", &updates);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        const auto find = [&](const char *name) { return item(window->contentItem(), name); };
        const auto tap = [&](const char *name) {
            auto *target = find(name);
            QVERIFY2(target && target->isVisible(), name);
            QTest::mouseClick(window, Qt::LeftButton, {}, target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint());
        };

        // Nobody looks, so nobody follows the card.
        QVERIFY(!sim.watching());
        tap("settingsTab");
        QTRY_VERIFY(find("ringtoneRow")->isVisible());
        QVERIFY(sim.watching());
        QCOMPARE(find("ringtoneRow")->property("detail").toString(), QString("Classic"));
        QCOMPARE(find("simRow")->property("detail").toString(), QString("PIN protection is off"));

        // Choosing a tone, deleting one, and the way back.
        QList<Ringtones::Sound> found;
        ringtones.setSearch([&] { return found; });
        tap("ringtoneRow");
        QTRY_VERIFY(find("addRingtone"));
        QTRY_VERIFY(find("addRingtone")->width() > 200);
        tap("addRingtone");
        QTRY_VERIFY(find("noSounds") && find("noSounds")->isVisible());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(find("addRingtone"));
        found = {{dir.path() + "/Song.mp3", "Song", "Music"}};
        QTRY_VERIFY(find("addRingtone")->width() > 200);
        tap("addRingtone");
        QTRY_VERIFY(find("sound-0"));
        QTRY_VERIFY(find("sound-0")->width() > 200);
        tap("sound-0");
        QTRY_VERIFY(find("ringtoneList"));
        QCOMPARE(ringtones.current(), QString("own:Song.mp3"));
        QCOMPARE(ringtones.playing(), QString("own:Song.mp3"));
        QTRY_VERIFY(find("tone-prompt"));
        // The new file is on top, and the list shows it.
        QTRY_VERIFY(find("tone-own:Song.mp3")->mapToItem(find("ringtoneList"), QPointF()).y() >= 0);
        tap("tone-prompt");
        QCOMPARE(ringtones.current(), QString("prompt"));
        QCOMPARE(ringtones.playing(), QString("prompt"));
        tap("removeRingtone");
        QTRY_VERIFY(!find("tone-own:Song.mp3"));
        QCOMPARE(ringtones.current(), QString("prompt"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(find("ringtoneRow")->isVisible());
        QCOMPARE(ringtones.playing(), QString());
        QCOMPARE(find("ringtoneRow")->property("detail").toString(), QString("Prompt"));

        // The PIN, on the screen and on a keyboard. Neither reaches the keypad.
        service.answers = {simReply("ready", 3), "ok {\"accepted\":true,\"pending\":false}\n"};
        tap("simRow");
        QTRY_VERIFY(find("sim-enable"));
        QVERIFY(!find("sim-change"));
        QTRY_VERIFY(find("sim-enable")->width() > 200);
        tap("sim-enable");
        QTRY_VERIFY(find("simKey-1")->isVisible());
        QCOMPARE(find("simMessage")->property("text").toString(), QString("Attempts remaining 3"));
        // All of it fits the smallest window.
        window->resize(320, 480);
        QTRY_VERIFY(find("simKey-next")->mapToScene(QPointF(0, find("simKey-next")->height())).y() <= find("settingsTab")->mapToScene({}).y());
        tap("simKey-0");
        tap("simKey-4");
        QTest::keyClick(window, '2');
        QTest::keyClick(window, '1');
        QCOMPARE(find("simDots")->property("text").toString(), QString("●●●●"));
        QCOMPARE(backend.entry(), QString());
        tap("simKey-next");
        QTRY_COMPARE(find("simMessage")->property("text").toString(), QString("SIM security updated"));
        QCOMPARE(service.lines.value(1), "sim pin enable " + Token + " 0421");

        // A call covers the page and ends what it was doing.
        service.answers = {simReply("ready", 3)};
        sim.cancel();
        sim.begin("enable");
        QTRY_COMPARE(sim.phase(), QString("entry"));
        sim.press("1");
        emit client.callStateChanged(7, "incoming", "incoming", "+905555550104");
        QTRY_VERIFY(find("callScreen")->isVisible());
        QCOMPARE(sim.digits(), 0);
        QVERIFY(!sim.watching());
        emit client.callStateChanged(7, "incoming", "ended", "+905555550104");
        QTRY_VERIFY_WITH_TIMEOUT(!find("callScreen")->isVisible(), 8000);

        // The notice of a locked card leads here from any page.
        tap("recentsTab");
        QVERIFY(write(status, simStatus("pin", true)));
        service.answers = {simReply("pin", 1)};
        sim.request();
        QTRY_VERIFY(find("simKey-1") && find("simKey-1")->isVisible());
        QCOMPARE(sim.action(), QString("unlock"));
        tap("settingsTab");
        QTRY_VERIFY(find("simRow")->isVisible());
        QCOMPARE(find("simRow")->property("detail").toString(), QString("SIM PIN required"));

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        CallStore store(makeStore(dir.path(), {{"+905555550101", "incoming", 30, -1}}));
        FakeClient client;
        Backend backend(&store, &client);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        RingtonePicker ringtones(Ringtones(dir.path() + "/settings.json", dir.path() + "/own", dir.path()));
        ringtones.setProgram("/bin/true");
        SimSecurity sim;
        engine.rootContext()->setContextProperty("ringtones", &ringtones);
        Recordings recordings(&store, &client, &backend, dir.path() + "/settings.json", "/bin/true");
        engine.rootContext()->setContextProperty("recordings", &recordings);
        engine.rootContext()->setContextProperty("sim", &sim);
        Proximity proximity(dir.path() + "/iio");
        engine.rootContext()->setContextProperty("proximity", &proximity);
        Updates updates({"/none", "/none"});
        engine.rootContext()->setContextProperty("updates", &updates);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Typed digits land on the keypad; Enter calls.
        auto *entry = item(window->contentItem(), "entry");
        QVERIFY(entry);
        for (const char c : QByteArray("05555550102"))
            QTest::keyClick(window, c);
        QCOMPARE(entry->property("text").toString(), QString("05555550102"));
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(backend.entry(), QString("0555555010"));
        QTest::keyClick(window, '3');
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(client.dialled, QStringList{"+905555550103"});

        // A key on the screen types too.
        auto *five = item(window->contentItem(), "key5");
        QVERIFY(five);
        QTest::mouseClick(window, Qt::LeftButton, {}, five->mapToScene(QPointF(five->width() / 2, five->height() / 2)).toPoint());
        QCOMPARE(backend.entry(), QString("5"));
        QTest::keyClick(window, Qt::Key_Escape);
        QCOMPARE(backend.entry(), QString());

        // Tab goes on to the settings, and round to the log.
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(item(window->contentItem(), "settingsPage")->isVisible());
        QTest::keyClick(window, Qt::Key_Tab);
        auto *recents = item(window->contentItem(), "recents");
        QVERIFY(recents);
        QTRY_VERIFY(recents->isVisible());
        QCOMPARE(recents->property("count").toInt(), 1);
        QTRY_VERIFY(recents->property("currentItem").value<QQuickItem *>());
        const auto *recent = recents->property("currentItem").value<QQuickItem *>();
        QTRY_VERIFY(recent->width() > 200 && recent->height() > 50);
        const QPoint rowCenter = recent->mapToScene(QPointF(recent->width()/4, recent->height()/2)).toPoint();
        QVERIFY(rowCenter.y() > 72 && rowCenter.y() < 160);

        // An incoming call covers everything; Enter answers.
        auto *screen = item(window->contentItem(), "callScreen");
        QVERIFY(screen);
        QVERIFY(!screen->isVisible());
        emit client.callStateChanged(7, "incoming", "incoming", "+905555550104");
        QTRY_VERIFY(screen->isVisible());
        QVERIFY(item(window->contentItem(), "answerButton")->isVisible());
        auto *audio = item(window->contentItem(), "audioStatus");
        QVERIFY(audio && !audio->isVisible());
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(client.answers, 1);
        emit client.callStateChanged(7, "incoming", "active", "+905555550104");
        QTRY_VERIFY(!item(window->contentItem(), "answerButton")->isVisible());
        // A touch over a recent call must never dial through the call screen.
        QVERIFY(!recents->isEnabled());
        QTRY_VERIFY(audio->isVisible());
        QTRY_VERIFY(item(window->contentItem(), "keypadToggle")->mapToScene({}).y() > 300);
        QTest::mouseClick(window, Qt::LeftButton, {}, rowCenter);
        QCOMPARE(client.dialled.size(), 1);
        QTRY_VERIFY(audio->isVisible());
        QCOMPARE(audio->property("text").toString(), QString("Connecting audio…"));
        client.setVoice({7});
        QTRY_COMPARE(audio->property("text").toString(), QString("Earpiece"));
        client.setVoice({});
        QTRY_COMPARE(audio->property("text").toString(), QString("Connecting audio…"));
        // Digits are tones now, and the typed number is untouched.
        QTest::keyClick(window, '1');
        QCOMPARE(client.tones, QStringList{"1"});
        QCOMPARE(backend.entry(), QString());
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(client.hangUps, 1);
        QCOMPARE(client.hungUp, backend.callId());

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(PhoneTests)
#include "phone_tests.moc"
