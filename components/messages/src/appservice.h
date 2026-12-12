#pragma once

#include <QObject>
#include <QStringList>

// org.omarchy.MessagesApp: the messages window's one name on the session
// bus. The first window takes it; a second start asks the first to show
// itself (with a conversation, when given a number) and quits. The contacts
// app calls Open for its Message button, and the bus starts the window when
// none is open (share/org.omarchy.MessagesApp.service).
class AppService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.omarchy.MessagesApp")

public:
    using QObject::QObject;

    // False when another window already has the name; it has been asked to
    // show, with this number's conversation when one is given.
    bool claim(const QString &number = QString());
    // The number a start was given, if any: `messages NUMBER` or an sms: link.
    static QString numberFrom(const QStringList &arguments);

public slots:
    Q_SCRIPTABLE void Show();
    // Shows the window with the conversation with this number open.
    Q_SCRIPTABLE void Open(const QString &number);

signals:
    void showRequested();
    void openRequested(const QString &number);
};
