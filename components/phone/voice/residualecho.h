#pragma once

#include "signalpath.h"

namespace Voice {
// Detect the part of the speaker that still resembles the far end *after*
// WebRTC. Looking at the raw mic would also turn down a local voice when
// WebRTC has already separated it. Neither stream has to wait for the other.
class ResidualEcho {
    // Compare 20 ms in the speech band. Downsampling just this side chain to
    // 4 kHz keeps a full 0..260 ms delay search cheap and independent of the
    // modem clock, PA buffer sizes and changes in the reported latency.
    static constexpr int hz = 4000, block = hz / 100, window = 2 * block;
    static constexpr int history = window + 26 * block;
    struct Band {
        explicit Band(int rate)
            : stride(rate / hz), high(200, rate),
              alpha(1. - std::exp(-2. * 3.141592653589793 * 1400 / rate)) {}
        bool push(double x, float &value) {
            low += alpha * (high(x) - low);
            sum += low;
            if (++n != stride)
                return false;
            value = float(sum / stride);
            n = 0;
            sum = 0.;
            return true;
        }
        const int stride;
        HighPass high;
        const double alpha;
        double sum = 0., low = 0.;
        int n = 0;
    } far, near;

    // Mirrored ring, so a dot product never wraps. This is transient state
    // owned by one open speaker/mic pair and destroyed on mute or route change.
    std::array<float, 2 * history> reference{};
    std::array<float, window> residual{};
    int head = 0, stale = 3;
    float suppression = 0.f;
    double gain = 1., target = 1.;
    const double attack, release;

    // Below `quietest` there is nothing to hear.
    float correlation(double quietest) const {
        const float *s = reference.data() + head;
        double micPower = 0., farPower = 0.;
        for (int i = 0; i < window; ++i) {
            micPower += residual[i] * residual[i];
            farPower += s[i] * s[i];
        }
        if (micPower < quietest * quietest * window)
            return 0.f;
        double best = 0.;
        for (int offset = 0; offset <= history - window; ++offset) {
            if (farPower > 120 * 120 * window) {
                float dot = 0.f;
                for (int i = 0; i < window; ++i)
                    dot += residual[i] * s[offset + i];
                const double power = double(dot) * dot;
                if (power > best * farPower)
                    best = power / farPower;
            }
            farPower -= s[offset] * s[offset];
            farPower += s[offset + window] * s[offset + window];
        }
        return float(std::sqrt(best / micPower));
    }

public:
    explicit ResidualEcho(int rate)
        : far(rate), near(rate), attack(-500. / rate), release(150. / rate) {}

    void render(int16_t sample) {
        float v;
        if (far.push(sample, v)) {
            reference[head] = reference[head + history] = v;
            head = (head + 1) % history;
            stale = 0;
        }
    }

    // One processed, normalized 10 ms microphone block. At the three supported
    // rates exactly 40 downsampled values replace the older half of the window.
    // `lift` is the gain that the microphone gets afterwards.
    void analyze(const float *mic, size_t n, double lift = 2.5) {
        if (!n || n != size_t(near.stride * block)) {
            suppression = 0.f;
            target = 1.;
            return;
        }
        std::copy_n(residual.begin() + block, block, residual.begin());
        int j = block;
        for (size_t i = 0; i < n; ++i) {
            if (near.push(mic[i] * 32768., residual[j]))
                ++j;
        }
        // Release on independent speech or a stalled render stream. A short
        // decay bridges brief gaps in waveform similarity on distorted peaks.
        const float match = stale < 3 ? correlation(std::clamp(50. / lift, 1., 20.)) : 0.f;
        stale = std::min(3, stale + 1);
        const float t = std::clamp((match - .46f) / .24f, 0.f, 1.f);
        suppression = std::max(suppression * (match > .39f ? .72f : .25f),
                               t * t * (3.f - 2.f * t));
        target = std::exp(-4. * suppression);
    }

    // The far end is what the microphone hears now.
    bool heard() const { return suppression > .1f; }

    // After the mic level controller, so it can't amplify the echo again.
    int16_t apply(int16_t sample) {
        gain += std::clamp(target - gain, attack, release);
        return int16_t(std::round(gain * sample));
    }
};
} // namespace Voice
