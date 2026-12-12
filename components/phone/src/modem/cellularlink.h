#pragma once

#include <QByteArray>
#include <QTimer>
#include "modem.h"

class QLocalSocket;

// One persistent subscription and one short connection per command.
// A service can expose these on one socket or on two different endpoints.
class CellularLink final : public Modem {
    Q_OBJECT

public:
    explicit CellularLink(const QString &control, const QString &events = {}, QObject *parent = nullptr);

    void start() override;
    bool connected() const override { return m_connected; }

    // Sends one command; reply gets "ok …"'s text or the service's error.
    // Commands can take a minute (an SMS waits for the network).
    void send(const ModemRequest &request, Reply reply, int timeoutMs = 90000) override;

private:
    void openEvents();
    void readEvents();
    void lost();

    QString m_control, m_eventPath;
    QLocalSocket *m_events = nullptr;
    QByteArray m_buffer;
    bool m_confirmed = false;
    bool m_connected = false;
    // Waits before reconnecting after the service went away (a restart, a
    // modem reset); not a poll: nothing runs while the connection is up.
    QTimer m_retry;
};
