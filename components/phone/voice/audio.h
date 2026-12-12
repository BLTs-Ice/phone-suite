#pragma once

#include <memory>

namespace Voice { struct Mode; }

// Owned only for the duration of one active call. The ALSA endpoints and
// PipeWire streams are freed together when the call or its event stream ends.
class Audio {
public:
    Audio(bool stats, int id, Voice::Mode &mode);
    ~Audio();
    bool advance();

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
