#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <functional>

struct ModemRequest {
    enum Operation { Dial, Answer, HangUp, Dtmf, SendSms, AckSms };
    Operation operation;
    QString argument = {}; // dialled number, tones, SMS destination or spool record
    QString body = {};     // unencoded text for SendSms
};

// The agent owns history, message durability and presentation. An adapter
// owns the transport, wire encoding, subscriptions and reconnect policy.
class Modem : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    using Reply = std::function<void(bool ok, const QString &text)>;
    virtual void start() = 0;
    virtual bool connected() const = 0;
    virtual void send(const ModemRequest &request, Reply reply, int timeoutMs = 90000) = 0;

signals:
    void connectedChanged(bool connected);
    void callEvent(const QJsonObject &event);
    void simEvent(const QJsonObject &event);
    void smsRecord(const QString &name);
};
