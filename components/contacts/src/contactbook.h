#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QTimer>

#include "vcard.h"

// The address book: one folder per account under the contacts folder
// (~/.local/share/contacts/<account>/), one vCard file per contact. The
// contacts app edits it; the phone and messages apps read it for names.
// Shared, byte for byte, by the three apps.
class ContactBook : public QObject {
    Q_OBJECT

public:
    struct Entry {
        QString account;
        QString file; // its path
        Contact contact;
        // "account/uid", unique across accounts.
        QString key() const { return account + '/' + contact.uid; }
    };

    // root: the contacts folder; empty means ~/.local/share/contacts.
    explicit ContactBook(const QString &root = QString(), QObject *parent = nullptr);

    QString root() const { return m_root; }
    const QList<Entry> &entries() const { return m_entries; }
    const Entry *find(const QString &key) const;

    // The name of whoever has this number, or empty.
    QString nameFor(const QString &number) const;

    // Writes the contact into the account, a new one when it has no uid yet
    // (it is given one); false and error() when the file can't be written.
    bool save(const QString &account, Contact &contact);
    bool remove(const QString &key);
    // Adds every card in this vCard text to the account, skipping one that is
    // already there (same name and numbers). Returns how many were added.
    int import(const QString &account, const QString &text);
    int importCards(const QString &account, const QList<Contact> &cards);
    static QString fingerprint(const Contact &contact);
    QString error() const { return m_error; }

public slots:
    void reload();

signals:
    void changed();

private:
    bool write(const QString &account, Contact &contact);
    void watch();
    QString fileFor(const QString &account, const QString &uid) const;

    QString m_root;
    QList<Entry> m_entries;
    QHash<QString, QString> m_names; // PhoneNumber::key -> name
    QFileSystemWatcher m_watcher;
    QTimer m_settle;
    QString m_error;
};
