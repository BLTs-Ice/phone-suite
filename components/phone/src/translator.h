#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonValue>
#include <QLocale>
#include <QReadWriteLock>
#include <QTimer>
#include <QTranslator>
#include <QVariantList>

// Follows the language picked under Omarchy's Setup > Region > Language, unless
// the user picked one for this app in its settings. Catalogs are
// flat JSON objects from English source text to translation, one per Omarchy
// language code (i18n/da.json, i18n/pt-BR.json), so QML keeps plain
// qsTr("Save") and C++ keeps tr("Save"). A counted string,
// qsTr("%n clips", "", count), maps to an object of plural forms keyed by
// CLDR category ({"one": "%n klip", "other": "%n klip"}).
class Translator : public QTranslator {
    Q_OBJECT
    Q_PROPERTY(QString language READ language NOTIFY changed)
    // The language picked in the app's settings. Empty: Omarchy's.
    Q_PROPERTY(QString choice READ choice WRITE setChoice NOTIFY choiceChanged)
    Q_PROPERTY(QString systemLanguage READ systemLanguage NOTIFY systemLanguageChanged)
    // The languages there are: [{code, name}], each named in itself.
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)

public:
    explicit Translator(const QString &languageFile = {}, const QString &catalogDirectory = ":/i18n",
                        QObject *parent = nullptr);
    ~Translator() override;

    // The settings file that holds the user's choice. Without one there is none.
    void followSettings(const QString &path);
    QString choice() const { return m_choice; }
    void setChoice(const QString &code);
    QString systemLanguage() const { return m_systemLanguage; }
    QVariantList languages() const;
    // What a language is called in itself, or in the one that stands in for it.
    Q_INVOKABLE QString nameOf(const QString &code) const;

    QString language() const;
    bool isEmpty() const override;
    QString translate(const char *context, const char *sourceText, const char *disambiguation = nullptr,
                      int n = -1) const override;

    static QString readLanguage(const QString &path);
    static QString pluralCategory(const QString &language, long long count);
    static QLocale formatLocale(const QString &language);

signals:
    void changed();
    void choiceChanged();
    void systemLanguageChanged();

private:
    void reload();

    QString m_languageFile;
    QString m_catalogDirectory;
    QString m_settings, m_choice, m_systemLanguage;
    // A translation, and the language whose catalog it came from, so a
    // counted string falling back to English takes English plural rules.
    struct Entry {
        QJsonValue value;
        QString language;
    };

    // translate() also runs on worker threads (an app's background errors),
    // while a language switch replaces the catalog on the GUI thread.
    mutable QReadWriteLock m_lock;
    QString m_language;
    QHash<QString, Entry> m_strings;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
};
