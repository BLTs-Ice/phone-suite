#pragma once

#include "callpath.h"
#include "controls.h"

#include <pulse/pulseaudio.h>

namespace Voice {
// One pair of built-in Pulse streams for either kind of call. Nothing here
// moves the desktop default, changes the card volume or mutes other apps.
class Streams {
public:
    Streams(int hz, int call, Mode &mode, const char *app);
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
    bool change(Mode next);
    bool read();
    const int rate;
    const char *name;
    pa_mainloop *loop = nullptr;
    pa_context *ctx = nullptr;
    pa_stream *ear = nullptr, *mic = nullptr;
    bool announced = false;
    Controls controls;
};
} // namespace Voice
