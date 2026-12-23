#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QString>
#include <functional>

struct ModemRequest {
    enum Operation { Dial, Answer, HangUp, Dtmf, SendSms, ReadSms, AckSms, SimStatus };
    Operation operation;
    // The number, the tones, the call to end, the SMS destination or its record.
    QString argument = {};
    QString body = {}; // unencoded text for SendSms
};

struct ModemReply {
    bool ok = false;
    QString text;      // the result, or the reason in the provider's own words
    QString code;      // the provider's stable name for the error, if it has one
    QJsonValue result; // what the request returns, if it returns anything

    // The request never left, or nobody knows what became of it. A request
    // that costs money must not be repeated by itself after the second one.
    static QString notSent() { return QStringLiteral("link-not-sent"); }
    static QString noAnswer() { return QStringLiteral("link-no-answer"); }
};

// The agent owns history, message durability and presentation. An adapter
// owns the transport, wire encoding, subscriptions and reconnect policy.
class Modem : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    using Reply = std::function<void(const ModemReply &reply)>;
    virtual void start() = 0;
    virtual bool connected() const = 0;
    // The provider reports everything there is on this connection: its status,
    // the SIM, the calls and the waiting messages, up to ready(), and then each
    // change. An older one reports only calls, new messages and the SIM.
    virtual bool complete() const = 0;
    virtual void send(const ModemRequest &request, Reply reply, int timeoutMs = 90000) = 0;

signals:
    void connectedChanged(bool connected);
    void callEvent(const QJsonObject &event);
    void simEvent(const QJsonObject &event);
    void smsRecord(const QString &name);
    void statusEvent(const QJsonObject &status);
    // A call that was not reported up to now is over.
    void ready();
};
