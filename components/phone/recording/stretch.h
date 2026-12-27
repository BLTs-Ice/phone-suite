#pragma once

#include "frame.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace Recording {

// Plays sound faster at the same pitch: overlapping pieces of it are joined
// where their waves fit best (WSOLA). Both channels are joined at the same place.
class Stretch {
public:
    // Gives the sound at a position, and silence outside of it.
    using Source = std::function<Frame(int64_t)>;
    Stretch(int rate, Source source);

    void seek(int64_t position);
    void setSpeed(double speed) { m_speed = speed; }
    // The next piece, always of the same length.
    std::vector<Frame> next();
    // The position in the sound that the next piece starts at.
    int64_t position() const { return int64_t(m_position); }

private:
    int64_t bestStart(int64_t around) const;

    Source m_source;
    int m_hop, m_search;
    double m_speed = 1., m_position = 0.;
    // Where the last piece would go on. The next one is faded in over it.
    int64_t m_tail = 0;
};
} // namespace Recording
