#pragma once

#include <QObject>
#include <QVariantList>
#include <functional>

#include "ringtones.h"

class QProcess;

// The ringtones as the settings show them: the list, the chosen one, and the
// one that plays to be heard.
class RingtonePicker : public QObject {
    Q_OBJECT
    // Each has an id, a name, and own: whether it is a file of the user.
    Q_PROPERTY(QVariantList tones READ tones NOTIFY changed)
    Q_PROPERTY(QString current READ current NOTIFY changed)
    Q_PROPERTY(QString currentName READ currentName NOTIFY changed)
    Q_PROPERTY(QString playing READ playing NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // Files that can be added, each with a path, a name and its folder.
    Q_PROPERTY(QVariantList sounds READ sounds NOTIFY soundsChanged)

public:
    explicit RingtonePicker(const Ringtones &tones = Ringtones(), QObject *parent = nullptr);
    ~RingtonePicker() override;

    QVariantList tones() const;
    QString current() const { return m_current; }
    QString currentName() const { return m_tones.name(m_current); }
    QString playing() const { return m_playing; }
    QString error() const { return m_error; }
    QVariantList sounds() const { return m_sounds; }
    // Tests look for files in a place of their own.
    void setSearch(std::function<QList<Ringtones::Sound>()> search) { m_search = std::move(search); }
    // Tests run a program of their own in place of pw-play.
    void setProgram(const QString &program) { m_program = program; }

    // Chooses a tone and plays it once. The one that plays stops instead.
    Q_INVOKABLE void choose(const QString &id);
    Q_INVOKABLE void stop();
    // Looks for files that can be added.
    Q_INVOKABLE void search();
    // Copies a file, so that it still rings once the original is gone.
    Q_INVOKABLE void add(const QString &path);
    Q_INVOKABLE void remove(const QString &id);

signals:
    void changed();
    void soundsChanged();

private:
    void play(const QString &id);
    void halt();
    void refuse(const QString &id);

    Ringtones m_tones;
    std::function<QList<Ringtones::Sound>()> m_search = &Ringtones::sounds;
    QVariantList m_sounds;
    QProcess *m_player = nullptr;
    QString m_program = QStringLiteral("pw-play");
    QString m_current, m_playing, m_error;
    // A file just added, and the choice before it, until it has played.
    QString m_added, m_before;
};
