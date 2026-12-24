#pragma once

#include <QObject>
#include <QVariantList>

#include "ringtones.h"

class FilePicker;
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

public:
    // files: the file chooser; none in tests that do not need one.
    explicit RingtonePicker(const Ringtones &tones = Ringtones(), FilePicker *files = nullptr, QObject *parent = nullptr);
    ~RingtonePicker() override;

    QVariantList tones() const;
    QString current() const { return m_current; }
    QString currentName() const { return m_tones.name(m_current); }
    QString playing() const { return m_playing; }
    QString error() const { return m_error; }
    // Tests run a program of their own in place of pw-play.
    void setProgram(const QString &program) { m_program = program; }

    // Chooses a tone and plays it once. The one that plays stops instead.
    Q_INVOKABLE void choose(const QString &id);
    Q_INVOKABLE void stop();
    // Opens the file chooser. The file is copied, so that it still rings once
    // the original is gone.
    Q_INVOKABLE void add();
    Q_INVOKABLE void remove(const QString &id);

public slots:
    void addFile(const QString &path);

signals:
    void changed();

private:
    void play(const QString &id);
    void halt();
    void refuse(const QString &id);

    Ringtones m_tones;
    FilePicker *m_files;
    QProcess *m_player = nullptr;
    QString m_program = QStringLiteral("pw-play");
    QString m_current, m_playing, m_error;
    // A file just added, and the choice before it, until it has played.
    QString m_added, m_before;
};
