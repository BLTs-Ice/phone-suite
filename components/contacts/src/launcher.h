#pragma once

#include <QStringList>
#include <functional>

// Hands a number to the phone or messages app. The apps own calling and
// texting (the emergency rule, the call screen, the agent); contacts only
// says whom.
class Launcher {
public:
    virtual ~Launcher() = default;
    // Calls the number at once and shows the call screen.
    virtual bool call(const QString &number) = 0;
    // Opens the conversation with the number.
    virtual bool message(const QString &number) = 0;
    // How many calls with these numbers Phone has recorded. None without it.
    virtual void recordings(const QStringList &numbers, std::function<void(int count)> done) = 0;
    // Shows them in Phone, which plays them.
    virtual bool showRecordings(const QStringList &numbers) = 0;
};

// Over the session bus: org.omarchy.PhoneApp.Call and ShowRecordings, and
// org.omarchy.MessagesApp.Open; the bus starts an app that isn't running. The
// phone agent counts the recordings.
class DBusLauncher : public Launcher {
public:
    bool call(const QString &number) override;
    bool message(const QString &number) override;
    void recordings(const QStringList &numbers, std::function<void(int count)> done) override;
    bool showRecordings(const QStringList &numbers) override;
};
