#pragma once

#include "loudness.h"
#include "signalpath.h"

#include <memory>

namespace Voice {

struct Mode {
    bool muted = false;
    bool speaker = false;
};

// Shared by the modem and IMS workers. Only the worker has access to PCM.
// Mode belongs to the call and outlives a transient audio device failure.
class CallPath {
public:
    CallPath(int rate, Mode &mode);
    ~CallPath();
    bool muted() const { return mode.muted; }
    bool speaker() const { return mode.speaker; }
    void change(Mode next);
    void setMicGain(MicGain gain);
    void resetInput();
    void listen(int16_t x);
    void render(int16_t *stereo);
    void record(const int16_t *input, size_t n);
    // What the speaker plays, for a user of record() that does not render().
    void reference(int16_t sample);
    void setDelay(int ms);

    Fifo<1600> speech, listening;
    bool primed = false;

private:
    struct Echo;
    int rate;
    Mode &mode;
    Receiver receiver;
    LineNoise lineNoise;
    HighPass rumble;
    Level toEar, toSpeaker;
    Loudness toNetwork;
    double speakerMix = 0.;
    std::unique_ptr<Echo> echo;
};
} // namespace Voice
