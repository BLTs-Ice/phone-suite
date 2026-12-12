#include "keytones.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QtEndian>
#include <cmath>

#include "wave.h"

namespace {

// The keypad's grid: a row frequency and a column frequency per key.
bool frequencies(const QString &key, double &low, double &high) {
    static const QString keys = QStringLiteral("123456789*0#");
    static const double rows[] = {697, 770, 852, 941};
    static const double columns[] = {1209, 1336, 1477};
    const qsizetype at = key.size() == 1 ? keys.indexOf(key) : -1;
    if (at < 0)
        return false;
    low = rows[at / 3];
    high = columns[at % 3];
    return true;
}

} // namespace

KeyTones::~KeyTones() {
    if (m_player)
        m_player->kill();
}

QByteArray KeyTones::wave(const QString &key) {
    double low = 0, high = 0;
    if (!frequencies(key, low, high))
        return {};
    constexpr int rate = 16000;
    const int n = int(0.15 * rate);
    QByteArray samples;
    for (int i = 0; i < n; ++i) {
        // 5 ms fades keep the tone from clicking on and off.
        const double edge = qMin(1.0, qMin(i, n - i) / (0.005 * rate));
        const double t = double(i) / rate;
        const double value = 0.35 * (std::sin(2 * M_PI * low * t) + std::sin(2 * M_PI * high * t));
        const qint16 sample = qToLittleEndian(qint16(edge * value * 32767));
        samples.append(reinterpret_cast<const char *>(&sample), 2);
    }
    return waveFile(samples, rate);
}

QString KeyTones::file(const QString &key) {
    if (const auto it = m_files.constFind(key); it != m_files.constEnd())
        return *it;
    const QByteArray data = wave(key);
    if (data.isEmpty())
        return {};
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    QDir dir(runtime.isEmpty() ? QDir::tempPath() : runtime);
    dir.mkpath("phone-tones");
    const QString path = dir.filePath(QStringLiteral("phone-tones/%1.wav").arg(key == "*" ? "star" : key == "#" ? "hash" : key));
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size())
        return {};
    m_files.insert(key, path);
    return path;
}

void KeyTones::play(const QString &key) {
    const QString path = file(key);
    if (path.isEmpty())
        return;
    if (m_player) {
        // The last key's tone, cut short; its finished handler deletes it.
        m_player->kill();
        m_player = nullptr;
    }
    auto *player = new QProcess(this);
    m_player = player;
    connect(player, &QProcess::finished, this, [this, player] {
        if (m_player == player)
            m_player = nullptr;
        player->deleteLater();
    });
    connect(player, &QProcess::errorOccurred, this, [this, player](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        if (m_player == player)
            m_player = nullptr;
        player->deleteLater();
    });
    player->start("pw-play", {path});
}
