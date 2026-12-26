#include "player.h"

#include <algorithm>

namespace Recording {

Player::Player() : m_stretch(16000, [this](int64_t index) { return sample(index); }) {}

Player::~Player() {
    if (m_stream) {
        pa_stream_disconnect(m_stream);
        pa_stream_unref(m_stream);
    }
    if (m_context) {
        pa_context_disconnect(m_context);
        pa_context_unref(m_context);
    }
    if (m_loop)
        pa_mainloop_free(m_loop);
    if (m_file)
        sf_close(m_file);
}

bool Player::open(const std::string &path) {
    SF_INFO info{};
    m_file = sf_open(path.c_str(), SFM_READ, &info);
    if (!m_file || info.samplerate < 8000 || info.channels < 1 || info.frames <= 0)
        return false;
    m_rate = info.samplerate;
    m_channels = info.channels;
    m_frames = info.frames;
    m_stretch = Stretch(m_rate, [this](int64_t index) { return sample(index); });
    m_loop = pa_mainloop_new();
    m_context = m_loop ? pa_context_new(pa_mainloop_get_api(m_loop), "Phone recordings") : nullptr;
    return m_context && pa_context_connect(m_context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) >= 0;
}

int16_t Player::sample(int64_t index) {
    if (index < 0 || index >= m_frames)
        return 0;
    if (index < m_blockStart || index >= m_blockStart + int64_t(m_block.size())) {
        // Mostly read forwards, and a little before that place.
        m_blockStart = std::max<int64_t>(0, index - m_rate / 2);
        std::vector<int16_t> frames(size_t(4 * m_rate) * size_t(m_channels));
        const auto count = sf_seek(m_file, m_blockStart, SEEK_SET) < 0 ? 0 : sf_readf_short(m_file, frames.data(), 4 * m_rate);
        m_block.assign(size_t(std::max<sf_count_t>(0, count)), 0);
        for (size_t i = 0; i < m_block.size(); ++i)
            m_block[i] = frames[i * size_t(m_channels)];
        if (index >= m_blockStart + int64_t(m_block.size())) {
            // The file is shorter than it says.
            m_frames = index;
            return 0;
        }
    }
    return m_block[size_t(index - m_blockStart)];
}

bool Player::connect() {
    const pa_sample_spec spec{PA_SAMPLE_S16LE, uint32_t(m_rate), 1};
    m_stream = pa_stream_new(m_context, "Call recording", &spec, nullptr);
    if (!m_stream)
        return false;
    const uint32_t tenth = uint32_t(m_rate / 10 * int(sizeof(int16_t)));
    const pa_buffer_attr buffer{uint32_t(-1), tenth * 2, tenth, tenth / 2, uint32_t(-1)};
    const auto flags = pa_stream_flags_t(PA_STREAM_ADJUST_LATENCY | PA_STREAM_AUTO_TIMING_UPDATE | PA_STREAM_INTERPOLATE_TIMING |
                                         (m_paused ? PA_STREAM_START_CORKED : PA_STREAM_NOFLAGS));
    return pa_stream_connect_playback(m_stream, nullptr, &buffer, flags, nullptr, nullptr) >= 0;
}

bool Player::service(int waitMs) {
    pa_mainloop_prepare(m_loop, waitMs * 1000);
    if (pa_mainloop_poll(m_loop) < 0 || pa_mainloop_dispatch(m_loop) < 0)
        return false;
    while (pa_mainloop_iterate(m_loop, 0, nullptr) > 0) {}
    const auto state = pa_context_get_state(m_context);
    if (state != PA_CONTEXT_READY)
        return PA_CONTEXT_IS_GOOD(state);
    if (!m_stream && !connect())
        return false;
    if (pa_stream_get_state(m_stream) != PA_STREAM_READY)
        return PA_STREAM_IS_GOOD(pa_stream_get_state(m_stream));
    for (size_t room = pa_stream_writable_size(m_stream); room != size_t(-1) && !m_paused;) {
        if (m_stretch.position() >= m_frames)
            break;
        const size_t bytes = size_t(m_rate / 50) * sizeof(int16_t);
        if (room < bytes)
            break;
        const auto samples = m_stretch.next();
        if (pa_stream_write(m_stream, samples.data(), samples.size() * sizeof(int16_t), nullptr, 0, PA_SEEK_RELATIVE) < 0)
            return false;
        room -= bytes;
    }
    return true;
}

void Player::pause(bool on) {
    m_paused = on;
    if (m_stream && pa_stream_get_state(m_stream) == PA_STREAM_READY)
        if (auto *operation = pa_stream_cork(m_stream, on, nullptr, nullptr))
            pa_operation_unref(operation);
}

void Player::seek(double seconds) {
    m_stretch.seek(std::clamp<int64_t>(int64_t(seconds * m_rate), 0, m_frames));
    // What is queued belongs to the old place.
    if (m_stream && pa_stream_get_state(m_stream) == PA_STREAM_READY)
        if (auto *operation = pa_stream_flush(m_stream, nullptr, nullptr))
            pa_operation_unref(operation);
}

void Player::setSpeed(double speed) {
    speed = std::clamp(speed, .5, 3.);
    const double at = position();
    m_speed = speed;
    m_stretch.setSpeed(speed);
    seek(at);
}

double Player::position() const {
    pa_usec_t latency = 0;
    int negative = 0;
    if (!m_stream || pa_stream_get_latency(m_stream, &latency, &negative) < 0 || negative)
        latency = 0;
    // The latency also counts silence that follows the end.
    const double at = double(std::min(m_stretch.position(), m_frames)) / m_rate - double(latency) / 1e6 * m_speed;
    return std::clamp(at, 0., seconds());
}

bool Player::atEnd() const {
    if (m_stretch.position() < m_frames)
        return false;
    pa_usec_t latency = 0;
    int negative = 0;
    return !m_stream || pa_stream_get_latency(m_stream, &latency, &negative) < 0 || negative || latency < 30000
           || pa_stream_get_underflow_index(m_stream) >= 0;
}
} // namespace Recording
