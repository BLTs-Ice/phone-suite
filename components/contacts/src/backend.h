#pragma once

#include <QObject>
#include <QUrl>
#include <QVariantMap>

#include "contactbook.h"
#include "rowsmodel.h"
#include "simimport.h"

class FilePicker;
class Launcher;

// What the window shows and does: the list (filtered by the search), one
// contact's details, saving, deleting, importing, and calling or texting.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject *contacts READ contacts CONSTANT)
    Q_PROPERTY(QObject *sim READ sim CONSTANT)
    Q_PROPERTY(int total READ total NOTIFY totalChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
    // How many calls with the open contact are recorded.
    Q_PROPERTY(bool calling READ calling CONSTANT)
    Q_PROPERTY(int recorded READ recorded NOTIFY recordedChanged)

public:
    // The account the phone's own contacts are kept in.
    static constexpr auto Account = "phone";

    Backend(ContactBook *book, Launcher *launcher, FilePicker *picker = nullptr, QObject *parent = nullptr,
            SimImport *sim = nullptr, bool calling = true);

    QObject *contacts() { return &m_rows; }
    QObject *sim() { return m_sim; }
    int total() const { return m_book->entries().size(); }
    QString filter() const { return m_filter; }
    void setFilter(const QString &filter);
    QString error() const { return m_error; }
    QString notice() const { return m_notice; }
    bool calling() const { return m_calling; }
    int recorded() const { return m_recorded; }

    // A contact as the details and the editor show it: key, name, given,
    // family, phones and emails ({type, value, display}), organization,
    // birthday, note. Empty when there is no such contact.
    Q_INVOKABLE QVariantMap contact(const QString &key) const;
    // Returns an in-memory preview. Only save() can change the address book.
    Q_INVOKABLE QString photoFromFile(const QUrl &url) const;
    Q_INVOKABLE QVariantList photoFolders() const;
    // Saves what the editor holds (an empty key adds a contact); the saved
    // contact's key, or empty and error() when it can't be saved.
    Q_INVOKABLE QString save(const QVariantMap &fields);
    Q_INVOKABLE bool remove(const QString &key);
    Q_INVOKABLE bool call(const QString &number);
    Q_INVOKABLE bool message(const QString &number);
    // The open contact's phones, for recorded.
    Q_INVOKABLE void countRecordings(const QVariantList &phones);
    Q_INVOKABLE bool showRecordings();
    // Asks for a .vcf file and adds its contacts. filesRequested() where the
    // desktop has no file chooser: the window then shows cardFiles().
    Q_INVOKABLE void importFile();
    // The .vcf files in the home folder, Downloads, Documents and on plugged-in
    // disks, newest first: {path, name, folder}.
    Q_INVOKABLE QVariantList cardFiles() const;
    // Adds the contacts in this file; how many were new, or -1.
    Q_INVOKABLE int importPath(const QString &path);
    Q_INVOKABLE void clearError();
    Q_INVOKABLE void clearNotice();

public slots:
    // Asks Phone again.
    void recount();

signals:
    void totalChanged();
    void filterChanged();
    void errorChanged();
    void noticeChanged();
    void recordedChanged();
    void filesRequested();

private:
    void reload();
    void fail(const QString &message);
    void tell(const QString &message);

    ContactBook *m_book;
    Launcher *m_launcher;
    FilePicker *m_picker;
    SimImport *m_sim;
    const bool m_calling;
    RowsModel m_rows;
    QString m_filter;
    QString m_error;
    QString m_notice;
    QStringList m_numbers;
    int m_recorded = 0;
};
