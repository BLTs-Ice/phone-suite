#pragma once

#include <QObject>
#include <QString>
#include <functional>
#include "radiostatus.h"

// The phone agent (org.omarchy.Phone on the session bus), as the apps use
// it. Every call is asynchronous, and an answer arrives through its callback.
// The interface is abstract so tests can stand in for the agent.
class PhoneClient : public QObject {
    Q_OBJECT

public:
    using Done = std::function<void(bool ok, const QString &error)>;
    using QObject::QObject;
    RadioStatus radio{RadioStatus::Calls};
    enum class Control { Mute, Speaker };
    struct Voice {
        int id = -1;
        bool muted = false, speaker = false, pending = false;
    };

    // Whether the agent is on the bus.
    virtual bool available() const = 0;
    Voice voice() const { return m_voice; }
    virtual void setAudio(int id, Control control, bool on, Done done) = 0;
    virtual void sendSms(const QString &number, const QString &text, Done done) = 0;
    virtual void retrySms(qlonglong id, Done done) = 0;
    virtual void markRead(const QString &peer) = 0;
    virtual void dial(const QString &number, Done done) = 0;
    virtual void answer(Done done) = 0;
    virtual void hangUp(int id, Done done) = 0;
    virtual void sendDtmf(const QString &digits, Done done) = 0;
    // The calls in progress as the agent's JSON: [{id, direction, state, number}].
    virtual void calls(std::function<void(const QString &json)> done) = 0;
    // Recordings: the state as the agent's JSON (Agent::RecordingState), empty
    // from an agent that has none.
    virtual void recordingState(std::function<void(const QString &json)> done) = 0;
    virtual void setRecording(int id, bool on, Done done) = 0;
    virtual void deleteRecording(qlonglong id, Done done) = 0;

signals:
    void availableChanged();
    void voiceChanged();
    void messagesChanged(qlonglong id);
    void callStateChanged(int id, const QString &direction, const QString &state, const QString &number);
    void recordingChanged(const QString &state);
    void recordingsChanged();

protected:
    void setVoice(Voice state) {
        m_voice = state;
        emit voiceChanged();
    }

private:
    Voice m_voice;
};

class DBusPhoneClient : public PhoneClient {
    Q_OBJECT

public:
    explicit DBusPhoneClient(QObject *parent = nullptr);

    bool available() const override { return m_available; }
    void setAudio(int id, Control control, bool on, Done done) override;
    void sendSms(const QString &number, const QString &text, Done done) override;
    void retrySms(qlonglong id, Done done) override;
    void markRead(const QString &peer) override;
    void dial(const QString &number, Done done) override;
    void answer(Done done) override;
    void hangUp(int id, Done done) override;
    void sendDtmf(const QString &digits, Done done) override;
    void calls(std::function<void(const QString &json)> done) override;
    void recordingState(std::function<void(const QString &json)> done) override;
    void setRecording(int id, bool on, Done done) override;
    void deleteRecording(qlonglong id, Done done) override;

private:
    void call(const QString &method, const QVariantList &arguments, Done done);
    void read(const QString &method, const QString &otherwise, std::function<void(const QString &)> done);
    void attachVoice(const QString &owner);
    void voiceRequest(const QString &method, const QVariantList &arguments = {}, Done done = {});

    bool m_available = false;
    QString m_worker;
};
