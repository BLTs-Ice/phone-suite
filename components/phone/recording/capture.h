#pragma once

#include "callpath.h"
#include "frame.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <pulse/pulseaudio.h>
#include <string>
#include <vector>

namespace Recording {

constexpr int Rate = 16000;

// One side of the call on the recording's own clock. A side that is silent,
// muted or being set up again leaves a gap, and the other side stays in place.
class Track {
public:
    // Samples that have just arrived, the last of them at position `now`.
    void add(int64_t now, const int16_t *samples, size_t count);
    int16_t take();
    // Forgets what came in from this position on.
    void cut(int64_t from);

private:
    std::deque<int16_t> m_samples;
    int64_t m_first = 0; // the position of the next sample taken
};

// Both sides of the call in progress. The sound of a call is a pair of streams
// in the user's sound session, "Phone call" and "Phone microphone". The far
// end is taken from the first one alone, so no other app is ever heard. The
// microphone is open only while the call itself has it open: a muted call
// closes its stream, and with it ours.
class Capture {
public:
    Capture();
    ~Capture();
    Capture(const Capture &) = delete;

    bool start();
    // Waits up to this long for sound. False once the sound server is gone.
    bool service(int waitMs);
    // Both sides, up to a moment ago; everything there is with `all`.
    std::vector<Frame> take(bool all = false);
    void pause(bool on);
    bool heard() const { return m_heard; }

private:
    using Clock = std::chrono::steady_clock;
    struct Side {
        uint32_t wanted = PA_INVALID_INDEX, index = PA_INVALID_INDEX;
        uint32_t device = PA_INVALID_INDEX;
        pa_stream *stream = nullptr;
    };

    int64_t position() const;
    void look();
    void found();
    void close(Side &side);
    void open(Side &side, const std::string &source, bool farEnd);
    void readFar();
    void readNear();
    void setSpeaker(bool on);

    pa_mainloop *m_loop = nullptr;
    pa_context *m_context = nullptr;
    Side m_far, m_near;
    int m_pending = 0;
    bool m_changed = false, m_subscribed = false, m_paused = false, m_heard = false;
    Clock::time_point m_start, m_pausedAt;
    int64_t m_taken = 0;
    Track m_farTrack, m_nearTrack;
    Voice::Mode m_mode;
    Voice::CallPath m_path;
    Voice::Level m_level;
    double m_left = 0., m_right = 0.;
};
} // namespace Recording
