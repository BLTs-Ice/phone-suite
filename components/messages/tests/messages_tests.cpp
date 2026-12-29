#include <QDir>
#include <QFile>
#include <QImage>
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
#include <QTemporaryDir>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QtTest>

#include "appservice.h"
#include "backend.h"
#include "contactbook.h"
#include "messagestore.h"
#include "phoneclient.h"
#include "smscounter.h"
#include "theme.h"
#include "translator.h"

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
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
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

// The phone agent, as the tests need it: it records what the app asks.
class FakeClient : public PhoneClient {
public:
    bool available() const override { return up; }
    void sendSms(const QString &number, const QString &text, Done done) override {
        sent << qMakePair(number, text);
        done(sendOk, sendOk ? QString() : QStringLiteral("No network"));
    }
    void retrySms(qlonglong id, Done done) override {
        retried << id;
        done(true, {});
    }
    void markRead(const QString &peer) override { read << peer; }
    void dial(const QString &, Done done) override { done(true, {}); }
    void answer(Done done) override { done(true, {}); }
    void hangUp(Done done) override { done(true, {}); }
    void sendDtmf(const QString &, Done done) override { done(true, {}); }
    void calls(std::function<void(const QString &)> done) override { done(QStringLiteral("[]")); }
    void setUp(bool value) {
        up = value;
        emit availableChanged();
    }
    bool up = true;
    bool sendOk = true;
    QList<QPair<QString, QString>> sent;
    QList<qlonglong> retried;
    QStringList read;
};

// QTest::keyClicks takes a widget; a QML window gets its keys one by one.
void typeText(QWindow *window, const QString &text) {
    for (const QChar c : text)
        QTest::keyClick(window, c.toLatin1());
}

const qint64 Minute = 60 * 1000;

// A store as the phone agent makes it (phone/src/store.cpp), with rows of
// peer, direction, body, minutes ago, status and read.
struct Row {
    QString peer, direction, body;
    int minutesAgo;
    QString status;
    bool read;
};

bool addRows(const QString &path, const QList<Row> &rows) {
    bool ok = true;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "fixture");
        db.setDatabaseName(path);
        ok = db.open();
        QSqlQuery query(db);
        ok = ok && query.exec("CREATE TABLE IF NOT EXISTS messages (id INTEGER PRIMARY KEY, record TEXT UNIQUE,"
                              " peer TEXT NOT NULL, direction TEXT NOT NULL, body TEXT NOT NULL, time INTEGER NOT NULL,"
                              " status TEXT NOT NULL, read INTEGER NOT NULL DEFAULT 0)");
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (const Row &row : rows) {
            query.prepare("INSERT INTO messages (peer, direction, body, time, status, read) VALUES (?, ?, ?, ?, ?, ?)");
            for (const QVariant &value : QVariantList{row.peer, row.direction, row.body, now - row.minutesAgo * Minute,
                                                      row.status, row.read ? 1 : 0})
                query.addBindValue(value);
            ok = ok && query.exec();
        }
        db.close();
    }
    QSqlDatabase::removeDatabase("fixture");
    return ok;
}

const QList<Row> Conversations = {
    {"+15550142", "in", "Are we still on for ten?", 300, "received", true},
    {"+15550142", "out", "Yes, at the office.", 290, "delivered", true},
    {"+15550142", "in", "See you there.", 20, "received", false},
    {"+15550142", "in", "Bring the photos.", 19, "received", false},
    {"Parcel", "in", "Your parcel is out for delivery.", 60, "received", true},
    {"+905321234567", "out", "Can you send the address?", 5, "failed", true},
};

} // namespace

class MessagesTests : public QObject {
    Q_OBJECT

private slots:
    // A start's number: plain, or an sms: link with its escapes and body.
    void startNumbers() {
        QCOMPARE(AppService::numberFrom({"05555550110"}), QString("05555550110"));
        QCOMPARE(AppService::numberFrom({"sms:+90%20555%20555%2001%2010"}), QString("+90 555 555 01 10"));
        QCOMPARE(AppService::numberFrom({"sms:+905555550110?body=hi"}), QString("+905555550110"));
        QCOMPARE(AppService::numberFrom({"smsto:05555550110"}), QString("05555550110"));
        QCOMPARE(AppService::numberFrom({}), QString());
    }

    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void smsCountMatchesTheService() {
        // Expected values from telephony.segment_info(), which the service sends by.
        struct Case { QString text; bool unicode; int parts, used, size; };
        const QList<Case> cases = {
            {"a", false, 1, 1, 160},
            {QString(160, 'a'), false, 1, 160, 160},
            {QString(161, 'a'), false, 2, 8, 153},
            {QString(306, 'a'), false, 2, 153, 153},
            {QString(307, 'a'), false, 3, 1, 153},
            {QString(80, QChar(0x20AC)), false, 1, 160, 160}, // the euro sign costs two septets
            {QString(81, QChar(0x20AC)), false, 2, 10, 153},
            {QString::fromUtf8("ş"), true, 1, 1, 70},
            {QString::fromUtf8("ş") + QString(70, 'a'), true, 2, 4, 67},
            {QString::fromUtf8("😀").repeated(35), true, 1, 70, 70},
            {QString::fromUtf8("😀").repeated(36), true, 2, 6, 67}, // never split inside a character
        };
        for (const Case &c : cases) {
            const SmsCount count = countSms(c.text);
            QCOMPARE(count.unicode, c.unicode);
            QCOMPARE(count.parts, c.parts);
            QCOMPARE(count.used, c.used);
            QCOMPARE(count.size, c.size);
        }
        QCOMPARE(countSms(QString()).parts, 0);
    }

    void conversationsAreNewestFirst() {
        QTemporaryDir dir;
        QVERIFY(addRows(dir.filePath("phone.sqlite"), Conversations));
        MessageStore store(dir.filePath("phone.sqlite"));
        FakeClient client;
        Backend backend(&store, &client);
        auto *list = qobject_cast<RowsModel *>(backend.conversations());
        QCOMPARE(list->rowCount(), 3);
        QCOMPARE(list->get(0).value("name").toString(), QStringLiteral("+90 532 123 45 67"));
        QCOMPARE(list->get(0).value("status").toString(), QStringLiteral("failed"));
        QCOMPARE(list->get(1).value("peer").toString(), QStringLiteral("+15550142"));
        QCOMPARE(list->get(1).value("body").toString(), QStringLiteral("Bring the photos."));
        QCOMPARE(list->get(1).value("unread").toInt(), 2);
        QCOMPARE(list->get(2).value("name").toString(), QStringLiteral("Parcel"));

        backend.setFilter("photos");
        QCOMPARE(list->rowCount(), 1);
        backend.setFilter("0532 123"); // digits find a number however it is written
        QCOMPARE(list->rowCount(), 1);
        QCOMPARE(list->get(0).value("peer").toString(), QStringLiteral("+905321234567"));
        backend.setFilter("100%");
        QCOMPARE(list->rowCount(), 0);
    }

    // The contacts app's book names a conversation, finds it by that name, and
    // a contact saved later names it at once.
    void conversationsShowContactNames() {
        QTemporaryDir dir;
        QVERIFY(addRows(dir.filePath("phone.sqlite"), Conversations));
        MessageStore store(dir.filePath("phone.sqlite"));
        FakeClient client;
        Backend backend(&store, &client);
        ContactBook book(dir.filePath("contacts"));
        backend.setContactBook(&book);
        auto *list = qobject_cast<RowsModel *>(backend.conversations());
        QCOMPARE(list->get(1).value("name").toString(), QStringLiteral("+15550142"));
        Contact grace;
        grace.name = "Grace Hopper";
        grace.phones = {{"cell", "+1 555 0142"}};
        QVERIFY(book.save("phone", grace));
        QTRY_COMPARE(list->get(1).value("name").toString(), QStringLiteral("Grace Hopper"));
        backend.open("+15550142");
        QCOMPARE(backend.peerName(), QStringLiteral("Grace Hopper"));
        QVERIFY(backend.peerKnown());
        backend.open("+905321234567");
        QVERIFY(!backend.peerKnown());
        backend.open("");
        backend.setFilter("grace");
        QCOMPARE(list->rowCount(), 1);
        QCOMPARE(list->get(0).value("peer").toString(), QStringLiteral("+15550142"));
    }

    void threadMarksDaysAndRuns() {
        QTemporaryDir dir;
        QVERIFY(addRows(dir.filePath("phone.sqlite"), Conversations));
        MessageStore store(dir.filePath("phone.sqlite"));
        FakeClient client;
        Backend backend(&store, &client);
        backend.open("+1 555 0142");
        QCOMPARE(backend.peer(), QStringLiteral("+15550142"));
        auto *thread = qobject_cast<RowsModel *>(backend.thread());
        QCOMPARE(thread->rowCount(), 4);
        QVERIFY(thread->get(0).value("firstOfDay").toBool());
        QVERIFY(thread->get(0).value("lastOfRun").toBool()); // the other side answers next
        // Two messages a minute apart from one side: the time shows once, under the last.
        QVERIFY(!thread->get(2).value("lastOfRun").toBool());
        QVERIFY(thread->get(3).value("lastOfRun").toBool());
    }

    void readOnlyOnceSeen() {
        QTemporaryDir dir;
        QVERIFY(addRows(dir.filePath("phone.sqlite"), Conversations));
        MessageStore store(dir.filePath("phone.sqlite"));
        FakeClient client;
        Backend backend(&store, &client);
        backend.open("+15550142");
        QVERIFY(client.read.isEmpty()); // the window is not in front
        backend.setActive(true);
        QCOMPARE(client.read, QStringList({"+15550142"}));
        backend.open("Parcel"); // nothing unread there
        QCOMPARE(client.read.size(), 1);
    }

    void lockedSimKeepsTheConversation() {
        QTemporaryDir dir;
        QVERIFY(addRows(dir.filePath("phone.sqlite"), Conversations));
        MessageStore store(dir.filePath("phone.sqlite"));
        FakeClient client;
        Backend backend(&store, &client);
        backend.open("Parcel");
        client.radio.receive(R"({"sim":"ready","capabilities":{"calls":true,"sms":false}})");
        QVERIFY(client.radio.blocked());
        QCOMPARE(client.radio.warning(), "This service does not support SMS");
        QVERIFY(!backend.send("Draft"));
        QVERIFY(!backend.sendTo("+12025550102","Draft"));
        backend.retry(8);
        QVERIFY(client.retried.isEmpty() && client.sent.isEmpty());
        QCOMPARE(backend.peer(),QString("Parcel"));
        client.radio.receive(R"({"sim":"ready","capabilities":{"calls":false,"sms":true}})");
        QVERIFY(!client.radio.blocked() && client.radio.warning().isEmpty());
        client.radio.receive(R"({"sim":"puk"})");
        QVERIFY(client.radio.canUnlock());
        QVERIFY(!backend.send("Draft"));
        QVERIFY(!backend.sendTo("+12025550102","Draft"));
        QCOMPARE(backend.peer(),QString("Parcel"));
        backend.retry(8);
        QVERIFY(client.retried.isEmpty() && client.sent.isEmpty());
        client.radio.receive(R"({"sim":"ready"})");
        QVERIFY(client.sent.isEmpty());
        client.radio.receive(R"({"sim":"ready","modem":"offline"})");
        QVERIFY(!backend.send("Draft"));
        QCOMPARE(backend.error(), QString("The cellular service is not running"));
        client.radio.receive(R"({"sim":"ready","modem":"restarting"})");
        QCOMPARE(client.radio.warning(), QString("The modem is restarting"));
        QVERIFY(backend.send("Draft"));
        QCOMPARE(client.sent.size(),1);
    }

    void sendingGoesToTheAgent() {
        QTemporaryDir dir;
        QVERIFY(addRows(dir.filePath("phone.sqlite"), Conversations));
        MessageStore store(dir.filePath("phone.sqlite"));
        FakeClient client;
        Backend backend(&store, &client);
        QVERIFY(!backend.send("Nobody to send to"));
        backend.open("Parcel");
        QVERIFY(!backend.send("   "));
        QVERIFY(backend.send("Thanks"));
        QCOMPARE(client.sent.last(), qMakePair(QStringLiteral("Parcel"), QStringLiteral("Thanks")));

        QVERIFY(backend.sendTo("0532 123 45 67", "Here it is"));
        QCOMPARE(backend.peer(), QStringLiteral("+905321234567"));
        QCOMPARE(client.sent.last().first, QStringLiteral("+905321234567"));
        QVERIFY(!backend.sendTo("call me", "Hi"));
        QCOMPARE(backend.error(), QStringLiteral("Not a phone number"));
        backend.clearError();

        client.sendOk = false;
        QVERIFY(backend.send("Lost"));
        QCOMPARE(backend.error(), QStringLiteral("No network"));
        backend.clearError();
        client.setUp(false);
        QVERIFY(!backend.agentAvailable());
        QVERIFY(!backend.send("Nobody listening"));
        QVERIFY(!backend.error().isEmpty());

        backend.retry(42);
        QCOMPARE(client.retried, QList<qlonglong>({42}));
    }

    void newMessagesArriveWithoutAReset() {
        QTemporaryDir dir;
        const QString path = dir.filePath("phone.sqlite");
        MessageStore store(path);
        FakeClient client;
        Backend backend(&store, &client);
        // Before the agent has made the store, the app is empty, not broken.
        QVERIFY(!backend.storeAvailable());
        QCOMPARE(qobject_cast<RowsModel *>(backend.conversations())->rowCount(), 0);

        QVERIFY(addRows(path, Conversations));
        emit client.messagesChanged(1);
        QVERIFY(backend.storeAvailable());
        backend.open("+15550142");
        auto *thread = qobject_cast<RowsModel *>(backend.thread());
        QSignalSpy reset(thread, &QAbstractItemModel::modelReset);
        QSignalSpy inserted(thread, &QAbstractItemModel::rowsInserted);
        QVERIFY(addRows(path, {{"+15550142", "in", "One more thing", 0, "received", false}}));
        emit client.messagesChanged(7);
        QCOMPARE(thread->rowCount(), 5);
        QCOMPARE(inserted.size(), 1);
        QCOMPARE(reset.size(), 0);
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

    void phonesLanguageComesBeforeOmarchys() {
        QTemporaryDir dir;
        const QString system = dir.path() + "/language", settings = dir.path() + "/phone/settings.json";
        QVERIFY(write(system, "fr"));
        Translator translator(system);
        translator.followPhone(settings); // Phone was never opened
        QCOMPARE(translator.language(), QString("fr"));
        QVERIFY(QDir(dir.path()).mkdir("phone") && write(settings, R"({"language":"tr"})"));
        QTRY_COMPARE(translator.language(), QString("tr"));
        QVERIFY(translator.translate("Main", "Quit") != "Quit");
        QVERIFY(write(settings, R"({"language":"../x"})"));
        QTRY_COMPARE(translator.language(), QString("fr"));
        QVERIFY(write(settings, R"({"language":"de"})"));
        QTRY_COMPARE(translator.language(), QString("de"));
        QVERIFY(write(settings, R"({"language":""})")); // the same as Omarchy
        QTRY_COMPARE(translator.language(), QString("fr"));
    }

    void bundledLanguagesFollowSettings() {
        const QMap<QString, QString> titles{
            {"de", "Nachrichten"}, {"en", "Messages"}, {"es-MX", "Mensajes"}, {"fr", "Messages"},
            {"it", "Messaggi"}, {"pt", "Mensagens"}, {"ru", "Сообщения"}, {"tr", "Mesajlar"}
        };
        QTemporaryDir dir;
        const QString path = dir.path() + "/language";
        Translator translator(path);
        for (auto it = titles.begin(); it != titles.end(); ++it) {
            QVERIFY(write(path, it.key().toUtf8()));
            QTRY_COMPARE(translator.language(), it.key());
            QCOMPARE(translator.translate("Main", "Messages"), it.value());
            if (it.key() != "en")
                QVERIFY(translator.translate("Main", "Quit") != "Quit");
        }
        QVERIFY(write(path, "pt-BR"));
        QTRY_COMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Messages"), titles.value("pt"));
        QVERIFY(write(path, "zz"));
        QTRY_COMPARE(translator.language(), QString("zz"));
        QCOMPARE(translator.translate("Main", "Messages"), titles.value("en"));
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

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        // A light palette where the previous divider matched the input area.
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.filePath("theme/colors.toml"), "background = \"#eff1f5\"\n"
                                                         "lighter_background = \"#dce0e8\"\n"
                                                         "foreground = \"#4c4f69\"\n"));
        Theme theme(dir.path());
        QVERIFY(addRows(dir.filePath("phone.sqlite"), Conversations));
        MessageStore store(dir.filePath("phone.sqlite"));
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
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *root = window->contentItem();
        auto *list = item(root, "conversations");
        QVERIFY(list);
        QTRY_COMPARE(list->property("count").toInt(), 3);
        QVERIFY(item(root, "listPage")->isVisible());

        // Down then Enter opens the newest conversation, and the field takes the keyboard.
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.peer(), QStringLiteral("+905321234567"));
        QTRY_VERIFY(item(root, "threadPage")->isVisible());
        QVERIFY(!item(root, "listPage")->isVisible()); // a portrait window shows one page
        QCOMPARE(item(root, "threadTitle")->property("text").toString(), QStringLiteral("+90 532 123 45 67"));
        auto *field = item(root, "composerField");
        QTRY_VERIFY(field->hasActiveFocus());
        typeText(window, "On my way");
        QCOMPARE(item(root, "cost")->property("text").toString(), QStringLiteral("9/160 · 1 SMS"));
        // Resize the same window in both directions. Keep the current selection and actions.
        for (const auto &panel : {QSize(320, 440), QSize(320, 480), QSize(320, 568), QSize(375, 667),
                                  QSize(414, 736), QSize(432, 768), QSize(375, 812), QSize(414, 896), QSize(768, 1024),
                                  QSize(810, 1080), QSize(834, 1112), QSize(834, 1194), QSize(1024, 1366)}) {
            for (const auto &size : {panel, panel.transposed()}) {
                window->resize(size);
                QTRY_COMPARE(window->size(), size);
                QTest::qWait(35);
                const auto bounds = [window](const QString &id) {
                    auto *control = item(window->contentItem(), id);
                    if (!control || !control->isVisible()) return QRectF();
                    return control->mapRectToScene(control->boundingRect());
                };
                const QRectF view(QPointF(), size);
                QVERIFY(view.contains(bounds("threadTitle")));
                QVERIFY(view.contains(bounds("thread")) && bounds("thread").height() >= 60);
                QVERIFY(view.contains(bounds("sendButton")));
                QVERIFY(!bounds("thread").intersects(bounds("sendButton")));
                QCOMPARE(item(root, "listPage")->isVisible(), size.width() >= 720);
                QCOMPARE(item(root, "paneDivider")->isVisible(), size.width() >= 720);
                if (size.width() >= 720) {
                    const auto line = bounds("paneDivider");
                    QCOMPARE(line.top(), bounds("listPage").top());
                    QCOMPARE(line.bottom(), bounds("listPage").bottom());
                    QCOMPARE(line.left(), bounds("listPage").right());
                    QCOMPARE(line.right(), bounds("threadPage").left());
                    if (size.width() == 768) {
                        // The composer and the sidebar share a background. A full-height
                        // rectangle can still disappear if its tint matches that surface.
                        const auto image = window->grabWindow();
                        QVERIFY(!image.isNull());
                        const auto scale = image.devicePixelRatio();
                        const int x = qFloor(line.center().x() * scale);
                        const int left = qFloor((line.left() - 2) * scale);
                        const int right = qFloor((line.right() + 2) * scale);
                        const int bottom = image.height() - 1;
                        const auto ink = image.pixel(x, bottom);
                        for (int y = qCeil(line.top() * scale); y < bottom; ++y)
                            QCOMPARE(image.pixel(x, y), ink);
                        for (int neighbour : {left, right})
                            QVERIFY(qAbs(qGray(ink) - qGray(image.pixel(neighbour, bottom))) >= 24);
                    }
                    QVERIFY(line.width() >= 2);
                }
                QCOMPARE(field->property("text").toString(), QString("On my way"));
            }
        }
        window->resize(432, 768);
        QTest::qWait(45);

        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(client.sent.last(), qMakePair(QStringLiteral("+905321234567"), QStringLiteral("On my way")));
        QCOMPARE(field->property("text").toString(), QString());

        // The failed message offers to send it again.
        auto *thread = item(root, "thread");
        QTRY_VERIFY(item(thread, "retry"));
        QTRY_VERIFY(item(thread, "retry")->isVisible());

        // Escape leaves the field, then goes back to the list.
        QTest::keyClick(window, Qt::Key_Escape);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(item(root, "listPage")->isVisible());
        QCOMPARE(backend.peer(), QString());

        // N writes a new message to a typed number.
        QTest::keyClick(window, 'N');
        QTRY_VERIFY(item(root, "newPage")->isVisible());
        QTRY_VERIFY(item(root, "toField")->hasActiveFocus());
        typeText(window, "0532 765 43 21");
        QTest::keyClick(window, Qt::Key_Return);
        typeText(window, "Hello");
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(client.sent.last(), qMakePair(QStringLiteral("+905327654321"), QStringLiteral("Hello")));
        QTRY_VERIFY(item(root, "threadPage")->isVisible());
        QTest::keyClick(window, Qt::Key_Escape);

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

QTEST_MAIN(MessagesTests)
#include "messages_tests.moc"
