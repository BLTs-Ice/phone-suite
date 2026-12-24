#include "ringtones.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "wave.h"

namespace {

constexpr int Rate = 32000;
constexpr qint64 LargestFile = 40 * 1024 * 1024;

// A phone's small speaker barely plays below a few hundred hertz. The tunes
// stay between C5 and C7, with overtones up to 4 kHz where the ear is keenest.
double pitch(int midi) { return 440 * std::pow(2, (midi - 69) / 12.0); }

class Score {
public:
    explicit Score(double seconds) : m_samples(size_t(seconds * Rate)) {}

    // An instrument gives its value for a phase (in turns), a time and the
    // note's length, both in seconds.
    using Instrument = std::function<double(double phase, double t, double length)>;

    void note(double at, double length, double frequency, double level, const Instrument &play) {
        const size_t from = size_t(at * Rate), n = size_t(length * Rate);
        for (size_t i = 0; i < n && from + i < m_samples.size(); ++i) {
            const double t = double(i) / Rate;
            // Short fades keep a note from clicking on and off.
            const double edge = std::min({1.0, t / 0.003, (length - t) / 0.012});
            m_samples[from + i] += level * edge * play(frequency * t, t, length);
        }
    }

    // Echoes that fade out within the tune, so that it ends in silence.
    void echo(double delay, double feedback) {
        const size_t by = size_t(delay * Rate);
        for (size_t i = by; i < m_samples.size(); ++i)
            m_samples[i] += feedback * m_samples[i - by];
        const size_t fade = std::min(m_samples.size(), size_t(0.15 * Rate));
        for (size_t i = 0; i < fade; ++i)
            m_samples[m_samples.size() - 1 - i] *= double(i) / fade;
    }

    // All tunes are made about equally loud. The soft limit rounds the peaks
    // off, which a small speaker plays louder than a clean sine.
    QByteArray wave() const {
        const size_t window = size_t(0.3 * Rate);
        double sum = 0, loudest = 0;
        for (size_t i = 0; i < m_samples.size(); ++i) {
            sum += m_samples[i] * m_samples[i];
            if (i >= window)
                sum -= m_samples[i - window] * m_samples[i - window];
            loudest = std::max(loudest, sum);
        }
        const double gain = loudest > 0 ? 0.62 / std::sqrt(loudest / window) : 0;
        QByteArray data;
        data.reserve(qsizetype(m_samples.size() * 2));
        for (const double sample : m_samples) {
            const qint16 value = qToLittleEndian(qint16(0.92 * std::tanh(gain * sample) * 32767));
            data.append(reinterpret_cast<const char *>(&value), 2);
        }
        return waveFile(data, Rate);
    }

private:
    std::vector<double> m_samples;
};

double sine(double turns) { return std::sin(2 * M_PI * turns); }

// Struck metal: overtones that are not multiples, the high ones gone first.
double bell(double p, double t, double) {
    return std::exp(-2.6 * t) * sine(p) + 0.55 * std::exp(-4.2 * t) * sine(2.76 * p)
           + 0.3 * std::exp(-7 * t) * sine(5.4 * p);
}
double glass(double p, double t, double length) {
    const double swell = std::min(1.0, t / 0.05) * std::exp(-2.2 * t / length);
    return swell * (sine(p) + 0.4 * sine(2 * p + 0.15 * sine(0.5 * p)) + 0.18 * sine(4 * p));
}
double pluck(double p, double t, double) {
    double value = 0;
    for (int k = 1; k <= 7; ++k)
        value += std::exp(-(2.5 + 1.8 * k) * t) * sine(k * p) / k;
    return value;
}
// Band-limited, so that nothing folds back as a rough whistle.
double square(double p, double t, double) {
    return std::exp(-3.5 * t) * (sine(p) + sine(3 * p) / 3 + sine(5 * p) / 5);
}
double saw(double p, double t, double) {
    double value = 0;
    const double open = 1.2 + 6 * std::exp(-7 * t);
    for (int k = 1; k <= 7; ++k)
        value += std::exp(-k / open) * (sine(k * p) + sine(k * p * 1.004)) / 2;
    return std::exp(-1.6 * t) * value;
}
double beep(double p, double, double) { return sine(p) + 0.25 * sine(2 * p) + 0.12 * sine(3 * p); }
// A key switch: a short knock with a pitched ring.
double key(double p, double t, double) {
    return 0.9 * std::exp(-90 * t) * sine(2.31 * p + 1.7 * sine(3.7 * p)) + std::exp(-16 * t) * (sine(p) + 0.3 * sine(3 * p));
}

QByteArray boot() {
    // A machine that comes up: a rising fifth, then the full chord.
    Score s(4.2);
    const int steps[] = {72, 79, 84, 88};
    for (int i = 0; i < 4; ++i)
        s.note(i * 0.13, 0.5, pitch(steps[i]), 0.8, saw);
    for (const int n : {76, 79, 84, 91})
        s.note(0.56, 1.7, pitch(n), 0.5, glass);
    s.echo(0.26, 0.32);
    return s.wave();
}

QByteArray prompt() {
    // The cursor blinks twice, then something is typed.
    Score s(3.6);
    for (const double at : {0.0, 0.34})
        s.note(at, 0.16, pitch(88), 0.8, beep);
    const int typed[] = {84, 88, 91, 88, 96};
    for (int i = 0; i < 5; ++i)
        s.note(0.76 + i * 0.105, 0.09, pitch(typed[i]), 0.8, beep);
    s.echo(0.21, 0.2);
    return s.wave();
}

QByteArray tiles() {
    // Windows that tile: each voice takes its place and stays.
    Score s(4.4);
    const int places[] = {74, 81, 78, 86, 85, 90};
    for (int i = 0; i < 6; ++i)
        s.note(i * 0.2, 1.9 - i * 0.2, pitch(places[i]), 0.6, pluck);
    for (int i = 0; i < 3; ++i)
        s.note(2.0 + i * 0.2, 0.7, pitch(places[5 - i]), 0.6, pluck);
    s.echo(0.3, 0.3);
    return s.wave();
}

QByteArray neon() {
    // A night drive: a running arpeggio over two chords.
    Score s(4.8);
    const int chords[2][4] = {{69, 76, 81, 84}, {65, 72, 77, 81}};
    const int order[] = {0, 1, 2, 3, 2, 1, 3, 2};
    for (int bar = 0; bar < 2; ++bar)
        for (int i = 0; i < 8; ++i)
            s.note(bar * 1.2 + i * 0.15, 0.24, pitch(chords[bar][order[i]] + 5), 0.7, saw);
    s.note(2.4, 1.1, pitch(86), 0.9, saw);
    s.echo(0.225, 0.42);
    return s.wave();
}

QByteArray cartridge() {
    // Two voices of an old console.
    Score s(4.0);
    const int lead[] = {76, 79, 84, 0, 83, 84, 88, 0, 86, 84, 79, 84};
    for (int i = 0; i < 12; ++i)
        if (lead[i])
            s.note(i * 0.14, 0.15, pitch(lead[i]), 0.8, square);
    const int bass[] = {72, 67, 69, 72, 67, 72};
    for (int i = 0; i < 6; ++i)
        s.note(i * 0.28, 0.2, pitch(bass[i]), 0.4, square);
    for (int i = 0; i < 6; ++i)
        s.note(1.82 + i * 0.05, 0.05, pitch(i % 2 ? 96 : 91), 0.7, square);
    s.echo(0.28, 0.18);
    return s.wave();
}

QByteArray dialUp() {
    // A modem's handshake, in tune: dialled pairs, the answer, the warble.
    Score s(4.4);
    const double low[] = {697, 770, 852, 941}, high[] = {1209, 1336, 1477, 1336};
    for (int i = 0; i < 4; ++i) {
        s.note(i * 0.13, 0.09, low[i], 0.5, beep);
        s.note(i * 0.13, 0.09, high[i], 0.5, beep);
    }
    s.note(0.66, 0.42, 2100, 0.6, beep);
    for (int i = 0; i < 16; ++i)
        s.note(1.16 + i * 0.06, 0.06, i % 4 < 2 ? 1174.66 : i % 2 ? 1760 : 1567.98, 0.7, beep);
    s.note(2.14, 0.5, 1174.66, 0.5, bell);
    s.note(2.14, 0.5, 1760, 0.5, bell);
    s.echo(0.18, 0.25);
    return s.wave();
}

QByteArray keys() {
    // A mechanical keyboard that found its rhythm.
    Score s(3.8);
    const double at[] = {0, 0.14, 0.21, 0.35, 0.49, 0.56, 0.7, 0.84, 1.05, 1.12, 1.26, 1.4, 1.54};
    const int notes[] = {79, 79, 84, 86, 79, 84, 91, 86, 79, 84, 86, 91, 96};
    for (int i = 0; i < 13; ++i)
        s.note(at[i], 0.3, pitch(notes[i]), i % 3 ? 0.7 : 1, key);
    s.echo(0.14, 0.22);
    return s.wave();
}

QByteArray aurora() {
    // Slow bells in cold air.
    Score s(5.6);
    const int notes[] = {76, 83, 88, 86, 91};
    const double at[] = {0, 0.38, 0.76, 1.5, 1.88};
    for (int i = 0; i < 5; ++i)
        s.note(at[i], 2.4, pitch(notes[i]), 0.7, bell);
    s.echo(0.38, 0.35);
    return s.wave();
}

QByteArray lantern() {
    // Plucked strings in a Japanese scale (D, E flat, G, A, B flat).
    Score s(4.8);
    const int notes[] = {74, 75, 79, 81, 86, 82, 81, 87, 86};
    const double at[] = {0, 0.17, 0.34, 0.68, 1.02, 1.36, 1.53, 1.87, 2.04};
    for (int i = 0; i < 9; ++i) {
        s.note(at[i], 1.1, pitch(notes[i]), 0.9, pluck);
        s.note(at[i], 1.1, pitch(notes[i]) * 1.003, 0.4, pluck);
    }
    s.echo(0.34, 0.3);
    return s.wave();
}

QByteArray pulse() {
    // One quiet idea, repeated: a deep beat and its reflection above.
    Score s(4.0);
    for (int i = 0; i < 4; ++i) {
        s.note(i * 0.6, 0.5, pitch(72), 0.7, glass);
        s.note(i * 0.6 + 0.15, 0.28, pitch(84), 0.6, glass);
        s.note(i * 0.6 + 0.3, 0.3, pitch(i % 2 ? 91 : 88), 0.7, glass);
    }
    s.echo(0.45, 0.35);
    return s.wave();
}

// The first ring of this app: twice 0.4 s, then 2 s of silence.
QByteArray classic() {
    constexpr int rate = 16000;
    QByteArray samples;
    // A phone's small speaker barely plays a few hundred hertz, and the ear
    // hears 2 to 4 kHz best, so the ring is a trill of 2 and 2.5 kHz,
    // switching 20 times a second like a bell. The sine is softly squared
    // off: as loud at its peaks, but with more energy between them.
    auto tone = [&](double seconds) {
        const int n = int(seconds * rate);
        double phase = 0;
        for (int i = 0; i < n; ++i) {
            // A short fade at each end keeps the bursts from clicking.
            const double edge = qMin(1.0, qMin(i, n - i) / (0.01 * rate));
            const double frequency = (i / (rate / 20)) % 2 ? 2500 : 2000;
            phase += 2 * M_PI * frequency / rate;
            const double squared = std::tanh(2.5 * std::sin(phase)) / std::tanh(2.5);
            const qint16 sample = qToLittleEndian(qint16(0.9 * edge * squared * 32767));
            samples.append(reinterpret_cast<const char *>(&sample), 2);
        }
    };
    auto silence = [&](double seconds) { samples.append(QByteArray(int(seconds * rate) * 2, '\0')); };
    tone(0.4);
    silence(0.2);
    tone(0.4);
    silence(2.0);

    return waveFile(samples, rate);
}

struct BuiltIn {
    const char *id, *name;
    QByteArray (*make)();
};
// The names are names: they stay the same in every language.
const BuiltIn Tunes[] = {
    {"classic", "Classic", classic}, {"boot", "Boot", boot},          {"prompt", "Prompt", prompt},
    {"tiles", "Tiles", tiles},       {"neon", "Neon", neon},          {"cartridge", "Cartridge", cartridge},
    {"dial-up", "Dial-up", dialUp},  {"keys", "Keys", keys},          {"aurora", "Aurora", aurora},
    {"lantern", "Lantern", lantern}, {"pulse", "Pulse", pulse},
};

QString home(QStandardPaths::StandardLocation where, const char *file) {
    return QStandardPaths::writableLocation(where) + QLatin1String(file);
}

} // namespace

Ringtones::Ringtones(const QString &settings, const QString &directory, const QString &runtime)
    : m_settings(settings.isEmpty() ? home(QStandardPaths::GenericConfigLocation, "/phone/settings.json") : settings),
      m_directory(directory.isEmpty() ? home(QStandardPaths::GenericDataLocation, "/phone/ringtones") : directory),
      m_runtime(runtime) {
    if (m_runtime.isEmpty())
        m_runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (m_runtime.isEmpty())
        m_runtime = QDir::tempPath();
}

QList<Ringtones::Tone> Ringtones::builtIn() {
    QList<Tone> tones;
    for (const BuiltIn &tune : Tunes)
        tones.append({QString::fromLatin1(tune.id), QString::fromLatin1(tune.name)});
    return tones;
}

QByteArray Ringtones::wave(const QString &id) {
    for (const BuiltIn &tune : Tunes)
        if (id == QLatin1String(tune.id))
            return tune.make();
    return {};
}

QStringList Ringtones::suffixes() {
    return {QStringLiteral("mp3"), QStringLiteral("ogg"),  QStringLiteral("oga"),
            QStringLiteral("opus"), QStringLiteral("flac"), QStringLiteral("wav")};
}

QList<Ringtones::Tone> Ringtones::own() const {
    QList<Tone> tones;
    const auto files = QDir(m_directory).entryInfoList(QDir::Files | QDir::NoSymLinks, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &file : files)
        if (suffixes().contains(file.suffix().toLower()))
            tones.append({"own:" + file.fileName(), file.completeBaseName()});
    return tones;
}

bool Ringtones::exists(const QString &id) const {
    const auto has = [&](const QList<Tone> &tones) {
        return std::any_of(tones.begin(), tones.end(), [&](const Tone &tone) { return tone.id == id; });
    };
    return has(isOwn(id) ? own() : builtIn());
}

QString Ringtones::current() const {
    QFile file(m_settings);
    if (!file.open(QIODevice::ReadOnly))
        return standard();
    const QString id = QJsonDocument::fromJson(file.read(65536)).object()["ringtone"].toString();
    return exists(id) ? id : standard();
}

bool Ringtones::setCurrent(const QString &id) const {
    if (!exists(id))
        return false;
    QJsonObject settings;
    if (QFile old(m_settings); old.open(QIODevice::ReadOnly))
        settings = QJsonDocument::fromJson(old.read(65536)).object();
    settings["ringtone"] = id;
    QDir().mkpath(QFileInfo(m_settings).path());
    QSaveFile file(m_settings);
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(settings).toJson()) > 0 && file.commit();
}

QString Ringtones::name(const QString &id) const {
    for (const Tone &tone : isOwn(id) ? own() : builtIn())
        if (tone.id == id)
            return tone.name;
    return {};
}

QString Ringtones::file(const QString &id) const {
    if (!exists(id))
        return {};
    if (isOwn(id))
        return QDir(m_directory).filePath(id.mid(4));
    // The window and the agent may write the same file at the same time.
    const QString path = QDir(m_runtime).filePath("phone-ringtones/" + id + ".wav");
    if (QFileInfo(path).size() > 44)
        return path;
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile out(path);
    const QByteArray data = wave(id);
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
        qWarning("ringtones: cannot write %s: %s", qPrintable(path), qPrintable(out.errorString()));
        return {};
    }
    return path;
}

QList<Ringtones::Sound> Ringtones::sounds() {
    QStringList folders;
    for (const auto place : {QStandardPaths::DownloadLocation, QStandardPaths::MusicLocation, QStandardPaths::DocumentsLocation})
        folders << QStandardPaths::writableLocation(place);
    folders << "/run/media/" + qEnvironmentVariable("USER");
    return soundsIn(QDir::homePath(), folders);
}

QList<Ringtones::Sound> Ringtones::soundsIn(const QString &home, const QStringList &folders) {
    QMap<QString, QFileInfo> found;
    const auto look = [&](const QString &folder, QDirIterator::IteratorFlags flags) {
        QDirIterator files(folder, QDir::Files | QDir::Readable | QDir::NoSymLinks, flags);
        // A limit, so that a huge disk cannot hold up the window.
        for (int seen = 0; seen < 20000 && files.hasNext(); ++seen) {
            files.next();
            if (suffixes().contains(files.fileInfo().suffix().toLower()))
                found.insert(files.filePath(), files.fileInfo());
        }
    };
    look(home, QDirIterator::NoIteratorFlags);
    for (const QString &folder : folders)
        if (QDir::cleanPath(folder) != QDir::cleanPath(home))
            look(folder, QDirIterator::Subdirectories);
    QList<QFileInfo> files = found.values();
    std::stable_sort(files.begin(), files.end(), [](const QFileInfo &a, const QFileInfo &b) {
        return a.lastModified() > b.lastModified();
    });
    QList<Sound> sounds;
    for (const QFileInfo &file : files)
        sounds.append({file.filePath(), file.completeBaseName(), QDir(home).relativeFilePath(file.path())});
    return sounds;
}

QString Ringtones::add(const QString &path, QString *error) const {
    const QFileInfo source(path);
    if (!source.isFile() || !source.isReadable()) {
        *error = tr("This file can't be read.");
        return {};
    }
    if (!suffixes().contains(source.suffix().toLower())) {
        *error = tr("This is not a sound file that can ring.");
        return {};
    }
    if (source.size() > LargestFile) {
        *error = tr("This file is too large for a ringtone.");
        return {};
    }
    const QDir directory(m_directory);
    directory.mkpath(".");
    // A file of the same name keeps its place; the new one gets a number.
    QString name = source.fileName();
    for (int n = 2; directory.exists(name); ++n)
        name = QStringLiteral("%1 %2.%3").arg(source.completeBaseName()).arg(n).arg(source.suffix());
    if (!QFile::copy(path, directory.filePath(name))) {
        *error = tr("The ringtone could not be saved.");
        return {};
    }
    QFile::setPermissions(directory.filePath(name), QFile::ReadOwner | QFile::WriteOwner);
    return "own:" + name;
}

bool Ringtones::remove(const QString &id) const {
    return isOwn(id) && exists(id) && QFile::remove(QDir(m_directory).filePath(id.mid(4)));
}
