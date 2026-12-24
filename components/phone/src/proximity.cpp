#include "proximity.h"

#include <QDir>

namespace {

// Quick enough that the screen is off before the ear touches it.
constexpr int PollMs = 100;
// A phone that is waking may miss a few readings. A sensor that stays silent
// for a second must not leave the call under the cover, out of reach.
constexpr int GiveUpAfter = 10;

int numberIn(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed().toInt() : 0;
}

} // namespace

Proximity::Proximity(const QString &devices, QObject *parent) : QObject(parent) {
    const QDir root(devices);
    for (const QString &name : root.entryList({"iio:device*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        // One without a level can't say what near is.
        const int level = numberIn(root.filePath(name + "/in_proximity_nearlevel"));
        const QString value = root.filePath(name + "/in_proximity_raw");
        if (level > 0 && QFile::exists(value)) {
            m_value.setFileName(value);
            m_level = level;
            break;
        }
    }
    m_poll.setInterval(PollMs);
    connect(&m_poll, &QTimer::timeout, this, &Proximity::read);
}

void Proximity::setWatching(bool on) {
    on = on && available();
    if (on == watching())
        return;
    m_failed = 0;
    if (on) {
        m_poll.start();
        read();
    } else {
        m_poll.stop();
        setCovered(false);
    }
    emit watchingChanged();
}

// Each reading of a sysfs attribute needs the file opened again or rewound.
void Proximity::read() {
    bool ok = false;
    int value = 0;
    if (m_value.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        value = m_value.readAll().trimmed().toInt(&ok);
        m_value.close();
    }
    if (ok) {
        m_failed = 0;
        setCovered(value >= m_level);
    } else if (++m_failed >= GiveUpAfter) {
        setCovered(false);
    }
}

void Proximity::setCovered(bool on) {
    if (on == m_covered)
        return;
    m_covered = on;
    emit coveredChanged();
}
