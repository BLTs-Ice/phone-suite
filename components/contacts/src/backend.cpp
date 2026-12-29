#include "backend.h"

#include <QCollator>
#include <QDBusConnection>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QMap>
#include <QPointer>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>

#include "contactdetails.h"
#include "filepicker.h"
#include "launcher.h"
#include "phonenumber.h"

namespace {

QList<Contact::Field> fieldsIn(const QVariant &value) {
    QList<Contact::Field> out;
    for (const QVariant &item : value.toList()) {
        const QVariantMap map = item.toMap();
        const QString text = map.value("value").toString().trimmed();
        if (!text.isEmpty())
            out << Contact::Field{map.value("type").toString(), text};
    }
    return out;
}

// The letter a name is filed under: its first letter, or # for a number or a
// sign.
QString sectionOf(const QString &name) {
    const QString first = name.left(1);
    return first.isEmpty() || !first.at(0).isLetter() ? QStringLiteral("#") : QLocale().toUpper(first);
}

} // namespace

Backend::Backend(ContactBook *book, Launcher *launcher, FilePicker *picker, QObject *parent, SimImport *sim, bool calling)
    : QObject(parent), m_book(book), m_launcher(launcher), m_picker(picker),
      m_sim(sim ? sim : new SimImport(book, "/run/cellular", "/usr/bin/cellular", this)),
      m_calling(calling), m_rows({"key", "name", "detail", "section", "photo"}, "key") {
    ContactPhoto::registerType();
    connect(m_sim, &SimImport::imported, this, [this](int count, const QString &error) {
        if (!error.isEmpty())
            fail(error);
        if (count || error.isEmpty())
            tell(tr("%Ln contacts imported", nullptr, count));
    });
    connect(m_book, &ContactBook::changed, this, &Backend::reload);
    if (m_picker) {
        connect(m_picker, &FilePicker::selected, this, [this](const QUrl &url) { importPath(url.toLocalFile()); });
        connect(m_picker, &FilePicker::failed, this, &Backend::fail);
        connect(m_picker, &FilePicker::unavailable, this, &Backend::filesRequested);
    }
    if (m_calling)
        QDBusConnection::sessionBus().connect("org.omarchy.Phone", "/org/omarchy/Phone", "org.omarchy.Phone",
                                          "RecordingsChanged", this, SLOT(recount()));
    reload();
}

void Backend::reload() {
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    QList<const ContactBook::Entry *> shown;
    const QString filter = m_filter.trimmed();
    const QString digits = PhoneNumber::key(filter);
    for (const ContactBook::Entry &entry : m_book->entries()) {
        const Contact &c = entry.contact;
        bool match = filter.isEmpty() || c.displayName().contains(filter, Qt::CaseInsensitive)
                     || c.organization.contains(filter, Qt::CaseInsensitive);
        for (const Contact::Field &email : c.emails)
            match = match || email.value.contains(filter, Qt::CaseInsensitive);
        // A number matches however it is written: by its digits.
        if (!match && filter.size() >= 3 && !digits.isEmpty()) {
            QString bare = digits;
            bare.remove(QRegularExpression("^\\+?(90)?0?"));
            for (const Contact::Field &phone : c.phones)
                match = match || PhoneNumber::key(phone.value).contains(bare);
        }
        if (match)
            shown << &entry;
    }
    std::sort(shown.begin(), shown.end(), [&collator](const auto *a, const auto *b) {
        const QString x = a->contact.displayName(), y = b->contact.displayName();
        // Names before numbers and signs, as a phone files them.
        const bool xl = sectionOf(x) != "#", yl = sectionOf(y) != "#";
        return xl != yl ? xl : collator.compare(x, y) < 0;
    });
    QList<QVariantMap> rows;
    for (const ContactBook::Entry *entry : shown) {
        const Contact &c = entry->contact;
        const QString name = c.displayName();
        QString detail = c.organization;
        if (detail.isEmpty() && !c.phones.isEmpty())
            detail = PhoneNumber::display(PhoneNumber::key(c.phones.first().value));
        rows << QVariantMap{{"key", entry->key()}, {"name", name}, {"detail", detail},
                            {"section", sectionOf(name)}, {"photo", ContactPhoto::property(c)}};
    }
    m_rows.setRows(rows);
    emit totalChanged();
}

void Backend::setFilter(const QString &filter) {
    if (filter == m_filter)
        return;
    m_filter = filter;
    emit filterChanged();
    reload();
}

QVariantMap Backend::contact(const QString &key) const {
    return contactDetails(m_book->find(key));
}

QString Backend::photoFromFile(const QUrl &url) const {
    return url.isLocalFile() && url.host().isEmpty() ? ContactPhoto::fromFile(url.toLocalFile()) : QString();
}

QVariantList Backend::photoFolders() const {
    QVariantList folders;
    QStringList seen;
    auto add = [&](const QString &name, const QString &path) {
        if (!path.isEmpty() && QDir(path).exists() && !seen.contains(path)) {
            seen << path;
            folders << QVariantMap{{"label", name}, {"url", QUrl::fromLocalFile(path)}};
        }
    };
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (!pictures.isEmpty())
        add(tr("Camera"), pictures + "/Omacam");
    add(tr("Pictures"), pictures);
    add(tr("Downloads"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    add(tr("Files"), QDir::homePath());
    return folders;
}

QString Backend::save(const QVariantMap &fields) {
    Contact contact;
    QString account = Account;
    const QString key = fields.value("key").toString();
    if (const ContactBook::Entry *entry = m_book->find(key)) {
        contact = entry->contact;
        account = entry->account;
    } else if (!key.isEmpty()) {
        fail(tr("This contact is no longer available"));
        return {};
    }
    if (fields.contains("photo") && !ContactPhoto::replace(contact, fields.value("photo").toString())) {
        fail(tr("Could not read this photo"));
        return {};
    }
    const QString given = fields.value("given").toString().trimmed();
    const QString family = fields.value("family").toString().trimmed();
    // Editing a photo alone must not replace a custom formatted name.
    const QString oldGiven = contact.given.isEmpty() && contact.family.isEmpty()
                               ? contact.displayName() : contact.given;
    if (given != oldGiven || family != contact.family) {
        contact.given = given;
        contact.family = family;
        contact.name = QStringList{given, family}.join(' ').trimmed();
    }
    contact.phones = fieldsIn(fields.value("phones"));
    contact.emails = fieldsIn(fields.value("emails"));
    contact.organization = fields.value("organization").toString().trimmed();
    contact.birthday = fields.value("birthday").toString().trimmed();
    contact.note = fields.value("note").toString().trimmed();
    if (contact.name.isEmpty() && contact.organization.isEmpty() && contact.phones.isEmpty()
        && contact.emails.isEmpty()) {
        fail(tr("Give the contact a name or a number"));
        return {};
    }
    if (!m_book->save(account, contact)) {
        fail(m_book->error());
        return {};
    }
    return account + '/' + contact.uid;
}

bool Backend::remove(const QString &key) {
    if (!m_book->remove(key)) {
        fail(m_book->error().isEmpty() ? tr("Can't delete the contact") : m_book->error());
        return false;
    }
    return true;
}

void Backend::countRecordings(const QVariantList &phones) {
    if (!m_calling)
        return;
    QStringList numbers;
    for (const QVariant &phone : phones)
        numbers << phone.toMap().value("value").toString();
    if (numbers != std::exchange(m_numbers, numbers) && m_recorded) {
        m_recorded = 0;
        emit recordedChanged();
    }
    recount();
}

void Backend::recount() {
    const auto show = [this, numbers = m_numbers](int count) {
        // Another contact may be open by the time of the answer.
        if (numbers != m_numbers || count == m_recorded)
            return;
        m_recorded = count;
        emit recordedChanged();
    };
    if (!m_launcher || m_numbers.isEmpty())
        show(0);
    else
        m_launcher->recordings(m_numbers, [self = QPointer<Backend>(this), show](int count) {
            if (self)
                show(count);
        });
}

bool Backend::showRecordings() {
    if (!m_calling)
        return false;
    if (!m_launcher || !m_launcher->showRecordings(m_numbers)) {
        fail(tr("Can't reach the phone app"));
        return false;
    }
    return true;
}

bool Backend::call(const QString &number) {
    if (!m_calling)
        return false;
    if (!m_launcher || !m_launcher->call(number)) {
        fail(tr("Can't reach the phone app"));
        return false;
    }
    return true;
}

bool Backend::message(const QString &number) {
    if (!m_launcher || !m_launcher->message(number)) {
        fail(tr("Can't reach the messages app"));
        return false;
    }
    return true;
}

void Backend::importFile() {
    if (m_picker)
        m_picker->openVCard();
    else
        emit filesRequested();
}

QVariantList Backend::cardFiles() const {
    const QString home = QDir::cleanPath(QDir::homePath());
    QMap<QString, QFileInfo> found;
    const auto look = [&](const QString &folder, QDirIterator::IteratorFlags flags) {
        QDirIterator files(folder, QDir::Files | QDir::Readable | QDir::NoSymLinks, flags);
        // A limit, so that a huge disk cannot hold up the window.
        for (int seen = 0; seen < 20000 && files.hasNext(); ++seen) {
            files.next();
            const QString suffix = files.fileInfo().suffix().toLower();
            if (suffix == "vcf" || suffix == "vcard")
                found.insert(files.filePath(), files.fileInfo());
        }
    };
    look(home, QDirIterator::NoIteratorFlags);
    for (const QString &folder : {QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                  QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
                                  "/run/media/" + qEnvironmentVariable("USER")})
        if (!folder.isEmpty() && QDir::cleanPath(folder) != home)
            look(folder, QDirIterator::Subdirectories);
    QList<QFileInfo> files = found.values();
    std::stable_sort(files.begin(), files.end(), [](const QFileInfo &a, const QFileInfo &b) {
        return a.lastModified() > b.lastModified();
    });
    QVariantList list;
    for (const QFileInfo &file : files) {
        const QString folder = QDir(home).relativeFilePath(file.path());
        list << QVariantMap{{"path", file.filePath()}, {"name", file.fileName()},
                            {"folder", folder == "." ? "~" : folder.startsWith("..") ? file.path() : folder}};
    }
    return list;
}

int Backend::importPath(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        fail(tr("Can't read %1").arg(path));
        return -1;
    }
    const QString text = QString::fromUtf8(file.readAll());
    if (VCard::parse(text).isEmpty()) {
        fail(tr("No contacts in %1").arg(path));
        return -1;
    }
    const int added = m_book->import(Account, text);
    if (!m_book->error().isEmpty()) {
        fail(m_book->error());
        return -1;
    }
    tell(added == 0 ? tr("Every contact in the file is already here") : tr("%Ln contacts imported", nullptr, added));
    return added;
}

void Backend::fail(const QString &message) {
    m_error = message;
    emit errorChanged();
}

void Backend::tell(const QString &message) {
    m_notice = message;
    emit noticeChanged();
}

void Backend::clearError() {
    if (m_error.isEmpty())
        return;
    m_error.clear();
    emit errorChanged();
}

void Backend::clearNotice() {
    if (m_notice.isEmpty())
        return;
    m_notice.clear();
    emit noticeChanged();
}
