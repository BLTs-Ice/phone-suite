#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QList>
#include <QString>

// The ringtones: the built-in ones, which are computed rather than shipped as
// sound files, the user's own files, and which of them rings. The window
// changes the choice and the agent reads it when a call comes in, so the
// choice lives in a file: ~/.config/phone/settings.json.
class Ringtones {
    Q_DECLARE_TR_FUNCTIONS(Ringtones)

public:
    struct Tone {
        QString id, name;
    };

    // Empty paths are the user's own directories.
    explicit Ringtones(const QString &settings = {}, const QString &directory = {}, const QString &runtime = {});

    static QList<Tone> builtIn();
    // A built-in tone as 16-bit mono WAV; empty for an unknown id.
    static QByteArray wave(const QString &id);
    static QString standard() { return QStringLiteral("classic"); }

    // The user's files, by name. An id is "own:" and the file's name.
    QList<Tone> own() const;
    static bool isOwn(const QString &id) { return id.startsWith(QLatin1String("own:")); }
    // The chosen tone, or the standard one if that no longer exists.
    QString current() const;
    bool setCurrent(const QString &id) const;
    QString name(const QString &id) const;
    // The file to play; empty if there is none.
    QString file(const QString &id) const;
    // Copies a sound file and gives its id; empty with an error if it cannot.
    QString add(const QString &path, QString *error) const;
    bool remove(const QString &id) const;

    // Sound files that can be added, newest first: those in the home directory
    // itself and anywhere in Downloads, Music, Documents and on a plugged-in
    // disk. Hidden directories stay out.
    struct Sound {
        QString path, name, folder;
    };
    static QList<Sound> sounds();
    static QList<Sound> soundsIn(const QString &home, const QStringList &folders);

    // What pw-play decodes through libsndfile.
    static QStringList suffixes();

private:
    bool exists(const QString &id) const;

    QString m_settings, m_directory, m_runtime;
};
