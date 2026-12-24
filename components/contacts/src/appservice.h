#pragma once

#include <QObject>
#include <QStringList>

// org.omarchy.ContactsApp: the contacts window's one name on the session bus.
// The first window takes it; a second start asks the first to show itself and
// quits. The phone and messages apps call Add to save a number they don't
// know, and the bus starts the window when none is open
// (share/org.omarchy.ContactsApp.service).
class AppService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.omarchy.ContactsApp")

public:
    using QObject::QObject;

    // False when another window already has the name; it has been asked to
    // import these files and to show.
    bool claim(const QStringList &files = {});
    // The vCard files among the arguments, as absolute paths.
    static QStringList filesFrom(const QStringList &arguments);

public slots:
    Q_SCRIPTABLE void Show();
    // Shows the window with a new contact holding this number, to name and save.
    Q_SCRIPTABLE void Add(const QString &number);
    Q_SCRIPTABLE void Edit(const QString &key);
    // Adds the contacts in this vCard file.
    Q_SCRIPTABLE void Import(const QString &path);

signals:
    void showRequested();
    void addRequested(const QString &number);
    void editRequested(const QString &key);
    void importRequested(const QString &path);
};
