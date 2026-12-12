#include "controls.h"
#include "phoneclient.h"

#include <QDBusConnection>
#include <QTimer>
#include <QtTest>

class ControlTests : public QObject {
    Q_OBJECT

private slots:
    void workerAndWindowUseTheSameState() {
        QDBusConnection bus = QDBusConnection::sessionBus();
        QVERIFY(bus.registerService("org.omarchy.PhoneApp"));
        Voice::Mode mode;
        std::unique_ptr<Voice::Controls> worker;
        QTimer pump;
        connect(&pump, &QTimer::timeout, this, [&] { if (worker) worker->service(); });
        pump.start(3);
        int applied = 0, confirmed = 0;
        const auto apply = [&](Voice::Mode next) {
            mode = next;
            ++applied;
            return true;
        };
        const auto reply = [&](bool ok, const QString &) {
            QVERIFY(ok);
            ++confirmed;
        };
        DBusPhoneClient client;
        for (int id : {7, 256, 256}) {
            mode = {};
            worker = std::make_unique<Voice::Controls>(id, mode, apply);
            QTRY_COMPARE(client.voice().id, id);
            QVERIFY(!client.voice().speaker && !client.voice().muted);
            const int before = applied;
            client.setAudio(id+1, PhoneClient::Control::Mute, true, reply);
            QVERIFY(!client.voice().pending);
            client.setAudio(id, PhoneClient::Control::Mute, true, reply);
            client.setAudio(id, PhoneClient::Control::Mute, false, reply);
            QVERIFY(client.voice().pending && !client.voice().muted);
            QTRY_VERIFY(client.voice().muted && !client.voice().pending);
            QCOMPARE(applied, before+1);
            client.setAudio(id, PhoneClient::Control::Speaker, true, reply);
            QTRY_VERIFY(client.voice().speaker);
            QVERIFY(client.voice().muted && mode.muted && mode.speaker);
            QCOMPARE(confirmed, before+2);
            DBusPhoneClient reopened;
            QTRY_COMPARE(reopened.voice().id, id);
            QVERIFY(reopened.voice().muted && reopened.voice().speaker);
            worker.reset();
            QTRY_COMPARE(client.voice().id, -1);
            QVERIFY(!client.voice().muted && !client.voice().speaker);
        }
        QVERIFY(bus.unregisterService("org.omarchy.PhoneApp"));
    }
};

QTEST_GUILESS_MAIN(ControlTests)
#include "control_tests.moc"
