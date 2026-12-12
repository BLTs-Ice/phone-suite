#pragma once

#include <QString>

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
};

// Over the session bus: org.omarchy.PhoneApp.Call and
// org.omarchy.MessagesApp.Open; the bus starts an app that isn't running.
class DBusLauncher : public Launcher {
public:
    bool call(const QString &number) override;
    bool message(const QString &number) override;
};
