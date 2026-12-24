#include "ringtonepicker.h"

#include <QProcess>
#include <QUrl>

#include "filepicker.h"

RingtonePicker::RingtonePicker(const Ringtones &tones, FilePicker *files, QObject *parent)
    : QObject(parent), m_tones(tones), m_files(files), m_current(tones.current()) {
    if (!m_files)
        return;
    connect(m_files, &FilePicker::selected, this, [this](const QUrl &url) { addFile(url.toLocalFile()); });
    connect(m_files, &FilePicker::failed, this, [this](const QString &error) {
        m_error = error;
        emit changed();
    });
}

RingtonePicker::~RingtonePicker() {
    if (m_player) {
        m_player->disconnect(this);
        m_player->kill();
        m_player->waitForFinished(500);
    }
}

QVariantList RingtonePicker::tones() const {
    QVariantList list;
    const auto append = [&](const QList<Ringtones::Tone> &tones, bool own) {
        for (const auto &tone : tones)
            list.append(QVariantMap{{"id", tone.id}, {"name", tone.name}, {"own", own}});
    };
    append(m_tones.own(), true);
    append(Ringtones::builtIn(), false);
    return list;
}

void RingtonePicker::choose(const QString &id) {
    m_error.clear();
    if (m_playing == id)
        return stop();
    if (id != m_current) {
        if (!m_tones.setCurrent(id))
            m_error = tr("The ringtone could not be saved.");
        m_current = m_tones.current();
    }
    play(id);
}

void RingtonePicker::play(const QString &id) {
    halt();
    const QString file = m_tones.file(id);
    if (file.isEmpty())
        return;
    auto *player = new QProcess(this);
    m_player = player;
    m_playing = id;
    const auto over = [this, player, id](bool played) {
        player->deleteLater();
        if (m_player != player)
            return;
        m_player = nullptr;
        m_playing.clear();
        if (!played)
            return refuse(id);
        m_added.clear();
        emit changed();
    };
    connect(player, &QProcess::finished, this, [player, over](int code, QProcess::ExitStatus status) {
        const bool played = code == 0 && status == QProcess::NormalExit;
        if (!played)
            qWarning("phone: pw-play failed (%d): %s", code, player->readAllStandardError().trimmed().constData());
        over(played);
    });
    connect(player, &QProcess::errorOccurred, this, [over](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            over(false);
    });
    player->start(m_program, {file});
    emit changed();
}

// A new file that does not play is not kept: it would fail when a call comes.
void RingtonePicker::refuse(const QString &id) {
    m_error = tr("This sound can't be played.");
    if (id == m_added) {
        m_tones.remove(id);
        m_tones.setCurrent(m_before);
        m_current = m_tones.current();
        m_added.clear();
    }
    emit changed();
}

void RingtonePicker::stop() {
    // Heard and stopped: it plays.
    m_added.clear();
    halt();
}

void RingtonePicker::halt() {
    if (!m_player)
        return;
    QProcess *player = m_player;
    m_player = nullptr;
    m_playing.clear();
    // Its finished handler deletes it.
    player->kill();
    emit changed();
}

void RingtonePicker::add() {
    stop();
    m_error.clear();
    emit changed();
    if (m_files)
        m_files->openSound();
}

void RingtonePicker::addFile(const QString &path) {
    m_error.clear();
    const QString id = m_tones.add(path, &m_error);
    if (id.isEmpty()) {
        emit changed();
        return;
    }
    m_added = id;
    m_before = m_current;
    if (!m_tones.setCurrent(id))
        m_error = tr("The ringtone could not be saved.");
    m_current = m_tones.current();
    play(id);
}

void RingtonePicker::remove(const QString &id) {
    if (m_playing == id)
        stop();
    m_error.clear();
    if (!m_tones.remove(id))
        m_error = tr("The ringtone could not be deleted.");
    // The choice falls back to the standard tone, also in the file.
    if (m_tones.current() != m_current) {
        m_current = m_tones.current();
        m_tones.setCurrent(m_current);
    }
    emit changed();
}
