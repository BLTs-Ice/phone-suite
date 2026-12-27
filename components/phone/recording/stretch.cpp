#include "stretch.h"

#include <cmath>

namespace Recording {

Stretch::Stretch(int rate, Source source) : m_source(std::move(source)), m_hop(rate / 50), m_search(rate / 100) {}

void Stretch::seek(int64_t position) {
    m_position = double(position);
    m_tail = position;
}

int64_t Stretch::bestStart(int64_t around) const {
    const auto both = [this](int64_t at) {
        const Frame frame = m_source(at);
        return double(frame[0]) + frame[1];
    };
    int64_t best = around;
    double most = -2.;
    // Every other sample is enough to find the pitch of a voice.
    for (int shift = -m_search; shift <= m_search; shift += 2) {
        double product = 0., energy = 1.;
        for (int i = 0; i < m_hop; i += 2) {
            const double old = both(m_tail + i), fresh = both(around + shift + i);
            product += old * fresh;
            energy += fresh * fresh;
        }
        const double fit = product / std::sqrt(energy);
        if (most == -2. || fit > most) {
            most = fit;
            best = around + shift;
        }
    }
    return best;
}

std::vector<Frame> Stretch::next() {
    std::vector<Frame> frames(size_t(m_hop), Frame{});
    const auto start = int64_t(m_position);
    const int64_t from = m_speed == 1. && m_tail == start ? start : bestStart(start);
    for (int i = 0; i < m_hop; ++i) {
        const double in = double(i) / m_hop;
        const Frame old = m_source(m_tail + i), fresh = m_source(from + i);
        for (size_t side = 0; side < old.size(); ++side)
            frames[size_t(i)][side] = int16_t(std::lround(old[side] * (1. - in) + fresh[side] * in));
    }
    m_tail = from + m_hop;
    m_position += m_hop * m_speed;
    return frames;
}
} // namespace Recording
