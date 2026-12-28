#include "callpath.h"
#include "residualecho.h"

#include <algorithm>
#include <numeric>
#include <vector>
#include <modules/audio_processing/include/audio_processing.h>

namespace Voice {
namespace {
Level loudspeaker(int rate) {
    // Quieter syllables can take the full gain. Back off on strong peaks
    // with headroom for conversion to the 48 kHz physical output.
    return Level(4.45, 30000., rate, .075);
}
}
// Only on speaker, and only with the microphone open. PipeWire, the baseband
// and the codec need not agree on buffer sizes. WebRTC wants exactly 10 ms.
// The float interface also covers the modem's 24 kHz wire clock.
struct CallPath::Echo {
    // The canceller leaves much more echo of a quiet microphone.
    float lift;
    rtc::scoped_refptr<webrtc::AudioProcessing> apm{webrtc::AudioProcessingBuilder().Create()};
    webrtc::StreamConfig config;
    std::vector<float> far, near;
    ResidualEcho residual;
    size_t in = 0, out = 0;
    int delay = 60, farAgo = 0;

    Echo(int rate, double gain)
        : lift(float(std::clamp(gain / 5., 1., 8.))), config(rate, 1), far(config.num_frames()), near(config.num_frames()), residual(rate) {
        webrtc::AudioProcessing::Config options;
        options.echo_canceller.enabled = true;
        apm->ApplyConfig(options);
    }

    void reference(int16_t sample) {
        residual.render(sample);
        farAgo = std::abs(int(sample)) > 1500 ? 0 : farAgo + 1;
        far[out++] = sample / 32768.f;
        if (out == config.num_frames()) {
            float *channel = far.data();
            apm->ProcessReverseStream(&channel, config, config, &channel);
            out = 0;
        }
    }

    double power() const { return std::inner_product(near.begin(), near.end(), near.begin(), 0.); }

    void microphone(int16_t sample, CallPath &path) {
        near[in++] = sample / 32768.f;
        if (in == config.num_frames()) {
            float *channel = near.data();
            const auto [low, high] = std::minmax_element(near.begin(), near.end());
            if (std::max(-*low, *high) * lift > 1.f && lift > 1.f) {
                // The speaker is louder than that. Start again without.
                lift = 1.f;
                apm->Initialize();
            }
            for (float &value : near)
                value *= lift;
            const double before = power();
            apm->set_stream_delay_ms(delay);
            if (apm->ProcessStream(&channel, config, config, &channel) != 0)
                std::fill_n(channel, in, 0.f);
            residual.analyze(channel, in, path.toNetwork.lift() / lift);
            // The user's voice passes the canceller nearly whole. While the far
            // end speaks, and until the room is quiet, nothing is sure.
            const bool echo = farAgo < config.sample_rate_hz() * 3 / 10 || residual.heard() || power() < .25 * before;
            for (size_t i = 0; i < in; ++i)
                path.speech.push(residual.apply(path.toNetwork(path.rumble(near[i] / lift * 32768.), echo)));
            in = 0;
        }
    }
};

CallPath::CallPath(int hz, Mode &initial)
    : rate(hz), mode(initial), receiver(hz), lineNoise(hz), rumble(100, hz),
      toEar(8., 9000., hz), toSpeaker(loudspeaker(hz)), toNetwork(hz) {
    if (speaker() && !muted())
        echo = std::make_unique<Echo>(rate, toNetwork.lift());
}

CallPath::~CallPath() = default;

void CallPath::setMicGain(MicGain gain) {
    if (gain == toNetwork.mode())
        return;
    // Never carry learned gain, queued speech or partial echo frames across inputs.
    resetInput();
    toNetwork = Loudness(rate, gain);
    if (echo)
        echo = std::make_unique<Echo>(rate, toNetwork.lift());
}

void CallPath::resetInput() {
    speech.clear();
    primed = false;
    rumble = HighPass(100, rate);
    if (toNetwork.mode() != MicGain::Adaptive)
        toNetwork = Loudness(rate, toNetwork.mode());
    if (echo)
        echo->in = 0;
}

void CallPath::change(Mode next) {
    if (next.muted == muted() && next.speaker == speaker())
        return;
    // Discard the entire pre-mute input path, including partial echo frames.
    // A channel switch alone keeps the existing speech queue and its clock.
    if (next.muted != muted())
        resetInput();
    if (next.speaker != speaker()) {
        speakerMix = 0.;
        toSpeaker = loudspeaker(rate);
    }
    mode = next;
    echo.reset();
    if (speaker() && !muted())
        echo = std::make_unique<Echo>(rate, toNetwork.lift());
}

void CallPath::setDelay(int ms) {
    if (echo)
        echo->delay = std::clamp(ms, 0, 250);
}

void CallPath::listen(int16_t x) { listening.push(toEar(lineNoise(receiver(x)))); }

void CallPath::render(int16_t *stereo) {
    // The bottom speaker is heard at arm's length. Ramp up over 80 ms.
    // Apply gain *after* the queue so even a switch with a full buffer
    // cannot leak the louder signal to the receiver. Feed AEC the result.
    int16_t sample = listening.pop();
    if (speaker()) {
        speakerMix = std::min(1., speakerMix + 1. / (rate * .08));
        sample = int16_t(std::round(sample + (toSpeaker(sample) - sample) * speakerMix));
    }
    playbackFrame(stereo, sample, speaker());
    reference(sample);
}

void CallPath::reference(int16_t sample) {
    if (echo)
        echo->reference(sample);
}

void CallPath::record(const int16_t *input, size_t n) {
    if (muted())
        return;
    for (size_t i = 0; i < n; ++i) {
        if (echo)
            echo->microphone(input[i], *this);
        else
            speech.push(toNetwork(rumble(input[i])));
    }
}
} // namespace Voice
