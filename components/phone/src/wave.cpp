#include "wave.h"

#include <QtEndian>

QByteArray waveFile(const QByteArray &samples, int rate) {
    QByteArray wave;
    auto u32 = [&](quint32 v) { v = qToLittleEndian(v); wave.append(reinterpret_cast<const char *>(&v), 4); };
    auto u16 = [&](quint16 v) { v = qToLittleEndian(v); wave.append(reinterpret_cast<const char *>(&v), 2); };
    wave.append("RIFF");
    u32(36 + samples.size());
    wave.append("WAVEfmt ");
    u32(16);
    u16(1); // PCM
    u16(1); // mono
    u32(rate);
    u32(rate * 2);
    u16(2);
    u16(16);
    wave.append("data");
    u32(samples.size());
    return wave + samples;
}
