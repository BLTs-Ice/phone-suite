#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Voice {

// Raw phone inputs use adaptive gain in Phone and a fixed 2.5x in Cellular.
// An input with system gain already applied only needs the peak limiter.
enum class MicGain { Adaptive, Fixed, Unity };

// Brings the microphone to the loudness of a normal call. The microphones of
// phones differ by 30 dB and more: some codecs record at a low fixed level.
// The gain is learned from the user's speech alone and stays in between, so it
// lifts neither the noise of a silent room nor what is left of the speaker.
class Loudness {
public:
    explicit Loudness(int rate, MicGain mode = MicGain::Adaptive)
        : policy(mode), block(rate / 50), release(std::exp(-1. / (rate * .25))),
          rise(1. - std::exp(-1. / (rate * .05))), gain(mode == MicGain::Unity ? 1. : 2.5) {}

    // With `echo` the sound is the other side's own, from the speaker.
    int16_t operator()(double x, bool echo = false) {
        if (policy == MicGain::Adaptive) {
            peak = std::max(peak, std::abs(x));
            heard |= echo;
            if (++count == block)
                learn();
            gain += rise * (std::min({Most, Quietest / noise, Ceiling / speech}) - gain);
        }
        envelope = std::max(std::abs(x), release * envelope);
        return int16_t(std::lround(x * std::min(gain, Ceiling / std::max(1., envelope))));
    }

    double lift() const { return gain; }
    MicGain mode() const { return policy; }

private:
    void learn() {
        // The quietest moments are the noise. Without any it is taken to be
        // louder, by 3 dB a second. A device that starts gives zeros.
        if (peak > 0.)
            noise = std::clamp(peak, 1., std::min(Unknown, noise * 1.007));
        if (peak > 8. * noise && !heard) {
            // The first word counts at once, a knock on the phone only in part.
            speech = known ? speech + (peak > speech ? .3 : .02) * (peak - speech) : peak;
            known = true;
        }
        peak = 0.;
        count = 0;
        heard = false;
    }

    // Adaptive gain starts at 2.5 and returns to it in loud noise.
    static constexpr double Most = 60., Ceiling = 12500., Quietest = 100., Unknown = Quietest / 2.5;
    MicGain policy;
    int block;
    double release, rise;
    double speech = Ceiling / 2.5, noise = Unknown, peak = 0., envelope = 0., gain;
    int count = 0;
    bool known = false, heard = false;
};
} // namespace Voice
