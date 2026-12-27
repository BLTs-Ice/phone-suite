#pragma once

#include "stretch.h"

#include <pulse/pulseaudio.h>
#include <sndfile.h>
#include <string>
#include <vector>

namespace Recording {

// Plays one recording on the default output. In headphones each side of the call
// has an ear. A speaker plays both together: on a phone the left channel can be
// the speaker and the right one the earpiece.
class Player {
public:
    Player();
    ~Player();
    Player(const Player &) = delete;

    bool open(const std::string &path);
    // Waits up to this long. False when the sound server is gone.
    bool service(int waitMs);
    void pause(bool on);
    void seek(double seconds);
    void setSpeed(double speed);
    double seconds() const { return double(m_frames) / m_rate; }
    // What is heard now, in seconds from the start.
    double position() const;
    bool atEnd() const;

private:
    Frame frame(int64_t index);
    bool connect();
    // Asks what the sound comes out of.
    void look();

    SNDFILE *m_file = nullptr;
    int64_t m_frames = 0;
    int m_rate = 16000, m_channels = 1;
    // A stretch of the file around the place that plays.
    std::vector<Frame> m_block;
    int64_t m_blockStart = 0;
    Stretch m_stretch;
    double m_speed = 1.;
    bool m_paused = false;
    bool m_changed = true, m_known = false, m_apart = false;

    pa_mainloop *m_loop = nullptr;
    pa_context *m_context = nullptr;
    pa_stream *m_stream = nullptr;
};
} // namespace Recording
