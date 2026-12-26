#pragma once

#include <cstdint>
#include <sndfile.h>
#include <string>
#include <vector>

namespace Recording {

// A recording being written: mono Opus in an Ogg file, about 13 MB an hour.
// The file is complete up to the last second or so at any time, so what was
// recorded survives a crash.
class Writer {
public:
    ~Writer() { close(); }
    // Never overwrites a file. Only the user can read the new one.
    bool open(const std::string &path);
    bool write(const std::vector<int16_t> &samples);
    bool close();
    double seconds() const;

private:
    SNDFILE *m_file = nullptr;
    int64_t m_written = 0;
};

// The length in seconds, or below zero for a file that cannot be read.
double lengthOf(const std::string &path);
} // namespace Recording
