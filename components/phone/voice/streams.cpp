#include "streams.h"

#include <cstring>

namespace Voice {
namespace {
constexpr auto sink = "alsa_output.platform-sound.HiFi__Speaker__sink";
constexpr auto source = "alsa_input.platform-sound.HiFi__Mic__source";
}

MicGain microphoneGain(const pa_source_info &source, MicGain fallback) {
    const auto *props = source.proplist;
    const char *applied = props ? pa_proplist_gets(props, "omarchy.microphone.gain-applied") : nullptr;
    return applied && !strcmp(applied, "true") ? MicGain::Unity : fallback;
}

Streams::Streams(int hz, int call, Mode &mode, const char *app, MicGain raw)
    : path(hz, mode), rate(hz), name(app), rawGain(raw), selectedGain(raw),
      controls(call, mode, [this](Mode next) { return change(next); }) {}

void Streams::release(pa_stream *&s) {
    if (s) {
        pa_stream_disconnect(s);
        pa_stream_unref(s);
        s = nullptr;
    }
}

void Streams::releaseMic() {
    if (micInfo) {
        pa_operation_cancel(micInfo);
        pa_operation_unref(micInfo);
        micInfo = nullptr;
    }
    checkedMic = false;
    release(mic);
}

Streams::~Streams() {
    releaseMic();
    release(ear);
    if (ctx) {
        pa_context_disconnect(ctx);
        pa_context_unref(ctx);
    }
    if (loop)
        pa_mainloop_free(loop);
}

bool Streams::start() {
    loop = pa_mainloop_new();
    if (!loop)
        return false;
    ctx = pa_context_new(pa_mainloop_get_api(loop), name);
    return ctx && pa_context_connect(ctx, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) >= 0;
}

bool Streams::change(Mode next) {
    if (path.muted() && !next.muted && !stream(mic, true)) {
        releaseMic();
        return false;
    }
    if (next.muted)
        releaseMic();
    path.change(next);
    return true;
}

// Bind to the built-in endpoints even if the default changes mid-call.
// PipeWire converts to the card rate. Keep the two hardware channels distinct.
bool Streams::stream(pa_stream *&s, bool record) {
    if (!s) {
        const pa_sample_spec spec{PA_SAMPLE_S16LE, uint32_t(rate), uint8_t(record ? 1 : 2)};
        pa_channel_map map;
        if (record)
            pa_channel_map_init_mono(&map);
        else
            pa_channel_map_init_stereo(&map);
        auto *properties = pa_proplist_new();
        pa_proplist_sets(properties, PA_PROP_MEDIA_ROLE, "phone");
        pa_proplist_sets(properties, "node.dont-reconnect", "true");
        s = pa_stream_new_with_proplist(ctx, record ? "Phone microphone" : "Phone call",
                                        &spec, &map, properties);
        pa_proplist_free(properties);
        if (!s)
            return false;
        if (!record)
            pa_stream_set_underflow_callback(s, [](pa_stream *, void *data) {
                ++static_cast<Streams *>(data)->underruns;
            }, this);
        const uint32_t chunk = (rate / 50) * spec.channels * sizeof(int16_t);
        pa_buffer_attr attr{chunk * 6, chunk * 3, chunk * 2, chunk / 2, chunk};
        auto flags = pa_stream_flags_t(PA_STREAM_DONT_MOVE | PA_STREAM_NO_REMIX_CHANNELS |
                                       PA_STREAM_ADJUST_LATENCY | PA_STREAM_AUTO_TIMING_UPDATE |
                                       PA_STREAM_INTERPOLATE_TIMING);
        int rc = record ? pa_stream_connect_record(s, source, &attr, flags)
                        : pa_stream_connect_playback(s, sink, &attr, flags, nullptr, nullptr);
        if (rc < 0)
            return false;
    }
    if (pa_stream_get_state(s) == PA_STREAM_READY) {
        const char *target = pa_stream_get_device_name(s);
        return target && !strcmp(target, record ? source : sink);
    }
    return PA_STREAM_IS_GOOD(pa_stream_get_state(s));
}

bool Streams::micReady() {
    if (checkedMic)
        return true;
    // The raw and processed sources can have the same name. Look up this
    // stream's actual source once per open, before processing the first sample.
    if (!micInfo) {
        selectedGain = rawGain;
        micInfo = pa_context_get_source_info_by_index(ctx, pa_stream_get_device_index(mic),
            [](pa_context *, const pa_source_info *info, int end, void *data) {
                auto *self = static_cast<Streams *>(data);
                if (!end && info && info->index == pa_stream_get_device_index(self->mic))
                    self->selectedGain = microphoneGain(*info, self->rawGain);
            }, this);
    }
    if (micInfo) {
        if (pa_operation_get_state(micInfo) == PA_OPERATION_RUNNING)
            return false;
        pa_operation_unref(micInfo);
        micInfo = nullptr;
    }
    path.setMicGain(selectedGain);
    checkedMic = true;
    return true;
}

bool Streams::read() {
    if (path.muted() || !mic || pa_stream_get_state(mic) != PA_STREAM_READY || !micReady())
        return true;
    for (int i = 0; i < 8; ++i) {
        const void *data = nullptr;
        size_t len = 0;
        if (pa_stream_peek(mic, &data, &len) < 0)
            return false;
        if (!len)
            break;
        if (data) {
            if (path.speaker() && canPlay()) {
                pa_usec_t out, in;
                int negOut, negIn;
                if (pa_stream_get_latency(ear, &out, &negOut) >= 0 &&
                    pa_stream_get_latency(mic, &in, &negIn) >= 0 && !negOut && !negIn)
                    path.setDelay(int((out + in) / 1000));
            }
            auto *samples = static_cast<const int16_t *>(data);
            const auto n = len / sizeof(int16_t);
            for (size_t j = 0; j < n; ++j)
                inputPeak = std::max(inputPeak, std::abs(int(samples[j])));
            received += n;
            path.record(samples, n);
        } else {
            ++holes;
            path.resetInput();
        }
        if (pa_stream_drop(mic) < 0)
            return false;
    }
    return true;
}

bool Streams::service() {
    if (announced)
        controls.service();
    for (int i = 0; i < 16; ++i) {
        int rc = pa_mainloop_iterate(loop, 0, nullptr);
        if (rc < 0)
            return false;
        if (!rc)
            break;
    }
    const auto state = pa_context_get_state(ctx);
    if (state != PA_CONTEXT_READY)
        return PA_CONTEXT_IS_GOOD(state);
    return stream(ear, false) && (path.muted() || stream(mic, true)) && read();
}

bool Streams::canPlay() const { return ear && pa_stream_get_state(ear) == PA_STREAM_READY; }

bool Streams::write() {
    if (!canPlay() || !path.listening.size())
        return true;
    // Preserve unconsumed samples on partial server requests.
    const auto bytes = pa_stream_writable_size(ear);
    if (bytes == size_t(-1))
        return false;
    size_t available = bytes / (2 * sizeof(int16_t));
    while (available && path.listening.size()) {
        const size_t n = std::min({size_t(320), available, path.listening.size()});
        int16_t stereo[640];
        for (size_t i = 0; i < n; ++i) {
            path.render(&stereo[2 * i]);
            outputPeak = std::max(outputPeak, std::abs(int(stereo[2 * i + !path.speaker()])));
        }
        if (pa_stream_write(ear, stereo, n * 2 * sizeof(int16_t), nullptr, 0, PA_SEEK_RELATIVE) < 0)
            return false;
        played += n;
        available -= n;
    }
    return true;
}
} // namespace Voice
