#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFile>
#include <QPainter>
#include <QScopeGuard>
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
#include <QtTest>

#include "appservice.h"
#include "backend.h"
#include "contactbook.h"
#include "contactphoto.h"
#include "filepicker.h"
#include "portalfilepicker.h"
#include "launcher.h"
#include "vcard.h"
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

struct FakeLauncher : Launcher {
    QStringList calls, messages;
    bool call(const QString &number) override { calls << number; return true; }
    bool message(const QString &number) override { messages << number; return true; }
    void recordings(const QStringList &numbers, std::function<void(int)> done) override {
        asked << numbers.join(' ');
        waiting = std::move(done);
        if (atOnce)
            waiting(count);
    }
    bool showRecordings(const QStringList &numbers) override { shown << numbers; return true; }
    QStringList asked, shown;
    std::function<void(int)> waiting;
    int count = 0;
    bool atOnce = true;
};

struct FakePicker : FilePicker {
    QString path;
    void openVCard() override { emit selected(QUrl::fromLocalFile(path)); }
};

// Omarchy A: its portal has no file chooser.
struct NoPicker : FilePicker {
    void openVCard() override { emit unavailable(); }
};

const char *TwoCards = "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Ada Lovelace\r\nN:Lovelace;Ada;;;\r\nTEL;TYPE=CELL:05555550110\r\n"
                       "ORG:Analytical Engines\r\nEND:VCARD\r\n"
                       "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Ömer Çelik\r\nTEL;TYPE=WORK:+905555550111\r\nEND:VCARD\r\n"
                       "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Charles Babbage\r\nTEL:05555550112\r\nEND:VCARD\r\n";

} // namespace

class ContactsTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    // A card from another phone: folded, escaped, with typed numbers.
    void vcardReadsWhatPhonesWrite() {
        const QString text = "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Ada Lovelace\r\nN:Lovelace;Ada;;;\r\n"
                             "TEL;TYPE=CELL:+90 555 555 01 10\r\nTEL;TYPE=WORK,VOICE:0555 555 01 11\r\n"
                             "EMAIL;TYPE=INTERNET:ada@example.com\r\nORG:Analytical\\, Engines\r\n"
                             "NOTE:first line\\nsecond\r\n line folded\r\nX-CUSTOM:kept\r\nEND:VCARD\r\n"
                             "BEGIN:VCARD\r\nVERSION:4.0\r\nFN:Charles Babbage\r\nTEL;VALUE=uri:tel:+90-555-555-0112\r\nEND:VCARD\r\n";
        const QList<Contact> cards = VCard::parse(text);
        QCOMPARE(cards.size(), 2);
        const Contact &ada = cards[0];
        QCOMPARE(ada.displayName(), QString("Ada Lovelace"));
        QCOMPARE(ada.given, QString("Ada"));
        QCOMPARE(ada.family, QString("Lovelace"));
        QCOMPARE(ada.phones.size(), 2);
        QCOMPARE(ada.phones[0].type, QString("cell"));
        QCOMPARE(ada.phones[1].type, QString("work"));
        QCOMPARE(ada.emails.value(0).value, QString("ada@example.com"));
        QCOMPARE(ada.organization, QString("Analytical, Engines"));
        QCOMPARE(ada.note, QString("first line\nsecondline folded"));
        QVERIFY(ada.other.join('\n').contains("X-CUSTOM:kept"));
        QCOMPARE(cards[1].phones.value(0).value, QString("+90-555-555-0112"));
    }

    void vcardWritesWhatItReads() {
        Contact contact;
        contact.uid = "test-uid";
        contact.name = QString("Şule Çağlar, a name long enough that the line has to fold somewhere");
        contact.given = "Şule";
        contact.family = "Çağlar";
        contact.phones = {{"cell", "+90 555 555 01 20"}};
        contact.note = "semi;colon\nand line";
        contact.other = {"X-CUSTOM:kept"};
        const QString text = VCard::write(contact);
        QVERIFY(text.startsWith("BEGIN:VCARD\r\nVERSION:4.0\r\n"));
        for (const QString &line : text.split("\r\n"))
            QVERIFY2(line.toUtf8().size() <= 75, qPrintable(line));
        const QList<Contact> back = VCard::parse(text);
        QCOMPARE(back.size(), 1);
        QVERIFY(back[0] == contact);
    }

    void bookSavesFindsAndRemoves() {
        QTemporaryDir dir;
        ContactBook book(dir.path());
        QSignalSpy changed(&book, &ContactBook::changed);
        Contact contact;
        contact.name = "Ada Lovelace";
        contact.phones = {{"cell", "0555 555 01 10"}};
        QVERIFY(book.save("phone", contact));
        QVERIFY(!contact.uid.isEmpty());
        QCOMPARE(book.entries().size(), 1);
        QVERIFY(changed.count() >= 1);
        // A number is found however it is written.
        QCOMPARE(book.nameFor("+905555550110"), QString("Ada Lovelace"));
        QCOMPARE(book.nameFor("05555550199"), QString());
        // The book is private.
        QCOMPARE(QFileInfo(dir.path() + "/phone").permissions() & (QFile::ReadOther | QFile::ReadGroup),
                 QFileDevice::Permissions());
        QCOMPARE(QFileInfo(book.entries().first().file).permissions() & (QFile::ReadOther | QFile::ReadGroup),
                 QFileDevice::Permissions());
        contact.name = "Ada King";
        QVERIFY(book.save("phone", contact));
        QCOMPARE(book.entries().size(), 1);
        QCOMPARE(book.nameFor("05555550110"), QString("Ada King"));
        QVERIFY(book.remove("phone/" + contact.uid));
        QVERIFY(book.entries().isEmpty());
        QCOMPARE(book.nameFor("05555550110"), QString());
    }

    void simPreviewIsReadOnlyAndInvalidatedOnSwap() {
        QTemporaryDir dir;
        const QString base = dir.path();
        const QString client = base + "/cellular";
        const QString result = base + "/result";
        QVERIFY(write(client, "#!/bin/sh\n[ \"$*\" = 'sim contacts list' ] || exit 1\ncat \"$(dirname \"$0\")/result\"\n"));
        QVERIFY(QFile::setPermissions(client, QFile::ReadOwner | QFile::ExeOwner));
        QVERIFY(write(base + "/status.json", R"({"sim_lock":"ready","capabilities":{"sim_contacts":true}})"));
        const QByteArray listing = R"(ok {"total":250,"used":5,"scanned":250,"free":245,"contacts":[
            {"slot":1,"name":"Çağrı","number":"+12025550101","complete":true,"emails":["person@example.com"]},
            {"slot":2,"name":"İzmir","number":"+12025550102","complete":true,"email_incomplete":true},
            {"slot":3,"hidden":true,"complete":false},
            {"slot":4,"name":"Broken","number":null,"extension":true,"complete":false},
            {"slot":5,"name":"Çağrı","number":"+12025550101","complete":true}]})";
        QVERIFY(write(result, listing));
        QLocalServer server;
        QVERIFY(server.listen(base + "/control.sock"));
        QPointer<QLocalSocket> events;
        connect(&server, &QLocalServer::newConnection, this, [&] {
            auto *peer = server.nextPendingConnection();
            connect(peer, &QLocalSocket::readyRead, this, [&, peer] {
                QCOMPARE(peer->readLine(), QByteArray("sim events\n"));
                events = peer;
                peer->write("ok\n{\"event\":\"sim\",\"kind\":\"snapshot\",\"state\":\"ready\"}\n");
            });
        });
        ContactBook book(base + "/people");
        SimImport sim(&book, base, client);
        Backend backend(&book, nullptr, nullptr, nullptr, &sim);
        Theme theme(base);
        Translator translator(base + "/language");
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
        window->resize(360, 610);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto tap = [&](const QString &name) {
            auto *button = item(window->contentItem(), name);
            QVERIFY(button && button->isVisible() && button->isEnabled());
            QTest::mouseClick(window, Qt::LeftButton, {}, button->mapToScene(button->boundingRect().center()).toPoint());
        };
        tap("importButton");
        QTRY_VERIFY(item(window->contentItem(), "readSim"));
        tap("readSim");
        QTRY_COMPARE(sim.phase(), "review");
        QCOMPARE(sim.selected(), 2);
        QCOMPARE(sim.total(), 250);
        QCOMPARE(sim.skipped(), 3);
        QVERIFY(sim.rows()[1].toMap()["partial"].toBool());
        QVERIFY(book.entries().isEmpty());
        events->write("{\"event\":\"sim\",\"kind\":\"edge-out\"}\n");
        QTRY_COMPARE(sim.phase(), "error");
        QVERIFY(sim.rows().isEmpty());
        sim.save();
        QVERIFY(book.entries().isEmpty());
        tap("readSim");
        QTRY_COMPARE(sim.phase(), "review");
        sim.selectAll(false);
        sim.select(0, true);
        QCOMPARE(sim.selected(), 1);
        tap("saveSim");
        QTRY_COMPARE(book.entries().size(), 1);
        QCOMPARE(book.entries().first().contact.name, QString("Çağrı"));
        QCOMPARE(book.entries().first().contact.emails.first().value, QString("person@example.com"));
        QCOMPARE(book.nameFor("+12025550101"), QString("Çağrı"));
        sim.start();
        QTRY_COMPARE(sim.phase(), "review");
        QCOMPARE(sim.selected(), 1);
        sim.save();
        sim.save();
        QCOMPARE(book.entries().size(), 2);
        sim.start();
        QTRY_COMPARE(sim.phase(), "review");
        QCOMPARE(sim.selected(), 0);
        sim.cancel();
        QVERIFY(write(result, R"(ok {"total":2,"used":0,"free":2,"scanned":1,"contacts":[]})"));
        sim.start();
        QTRY_COMPARE(sim.phase(), "error");
        QVERIFY(sim.rows().isEmpty());
        QVERIFY(write(base + "/status.json", R"({"sim_lock":"pin","capabilities":{"sim_contacts":true}})"));
        sim.start();
        QCOMPARE(sim.phase(), "error");
        QVERIFY(!sim.message().isEmpty());
        QVERIFY(write(base + "/status.json", "{}"));
        QVERIFY(!sim.supported());
        QCOMPARE(book.entries().size(), 2);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void bookImportsOnce() {
        QTemporaryDir dir;
        ContactBook book(dir.path());
        const QString text = "BEGIN:VCARD\r\nVERSION:3.0\r\nUID:same\r\nFN:Ada Lovelace\r\nTEL:05555550110\r\nEND:VCARD\r\n"
                             "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Charles Babbage\r\nTEL:05555550111\r\nEND:VCARD\r\n"
                             "BEGIN:VCARD\r\nVERSION:3.0\r\nEND:VCARD\r\n";
        QCOMPARE(book.import("phone", text), 2);
        QCOMPARE(book.import("phone", text), 0);
        QCOMPARE(book.entries().size(), 2);
        QCOMPARE(book.nameFor("05555550111"), QString("Charles Babbage"));
    }

    // Another app (or a sync) writing the folder is seen without a restart.
    void bookSeesOtherWriters() {
        QTemporaryDir dir;
        ContactBook book(dir.path() + "/contacts");
        QSignalSpy changed(&book, &ContactBook::changed);
        QVERIFY(QDir().mkpath(dir.path() + "/contacts/phone"));
        QTRY_VERIFY(changed.count() >= 1);
        QVERIFY(write(dir.path() + "/contacts/phone/x.vcf",
                      "BEGIN:VCARD\r\nVERSION:4.0\r\nFN:Ada Lovelace\r\nTEL:05555550110\r\nEND:VCARD\r\n"));
        QTRY_COMPARE(book.nameFor("05555550110"), QString("Ada Lovelace"));
        QCOMPARE(book.entries().value(0).contact.uid, QString("x"));
    }

    void backendListsSortsAndSearches() {
        QTemporaryDir dir;
        ContactBook book(dir.path());
        FakeLauncher launcher;
        FakePicker picker;
        QVERIFY(write(dir.path() + "/in.vcf", TwoCards));
        picker.path = dir.path() + "/in.vcf";
        Backend backend(&book, &launcher, &picker);
        backend.importFile();
        QCOMPARE(backend.total(), 3);
        QCOMPARE(backend.notice(), QString("3 contacts imported"));
        auto *rows = qobject_cast<RowsModel *>(backend.contacts());
        QCOMPARE(rows->rowCount(), 3);
        // Sorted by name, Turkish letters in their place, filed by first letter.
        QCOMPARE(rows->get(0).value("name").toString(), QString("Ada Lovelace"));
        QCOMPARE(rows->get(0).value("detail").toString(), QString("Analytical Engines"));
        QCOMPARE(rows->get(2).value("name").toString(), QString("Ömer Çelik"));
        QCOMPARE(rows->get(2).value("section").toString(), QString("Ö"));
        // A name, a company, or a number however it is written.
        backend.setFilter("babb");
        QCOMPARE(rows->rowCount(), 1);
        backend.setFilter("engines");
        QCOMPARE(rows->get(0).value("name").toString(), QString("Ada Lovelace"));
        backend.setFilter("+90 555 555 01 11");
        QCOMPARE(rows->rowCount(), 1);
        QCOMPARE(rows->get(0).value("name").toString(), QString("Ömer Çelik"));
        backend.setFilter("0111");
        QCOMPARE(rows->rowCount(), 1);
        backend.setFilter("");
        // Importing it again adds nothing.
        backend.importFile();
        QCOMPARE(backend.total(), 3);
        QCOMPARE(backend.notice(), QString("Every contact in the file is already here"));
    }

    void backendEditsCallsAndTexts() {
        QTemporaryDir dir;
        ContactBook book(dir.path());
        FakeLauncher launcher;
        Backend backend(&book, &launcher);
        QCOMPARE(backend.save({}), QString());
        QCOMPARE(backend.error(), QString("Give the contact a name or a number"));
        backend.clearError();
        const QString key = backend.save({{"given", "Ada"}, {"family", "Lovelace"},
                                          {"phones", QVariantList{QVariantMap{{"type", "cell"}, {"value", "05555550110"}},
                                                                  QVariantMap{{"type", "work"}, {"value", "  "}}}}});
        QVERIFY(key.startsWith("phone/"));
        QVariantMap contact = backend.contact(key);
        QCOMPARE(contact.value("name").toString(), QString("Ada Lovelace"));
        QCOMPARE(contact.value("phones").toList().size(), 1);
        QCOMPARE(book.nameFor("+905555550110"), QString("Ada Lovelace"));

        // A late answer about one contact never counts for the next.
        launcher.atOnce = false;
        backend.countRecordings({QVariantMap{{"value", "05555550110"}}});
        const auto late = launcher.waiting;
        backend.countRecordings({QVariantMap{{"value", "05555550111"}}});
        late(3);
        QCOMPARE(backend.recorded(), 0);
        launcher.waiting(1);
        QCOMPARE(backend.recorded(), 1);
        backend.countRecordings({});
        QCOMPARE(backend.recorded(), 0);
        contact.insert("given", "Augusta Ada");
        QCOMPARE(backend.save(contact), key);
        QCOMPARE(backend.contact(key).value("name").toString(), QString("Augusta Ada Lovelace"));
        QCOMPARE(backend.total(), 1);
        QVERIFY(backend.call("05555550110"));
        QVERIFY(backend.message("05555550110"));
        QCOMPARE(launcher.calls, QStringList{"05555550110"});
        QCOMPARE(launcher.messages, QStringList{"05555550110"});
        QVERIFY(backend.remove(key));
        QCOMPARE(backend.total(), 0);
    }

    void tabletKeepsMessagingWithoutPhoneActions() {
        QTemporaryDir dir;
        ContactBook book(dir.path());
        FakeLauncher launcher;
        Backend backend(&book, &launcher, nullptr, nullptr, nullptr, false);
        QVERIFY(!backend.calling());
        QVERIFY(!backend.call("05555550110"));
        backend.countRecordings({QVariantMap{{"value", "05555550110"}}});
        QVERIFY(!backend.showRecordings());
        QVERIFY(launcher.calls.isEmpty() && launcher.asked.isEmpty() && launcher.shown.isEmpty());
        QVERIFY(backend.message("05555550110"));
        QCOMPARE(launcher.messages, QStringList{"05555550110"});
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
            {"de", "Kontakte"}, {"en", "Contacts"}, {"es-MX", "Contactos"}, {"fr", "Contacts"},
            {"it", "Contatti"}, {"pt", "Contactos"}, {"ru", "Контакты"}, {"tr", "Kişiler"}
        };
        QTemporaryDir dir;
        const QString path = dir.path() + "/language";
        Translator translator(path);
        for (auto it = titles.begin(); it != titles.end(); ++it) {
            QVERIFY(write(path, it.key().toUtf8()));
            QTRY_COMPARE(translator.language(), it.key());
            QCOMPARE(translator.translate("Main", "Contacts"), it.value());
            if (it.key() != "en")
                QVERIFY(translator.translate("Main", "Quit") != "Quit");
        }
        QVERIFY(write(path, "pt-BR"));
        QTRY_COMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Contacts"), titles.value("pt"));
        QVERIFY(write(path, "zz"));
        QTRY_COMPARE(translator.language(), QString("zz"));
        QCOMPARE(translator.translate("Main", "Contacts"), titles.value("en"));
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

    void photosRoundTripAndKeepUnknownProperties() {
        QTemporaryDir dir;
        ContactBook book(dir.path() + "/contacts");
        Backend backend(&book, nullptr);
        Contact c;
        c.name = "A custom name";
        c.given = "Example";
        c.phones = {{"cell", "05555550189"}};
        c.other = QStringList{"X-KEEP:yes", "item7.PHOTO;VALUE=uri:https://example.invalid/pic.jpg"};
        QVERIFY(book.save("phone", c));
        const auto key = "phone/" + c.uid;
        const QString path = dir.path() + "/test.png";
        QImage source(1200, 600, QImage::Format_RGB32);
        source.fill(Qt::red);
        source.setText("Description", "do-not-copy");
        {
            QPainter painter(&source);
            painter.fillRect(300, 0, 600, 600, QColor(Qt::green));
        }
        QVERIFY(source.save(path));
        const auto photo = backend.photoFromFile(QUrl::fromLocalFile(path));
        QVERIFY(photo.startsWith("PHOTO:data:image/jpeg;base64,"));
        const auto jpeg = QByteArray::fromBase64(photo.section(',', 1).toLatin1());
        const auto copy = QImage::fromData(jpeg);
        QCOMPARE(copy.size(), QSize(320, 320));
        QVERIFY(copy.pixelColor(2, 2).green() > 240);
        QVERIFY(!jpeg.contains("do-not-copy"));
        QVERIFY(!photo.contains(path));
        QVERIFY(QFile::remove(path));
        ContactPortrait portrait;
        portrait.setPhoto(c.other.last());
        QVERIFY(!portrait.ready());
        portrait.setPhoto("PHOTO;ENCODING=b;TYPE=JPEG:" + QString::fromLatin1(jpeg.toBase64()));
        QVERIFY(portrait.ready());
        portrait.setPhoto("PHOTO:data:image/jpeg;base64,invalid");
        QVERIFY(!portrait.ready());
        QVERIFY(backend.photoFromFile(QUrl("https://example.invalid/icon.jpg")).isEmpty());
        QVERIFY(write(path, "not a picture"));
        QVERIFY(backend.photoFromFile(QUrl::fromLocalFile(path)).isEmpty());
        QVariantMap card = backend.contact(key);
        card.insert("photo", photo);
        QCOMPARE(backend.save(card), key);
        ContactBook reopened(book.root());
        QVERIFY(reopened.find(key));
        const Contact saved = reopened.find(key)->contact;
        QCOMPARE(saved.name, c.name);
        QCOMPARE(saved.phones.first().value, c.phones.first().value);
        QCOMPARE(saved.other, QStringList({"X-KEEP:yes", photo}));
        card.remove("photo");
        card.insert("note", "still here");
        QCOMPARE(backend.save(card), key);
        QCOMPARE(backend.contact(key).value("photo").toString(), photo);
        card.insert("photo", "PHOTO:data:image/jpeg;base64,broken");
        QVERIFY(backend.save(card).isEmpty());
        QCOMPARE(backend.contact(key).value("photo").toString(), photo);
        card.insert("photo", "");
        QCOMPARE(backend.save(card), key);
        QCOMPARE(book.find(key)->contact.other, QStringList{"X-KEEP:yes"});
        QVERIFY(backend.contact(key).value("photo").toString().isEmpty());
    }

    void photoPickerEditsOnlyOnSave() {
        QTemporaryDir dir;
        const QByteArray home = qgetenv("HOME"), config = qgetenv("XDG_CONFIG_HOME");
        auto reset = qScopeGuard([&] {
            qputenv("HOME", home);
            if (config.isNull()) qunsetenv("XDG_CONFIG_HOME"); else qputenv("XDG_CONFIG_HOME", config);
        });
        qputenv("HOME", dir.path().toUtf8());
        qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
        QVERIFY(QDir().mkpath(dir.path() + "/Pictures/Omacam"));
        QVERIFY(QDir().mkpath(dir.path() + "/Downloads"));
        QImage source(320, 240, QImage::Format_RGB32);
        source.fill(QColor("#33bb66"));
        QVERIFY(source.save(dir.path() + "/Pictures/Omacam/demo.JPG"));
        source.fill(QColor("#ff8833"));
        QVERIFY(source.save(dir.path() + "/Downloads/other.png"));
        Translator translator(dir.path() + "/language");
        Theme theme(dir.path());
        ContactBook book(dir.path() + "/contacts");
        FakeLauncher launcher;
        Backend backend(&book, &launcher);
        QStringList warnings;
        QQmlApplicationEngine engine;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors) warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(320, 480);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto find = [window](const QString &name) { return item(window->contentItem(), name); };
        auto tap = [&](const QString &id) {
            // A stack change updates visibility before layouts are polished.
            QTest::qWait(40);
            auto *it = find(id);
            QVERIFY2(it && it->isVisible() && it->isEnabled(), qPrintable(id));
            QTest::mouseClick(window, Qt::LeftButton, {}, it->mapToScene(QPointF(it->width()/2, it->height()/2)).toPoint());
            QTest::qWait(40);
            QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        };
        tap("newButton");
        QTRY_VERIFY(find("givenField")->isVisible());
        find("givenField")->setProperty("text", "Taylor");
        tap("photoButton");
        QTRY_VERIFY_WITH_TIMEOUT(find("photoPicker"), 1000);
        QTRY_VERIFY_WITH_TIMEOUT(find("photoTile0"), 1500);
        tap("photoTile0");
        QTRY_VERIFY(!find("photoPicker"));
        QTRY_VERIFY(find("editorAvatar")->property("hasPhoto").toBool());
        QCOMPARE(book.entries().size(), 0);
        tap("saveButton");
        QTRY_COMPARE(book.entries().size(), 1);
        auto key = book.entries().first().key();
        auto original = backend.contact(key).value("photo").toString();
        QVERIFY(!original.isEmpty());
        QTRY_VERIFY(find("detailsAvatar")->property("hasPhoto").toBool());
        tap("editButton");
        tap("choosePhoto");
        QTRY_VERIFY(find("photoPlace2"));
        tap("photoPlace2");
        QTRY_VERIFY(find("photoTile0") && find("photoTile0")->property("fileName") == "other.png");
        tap("photoTile0");
        QTRY_VERIFY(find("editorAvatar")->property("photo").toString() != original);
        tap("cancelButton");
        QCOMPARE(backend.contact(key).value("photo").toString(), original);
        QMetaObject::invokeMethod(window, "editFromPhone", Q_ARG(QVariant, key));
        QTRY_VERIFY(find("editorPage")->isVisible());
        QCOMPARE(find("editorAvatar")->property("photo").toString(), original);
        tap("choosePhoto");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!find("photoPicker"));
        tap("removePhoto");
        QVERIFY(!find("editorAvatar")->property("hasPhoto").toBool());
        QCOMPARE(backend.contact(key).value("photo").toString(), original);
        tap("saveButton");
        QTRY_VERIFY(!find("detailsAvatar")->property("hasPhoto").toBool());
        QVERIFY(backend.contact(key).value("photo").toString().isEmpty());
        QVERIFY(launcher.calls.isEmpty() && launcher.messages.isEmpty());
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void portalWithoutFileChooserIsNoError() {
        if (!QDBusConnection::sessionBus().isConnected())
            QSKIP("no session bus");
        auto *bus = QDBusConnection::sessionBus().interface();
        const QString portal = "org.freedesktop.portal.Desktop";
        if (bus->isServiceRegistered(portal) || bus->activatableServiceNames().value().contains(portal))
            QSKIP("this bus has a portal");
        PortalFilePicker picker;
        QSignalSpy unavailable(&picker, &FilePicker::unavailable), failed(&picker, &FilePicker::failed);
        picker.openVCard();
        QTRY_COMPARE(unavailable.count(), 1);
        QCOMPARE(failed.count(), 0);
    }

    void secondStartHandsItsFilesToTheFirst() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/in.vcf", TwoCards));
        const QStringList files = AppService::filesFrom({"--x", dir.path() + "/./in.vcf", dir.path() + "/none.vcf"});
        QCOMPARE(files, QStringList{dir.path() + "/in.vcf"});
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected() || bus.interface()->isServiceRegistered("org.omarchy.ContactsApp"))
            QSKIP("no session bus of its own");
        ContactBook book(dir.path() + "/contacts");
        Backend backend(&book, nullptr);
        AppService first;
        connect(&first, &AppService::importRequested, &backend, &Backend::importPath);
        QSignalSpy shown(&first, &AppService::showRequested);
        QVERIFY(first.claim());
        // The second start is a program of its own, as a file manager runs it.
        const QString program = QCoreApplication::applicationDirPath() + "/contacts";
        QProcess second;
        second.setProcessChannelMode(QProcess::ForwardedChannels);
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert("CONTACTS_DIR", dir.path() + "/second");
        second.setProcessEnvironment(environment);
        second.start(program, files);
        QTRY_COMPARE_WITH_TIMEOUT(shown.count(), 1, 10000);
        QTRY_COMPARE(second.state(), QProcess::NotRunning);
        QCOMPARE(second.exitCode(), 0);
        QCOMPARE(book.entries().size(), 3);
        QCOMPARE(backend.notice(), QString("3 contacts imported"));
        QVERIFY(!QDir(dir.path() + "/second").exists());
        QVERIFY(bus.unregisterService("org.omarchy.ContactsApp"));
        bus.unregisterObject("/org/omarchy/ContactsApp");
    }

    void importsFromTheListWithoutAFileChooser() {
        QTemporaryDir dir;
        const QByteArray home = qgetenv("HOME"), config = qgetenv("XDG_CONFIG_HOME"), user = qgetenv("USER");
        auto reset = qScopeGuard([&] {
            qputenv("HOME", home);
            qputenv("USER", user);
            if (config.isNull()) qunsetenv("XDG_CONFIG_HOME"); else qputenv("XDG_CONFIG_HOME", config);
        });
        qputenv("HOME", dir.path().toUtf8());
        qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
        qputenv("USER", "contacts-test-nobody");
        Translator translator(dir.path() + "/language");
        Theme theme(dir.path());
        ContactBook book(dir.path() + "/contacts");
        NoPicker picker;
        SimImport sim(&book, dir.path() + "/none", dir.path() + "/none");
        Backend backend(&book, nullptr, &picker, nullptr, &sim);
        QStringList warnings;
        QQmlApplicationEngine engine;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors) warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        window->resize(320, 480);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto find = [window](const QString &name) { return item(window->contentItem(), name); };
        auto tap = [&](const QString &name) {
            QTest::qWait(250); // the popup's opening
            auto *it = find(name);
            QVERIFY2(it && it->isVisible() && it->isEnabled(), qPrintable(name));
            QTest::mouseClick(window, Qt::LeftButton, {}, it->mapToScene(it->boundingRect().center()).toPoint());
        };
        // Nothing there yet: the dialog says where to save one.
        tap("importButton");
        QTRY_VERIFY(find("noCardFiles") && find("noCardFiles")->isVisible());
        tap("cancelCardFiles");
        auto *dialog = window->findChild<QObject *>("cardFiles");
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(backend.error().isEmpty());

        QVERIFY(QDir().mkpath(dir.path() + "/Downloads/old phone"));
        QVERIFY(QDir().mkpath(dir.path() + "/other"));
        QVERIFY(write(dir.path() + "/Downloads/old phone/people.VCF", TwoCards));
        QVERIFY(write(dir.path() + "/Downloads/notes.txt", "no card"));
        QVERIFY(write(dir.path() + "/other/elsewhere.vcf", TwoCards));
        QVERIFY(write(dir.path() + "/empty.vcf", ""));
        QFile newest(dir.path() + "/empty.vcf");
        QVERIFY(newest.open(QIODevice::ReadWrite));
        QVERIFY(newest.setFileTime(QDateTime::currentDateTime().addSecs(60), QFileDevice::FileModificationTime));
        newest.close();
        const QVariantList files = backend.cardFiles();
        QCOMPARE(files.size(), 2);
        QCOMPARE(files[0].toMap()["name"].toString(), QString("empty.vcf"));
        QCOMPARE(files[0].toMap()["folder"].toString(), QString("~"));
        QCOMPARE(files[1].toMap()["name"].toString(), QString("people.VCF"));
        QCOMPARE(files[1].toMap()["folder"].toString(), QString("Downloads/old phone"));

        tap("importButton");
        QTRY_VERIFY(find("cardFile1"));
        tap("cardFile1");
        QTRY_COMPARE(book.entries().size(), 3);
        QCOMPARE(backend.notice(), QString("3 contacts imported"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        // A file without contacts says so and changes nothing.
        tap("importButton");
        tap("cardFile0");
        QTRY_VERIFY(backend.error().contains("empty.vcf"));
        QCOMPARE(book.entries().size(), 3);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        ContactBook book(dir.path() + "/contacts");
        FakeLauncher launcher;
        Backend backend(&book, &launcher);
        QVERIFY(write(dir.path() + "/in.vcf", TwoCards));
        QCOMPARE(backend.importPath(dir.path() + "/in.vcf"), 3);
        backend.clearNotice();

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

        auto *list = item(window->contentItem(), "contacts");
        QVERIFY(list);
        QTRY_COMPARE(list->property("count").toInt(), 3);

        // Down and Enter open the first contact; C calls it, M texts it.
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        auto *name = item(window->contentItem(), "contactName");
        QVERIFY(name);
        QTRY_COMPARE(name->property("text").toString(), QString("Ada Lovelace"));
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
                QVERIFY(view.contains(bounds("editButton")) && view.contains(bounds("detailsPage")));
                QCOMPARE(item(window->contentItem(), "listPage")->isVisible(), size.width() >= 720);
                QCOMPARE(item(window->contentItem(), "paneDivider")->isVisible(), size.width() >= 720);
                if (size.width() >= 720) {
                    const auto line = bounds("paneDivider");
                    QCOMPARE(line.top(), bounds("listPage").top());
                    QCOMPARE(line.bottom(), bounds("listPage").bottom());
                    QCOMPARE(line.left(), bounds("listPage").right());
                    QCOMPARE(line.right(), bounds("detailsPage").left());
                    QVERIFY(line.width() >= 2);
                    QVERIFY(view.contains(bounds("contacts")));
                    QVERIFY(!bounds("contacts").intersects(bounds("detailsPage")));
                }
                QCOMPARE(name->property("text").toString(), QString("Ada Lovelace"));
            }
        }
        window->resize(432, 768);
        QTest::qWait(45);

        QTest::keyClick(window, 'C');
        QTest::keyClick(window, 'M');
        QCOMPARE(launcher.calls, QStringList{"05555550110"});
        QCOMPARE(launcher.messages, QStringList{"05555550110"});

        // Phone has no recording of a call with Ada, and then two.
        auto *recordings = item(window->contentItem(), "contactRecordings");
        QVERIFY(recordings && !recordings->isVisible());
        QCOMPARE(launcher.asked.last(), QString("05555550110"));
        launcher.count = 2;
        backend.recount();
        QTRY_VERIFY(recordings->isVisible() && recordings->height() > 40);
        QTest::qWait(30);
        QTest::mouseClick(window, Qt::LeftButton, {}, recordings->mapToScene(recordings->boundingRect().center()).toPoint());
        QCOMPARE(launcher.shown, QStringList{"05555550110"});

        // E edits it: a new first name, saved with Ctrl+S, shows at once.
        QTest::keyClick(window, 'E');
        auto *given = item(window->contentItem(), "givenField");
        QVERIFY(given);
        QTRY_VERIFY(given->isVisible());
        QCOMPARE(given->property("text").toString(), QString("Ada"));
        given->setProperty("text", "Augusta Ada");
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier);
        QTRY_COMPARE(name->property("text").toString(), QString("Augusta Ada Lovelace"));
        QCOMPARE(book.nameFor("05555550110"), QString("Augusta Ada Lovelace"));
        QCOMPARE(backend.total(), 3);

        // Esc goes back to the list; N adds a contact.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(item(window->contentItem(), "listPage")->isVisible());
        QTest::keyClick(window, 'N');
        QTRY_VERIFY(given->isVisible());
        QCOMPARE(given->property("text").toString(), QString());
        QTest::keyClick(window, Qt::Key_Escape); // leaves the field
        QTest::keyClick(window, Qt::Key_Escape); // leaves the editor
        QTRY_VERIFY(item(window->contentItem(), "listPage")->isVisible());

        // Another app's Add: a new contact holding the number, ready to name.
        QMetaObject::invokeMethod(window, "startNew", Q_ARG(QVariant, QString("05555550199")));
        auto *number = item(window->contentItem(), "phone0");
        QVERIFY(number);
        QTRY_COMPARE(number->property("text").toString(), QString("05555550199"));
        QVERIFY(given->hasActiveFocus());
        given->setProperty("text", "Grace");
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier);
        QTRY_COMPARE(book.nameFor("+905555550199"), QString("Grace"));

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

QTEST_MAIN(ContactsTests)
#include "contacts_tests.moc"
