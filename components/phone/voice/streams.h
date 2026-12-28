#pragma once

#include "callpath.h"
#include "controls.h"

#include <pulse/pulseaudio.h>

namespace Voice {
MicGain microphoneGain(const pa_source_info &source, MicGain fallback);

// One pair of built-in Pulse streams for either kind of call. Nothing here
// moves the desktop default, changes the card volume or mutes other apps.
class Streams {
public:
    Streams(int hz, int call, Mode &mode, const char *app, MicGain raw = MicGain::Adaptive);
    ~Streams();
    Streams(const Streams &) = delete;
    bool start();
    bool service();
    bool canPlay() const;
    bool write();
    void controlsReady() { announced = true; }

    CallPath path;
    unsigned long long played = 0, received = 0;
    unsigned int underruns = 0, holes = 0;
    int inputPeak = 0, outputPeak = 0;

private:
    bool stream(pa_stream *&s, bool record);
    static void release(pa_stream *&s);
    void releaseMic();
    bool micReady();
    bool change(Mode next);
    bool read();
    const int rate;
    const char *name;
    pa_mainloop *loop = nullptr;
    pa_context *ctx = nullptr;
    pa_stream *ear = nullptr, *mic = nullptr;
    const MicGain rawGain;
    MicGain selectedGain;
    pa_operation *micInfo = nullptr;
    bool checkedMic = false;
    bool announced = false;
    Controls controls;
};
} // namespace Voice
