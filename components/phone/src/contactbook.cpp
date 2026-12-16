#include "contactbook.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

#include "phonenumber.h"

// A contact is the same as another when its name and numbers are.
QString ContactBook::fingerprint(const Contact &contact) {
    QStringList numbers;
    for (const Contact::Field &phone : contact.phones)
        numbers << PhoneNumber::key(phone.value);
    numbers.sort();
    return contact.displayName().toCaseFolded() + '|' + numbers.join(',');
}

ContactBook::ContactBook(const QString &root, QObject *parent)
    : QObject(parent),
      m_root(root.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/contacts" : root) {
    // A sync or an import writes many files at once: read them once, after.
    m_settle.setSingleShot(true);
    m_settle.setInterval(200);
    connect(&m_settle, &QTimer::timeout, this, &ContactBook::reload);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_settle, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_settle, qOverload<>(&QTimer::start));
    reload();
}

void ContactBook::reload() {
    m_entries.clear();
    m_names.clear();
    const QDir root(m_root);
    for (const QString &account : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QDir dir(root.filePath(account));
        for (const QFileInfo &info : dir.entryInfoList({"*.vcf"}, QDir::Files, QDir::Name)) {
            QFile file(info.filePath());
            if (!file.open(QIODevice::ReadOnly))
                continue;
            const QList<Contact> cards = VCard::parse(QString::fromUtf8(file.readAll()));
            if (cards.isEmpty())
                continue;
            Entry entry{account, info.filePath(), cards.first()};
            // A card without a UID is known by its file's name.
            if (entry.contact.uid.isEmpty())
                entry.contact.uid = info.completeBaseName();
            for (const Contact::Field &phone : entry.contact.phones) {
                const QString key = PhoneNumber::key(phone.value);
                if (!key.isEmpty() && !m_names.contains(key))
                    m_names.insert(key, entry.contact.displayName());
            }
            m_entries << entry;
        }
    }
    watch();
    emit changed();
}

void ContactBook::watch() {
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());
    // The nearest folder that exists, so a book made later is still seen.
    QString path = m_root;
    while (!QFileInfo::exists(path) && path != QDir(path).absoluteFilePath(".."))
        path = QFileInfo(path).absolutePath();
    QStringList paths{path};
    const QDir root(m_root);
    for (const QString &account : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        paths << root.filePath(account);
    m_watcher.addPaths(paths);
}

const ContactBook::Entry *ContactBook::find(const QString &key) const {
    for (const Entry &entry : m_entries)
        if (entry.key() == key)
            return &entry;
    return nullptr;
}

QString ContactBook::nameFor(const QString &number) const {
    return m_names.value(PhoneNumber::key(number));
}

QString ContactBook::fileFor(const QString &account, const QString &uid) const {
    // A UID may be a URN or carry slashes; the file name keeps what is safe.
    QString name = uid;
    name.replace(QRegularExpression("[^A-Za-z0-9._-]"), "_");
    return QDir(m_root).filePath(account + '/' + name + ".vcf");
}

bool ContactBook::save(const QString &account, Contact &contact) {
    if (!write(account, contact))
        return false;
    reload();
    return true;
}

bool ContactBook::write(const QString &account, Contact &contact) {
    m_error.clear();
    if (contact.uid.isEmpty())
        contact.uid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const Entry *existing = find(account + '/' + contact.uid);
    const QString path = existing ? existing->file : fileFor(account, contact.uid);
    // The book is private: its folders are the user's alone.
    for (const QString &dir : {m_root, QFileInfo(path).absolutePath()}) {
        if (!QDir().mkpath(dir)) {
            m_error = tr("Can't create %1").arg(dir);
            return false;
        }
        QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    const QByteArray data = VCard::write(contact).toUtf8();
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        || file.write(data) != data.size() || !file.commit()) {
        m_error = tr("Can't save the contact: %1").arg(file.errorString());
        return false;
    }
    return true;
}

bool ContactBook::remove(const QString &key) {
    m_error.clear();
    const Entry *entry = find(key);
    if (!entry)
        return false;
    if (!QFile::remove(entry->file)) {
        m_error = tr("Can't delete the contact");
        return false;
    }
    reload();
    return true;
}

int ContactBook::import(const QString &account, const QString &text) {
    return importCards(account, VCard::parse(text));
}

int ContactBook::importCards(const QString &account, const QList<Contact> &cards) {
    m_error.clear();
    QSet<QString> known;
    for (const Entry &entry : m_entries)
        if (entry.account == account)
            known.insert(fingerprint(entry.contact));
    int added = 0;
    // Only read the directory once after a batch, including partial writes.
    for (Contact card : cards) {
        if (card.displayName().isEmpty() || known.contains(fingerprint(card)))
            continue;
        // A card from elsewhere keeps its content but gets its own UID here,
        // so importing the same file into two accounts can't collide.
        card.uid.clear();
        if (!write(account, card))
            break;
        known.insert(fingerprint(card));
        ++added;
    }
    reload();
    return added;
}
