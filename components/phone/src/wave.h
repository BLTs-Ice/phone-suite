#pragma once

#include <QByteArray>

// A 16-bit mono PCM WAV file around these little-endian samples.
QByteArray waveFile(const QByteArray &samples, int rate);
