#include "callpath.h"
#include "residualecho.h"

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
    rtc::scoped_refptr<webrtc::AudioProcessing> apm{webrtc::AudioProcessingBuilder().Create()};
    webrtc::StreamConfig config;
    std::vector<float> far, near;
    ResidualEcho residual;
    size_t in = 0, out = 0;
    int delay = 60;

    explicit Echo(int rate)
        : config(rate, 1), far(config.num_frames()), near(config.num_frames()), residual(rate) {
        webrtc::AudioProcessing::Config options;
        options.echo_canceller.enabled = true;
        apm->ApplyConfig(options);
    }

    void reference(int16_t sample) {
        residual.render(sample);
        far[out++] = sample / 32768.f;
        if (out == config.num_frames()) {
            float *channel = far.data();
            apm->ProcessReverseStream(&channel, config, config, &channel);
            out = 0;
        }
    }

    void microphone(int16_t sample, CallPath &path) {
        near[in++] = sample / 32768.f;
        if (in == config.num_frames()) {
            float *channel = near.data();
            apm->set_stream_delay_ms(delay);
            if (apm->ProcessStream(&channel, config, config, &channel) != 0)
                std::fill_n(channel, in, 0.f);
            residual.analyze(channel, in);
            for (size_t i = 0; i < in; ++i)
                path.speech.push(residual.apply(path.toNetwork(path.rumble(near[i] * 32768.))));
            in = 0;
        }
    }
};

CallPath::CallPath(int hz, Mode &initial)
    : rate(hz), mode(initial), receiver(hz), lineNoise(hz), rumble(100, hz),
      toEar(8., 9000., hz), toNetwork(2.5, 12500., hz), toSpeaker(loudspeaker(hz)) {
    if (speaker() && !muted())
        echo = std::make_unique<Echo>(rate);
}

CallPath::~CallPath() = default;

void CallPath::resetInput() {
    speech.clear();
    primed = false;
    rumble = HighPass(100, rate);
    toNetwork = Level(2.5, 12500., rate);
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
        echo = std::make_unique<Echo>(rate);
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
