#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace Voice {
// The modem supplies the clock. Measure completed frames after the initial
// DMA burst, so call setup time and the receiver start delay do not count.
class Clock {
public:
    int observe(int64_t now, uint64_t frames) {
        if (!frames)
            return 0;
        if (!firstFrames) {
            firstFrames = frames;
            start = now;
        }
        const auto elapsed = now - start;
        if (elapsed < 150)
            return 0;
        const double hz = (frames - firstFrames) * 1000. / elapsed;
        for (int rate : {8000, 16000, 24000})
            if (std::abs(hz - rate) < 2600.)
                return rate;
        return elapsed > 600 ? -1 : 0;
    }

private:
    uint64_t firstFrames = 0;
    int64_t start = 0;
};

// Keep the most recent samples if the mic and baseband clocks drift apart.
template<size_t N>
class Fifo {
public:
    void push(int16_t x) {
        if (used == N)
            ++dropped;
        data[tail] = x;
        tail = (tail + 1) % N;
        used = std::min(N, used + 1);
    }
    int16_t peek(size_t index) const {
        if (index >= used)
            return 0;
        return data[(tail + N - used + index) % N];
    }
    void consume(size_t n) { used -= std::min(n, used); }
    int16_t pop() {
        const auto x = peek(0);
        consume(1);
        return x;
    }
    void clear() { used = 0; }
    size_t size() const { return used; }
    size_t lost() const { return dropped; }

private:
    std::array<int16_t, N> data{};
    size_t tail = 0, used = 0, dropped = 0;
};

inline void modemFrame(int16_t *out, int16_t sample) {
    // Mirror speech on both phases of the baseband LRCLK. A one-slot
    // playback stream leaves this modem's input silent.
    out[0] = out[1] = sample;
}

inline void playbackFrame(int16_t *out, int16_t sample, bool speaker) {
    // The D211's physical stereo sink exposes the bottom loudspeaker on
    // the left and the receiver on the right. Never feed both.
    out[0] = speaker ? sample : 0;
    out[1] = speaker ? 0 : sample;
}

// Butterworth two-pole high-pass.
class HighPass {
public:
    HighPass(int hz, int rate) {
        const double k = std::tan(3.141592653589793 * hz / rate);
        const double q = std::sqrt(2.) * k;
        b = 1. / (1. + q + k*k);
        a1 = 2. * (k*k - 1.) * b;
        a2 = (1. - q + k*k) * b;
    }
    double operator()(double x) {
        const double y = b * (x - 2. * x1 + x2) - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        return y;
    }

private:
    double a1, a2, b, x1 = 0., x2 = 0., y1 = 0., y2 = 0.;
};

// The media crossover removes much of the body of speech. Retain the
// midrange on the receiver at a bounded level, with a gentle treble shelf.
class Receiver {
public:
    explicit Receiver(int rate) : lowCut(360, rate), alpha(1. - std::exp(-2. * 3.141592653589793 * 2300 / rate)) {}
    double operator()(double x) {
        const auto sample = lowCut(x);
        smooth += alpha * (sample - smooth);
        return .33 * sample + .67 * smooth;
    }
private:
    HighPass lowCut;
    double alpha, smooth = 0.;
};

class Level {
public:
    Level(double gain, double limit, int rate, double release = .25)
        : maxGain(gain), ceiling(limit), decay(std::exp(-1. / (rate * release))) {}

    int16_t operator()(double x) {
        envelope = std::max(std::abs(x), decay * envelope);
        const double gain = std::min(maxGain, ceiling / std::max(1., envelope));
        return static_cast<int16_t>(std::round(std::clamp(x * gain, -ceiling, ceiling)));
    }

private:
    double maxGain, ceiling, decay, envelope = 0.;
};

// A silent far end still leaves a few steps of noise on the line, and the
// gains above turn that into audible hiss. Fade out only what stays below
// any speech. It opens within milliseconds and closes after a short hold.
class LineNoise {
public:
    explicit LineNoise(int rate)
        : decay(std::exp(-1. / (rate * .2))), open(1. - std::exp(-1. / (rate * .002))),
          close(1. - std::exp(-1. / (rate * .05))) {}

    double operator()(double x) {
        envelope = std::max(std::abs(x), decay * envelope);
        const double level = std::min(1., envelope / quietest);
        const double target = std::max(.05, level * level);
        gain += (target > gain ? open : close) * (target - gain);
        return x * gain;
    }

private:
    static constexpr double quietest = 24.;
    double decay, open, close, envelope = 0., gain = 1.;
};
} // namespace Voice
