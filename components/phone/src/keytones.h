#pragma once

#include <QHash>
#include <QObject>

class QProcess;

// The keypad's sound, as on any phone: each key plays its DTMF pair of
// tones on the speaker for a moment. Only here: the tones the other side
// hears during a call are the modem's (SendDtmf).
class KeyTones : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;
    ~KeyTones() override;

    // A digit, '*' or '#'; anything else is silent. A key pressed while the
    // last one still sounds cuts it short.
    virtual void play(const QString &key);

    // The key's tone: its row and column frequencies (697-941 and
    // 1209-1477 Hz), 150 ms, as a 16-bit mono WAV.
    static QByteArray wave(const QString &key);

private:
    QString file(const QString &key);

    QProcess *m_player = nullptr;
    QHash<QString, QString> m_files;
};
