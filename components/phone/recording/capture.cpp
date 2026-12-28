#include "capture.h"
#include "streams.h"

#include <algorithm>
#include <cstring>

namespace Recording {
namespace {

// How far the file stays behind, so that both sides have arrived.
constexpr int64_t Behind = Rate * 3 / 10;
// A muted microphone is noticed a moment late. What came in by then goes too.
constexpr int64_t MuteMargin = Rate / 5;
// Two clocks may drift this far apart before a side is put back in place.
constexpr int64_t Drift = Rate / 10;

bool ofCall(const char *name, const pa_proplist *properties, const char *wanted) {
    const char *role = pa_proplist_gets(properties, PA_PROP_MEDIA_ROLE);
    return name && role && !strcmp(role, "phone") && !strcmp(name, wanted);
}

} // namespace

// ------------------------------------------------------------------- tracks

void Track::add(int64_t now, const int16_t *samples, size_t count) {
    const int64_t end = m_first + int64_t(m_samples.size());
    const int64_t begin = now - int64_t(count);
    if (begin - end > Drift || (m_samples.empty() && begin > end))
        m_samples.insert(m_samples.end(), size_t(begin - end), 0);
    else if (end - begin > Drift)
        cut(std::max(begin, m_first));
    m_samples.insert(m_samples.end(), samples, samples + count);
}

int16_t Track::take() {
    ++m_first;
    if (m_samples.empty())
        return 0;
    const int16_t sample = m_samples.front();
    m_samples.pop_front();
    return sample;
}

void Track::cut(int64_t from) {
    const int64_t keep = std::clamp<int64_t>(from - m_first, 0, int64_t(m_samples.size()));
    m_samples.resize(size_t(keep));
}

// ------------------------------------------------------------------ capture

Capture::Capture() : m_start(Clock::now()), m_path(Rate, m_mode), m_level(4., 12500., Rate) {}

Capture::~Capture() {
    close(m_near);
    close(m_far);
    if (m_context) {
        pa_context_set_state_callback(m_context, nullptr, nullptr);
        pa_context_set_subscribe_callback(m_context, nullptr, nullptr);
        pa_context_disconnect(m_context);
        pa_context_unref(m_context);
    }
    if (m_loop)
        pa_mainloop_free(m_loop);
}

bool Capture::start() {
    m_loop = pa_mainloop_new();
    if (!m_loop)
        return false;
    m_context = pa_context_new(pa_mainloop_get_api(m_loop), "Phone recording");
    if (!m_context)
        return false;
    pa_context_set_subscribe_callback(m_context, [](pa_context *, pa_subscription_event_type_t, uint32_t, void *self) {
        static_cast<Capture *>(self)->m_changed = true;
    }, this);
    m_start = Clock::now();
    return pa_context_connect(m_context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) >= 0;
}

int64_t Capture::position() const {
    const auto now = m_paused ? m_pausedAt : Clock::now();
    return std::chrono::duration_cast<std::chrono::microseconds>(now - m_start).count() * Rate / 1000000;
}

void Capture::pause(bool on) {
    if (on == m_paused)
        return;
    if (on) {
        m_pausedAt = Clock::now();
        m_paused = true;
        close(m_near);
        close(m_far);
    } else {
        // The recording goes on where it stopped, without the time between.
        m_start += Clock::now() - m_pausedAt;
        m_paused = false;
        m_changed = true;
    }
}

bool Capture::service(int waitMs) {
    pa_mainloop_prepare(m_loop, waitMs * 1000);
    if (pa_mainloop_poll(m_loop) < 0 || pa_mainloop_dispatch(m_loop) < 0)
        return false;
    while (pa_mainloop_iterate(m_loop, 0, nullptr) > 0) {}
    const auto state = pa_context_get_state(m_context);
    if (state != PA_CONTEXT_READY)
        return PA_CONTEXT_IS_GOOD(state);
    if (!m_subscribed) {
        m_subscribed = m_changed = true;
        const auto mask = pa_subscription_mask_t(PA_SUBSCRIPTION_MASK_SINK_INPUT | PA_SUBSCRIPTION_MASK_SOURCE_OUTPUT);
        if (auto *operation = pa_context_subscribe(m_context, mask, nullptr, nullptr))
            pa_operation_unref(operation);
    }
    if (m_changed && !m_pending && !m_paused)
        look();
    for (Side *side : {&m_far, &m_near})
        if (side->stream && !PA_STREAM_IS_GOOD(pa_stream_get_state(side->stream))) {
            // Try again when the list of streams changes next.
            close(*side);
            m_changed = true;
        }
    readFar();
    readNear();
    return true;
}

// Asks which streams the call has now.
void Capture::look() {
    m_changed = false;
    m_far.wanted = m_near.wanted = PA_INVALID_INDEX;
    m_pending = 2;
    pa_operation *operations[] = {
        pa_context_get_sink_input_info_list(m_context, [](pa_context *, const pa_sink_input_info *info, int end, void *data) {
            auto *self = static_cast<Capture *>(data);
            if (end) {
                self->found();
            } else if (ofCall(info->name, info->proplist, "Phone call")) {
                self->m_far.wanted = info->index;
                self->m_far.device = info->sink;
            }
        }, this),
        pa_context_get_source_output_info_list(m_context, [](pa_context *, const pa_source_output_info *info, int end, void *data) {
            auto *self = static_cast<Capture *>(data);
            if (end) {
                self->found();
            } else if (ofCall(info->name, info->proplist, "Phone microphone")) {
                self->m_near.wanted = info->index;
                self->m_near.device = info->source;
            }
        }, this)};
    for (auto *operation : operations) {
        if (operation)
            pa_operation_unref(operation);
        else
            --m_pending;
    }
}

void Capture::found() {
    if (--m_pending || m_paused)
        return;
    if (m_near.stream && m_near.wanted != m_near.index) {
        close(m_near);
        m_nearTrack.cut(position() - MuteMargin);
        m_path.resetInput();
    }
    if (m_far.stream && m_far.wanted != m_far.index)
        close(m_far);
    if (!m_far.stream && m_far.wanted != PA_INVALID_INDEX) {
        auto *operation = pa_context_get_sink_info_by_index(m_context, m_far.device,
            [](pa_context *, const pa_sink_info *info, int end, void *data) {
                auto *self = static_cast<Capture *>(data);
                if (!end && !self->m_far.stream && !self->m_paused)
                    self->open(self->m_far, info->monitor_source_name, true);
            }, this);
        if (operation)
            pa_operation_unref(operation);
    }
    if (!m_near.stream && m_near.wanted != PA_INVALID_INDEX) {
        auto *operation = pa_context_get_source_info_by_index(m_context, m_near.device,
            [](pa_context *, const pa_source_info *info, int end, void *data) {
                auto *self = static_cast<Capture *>(data);
                if (!end && info && info->index == self->m_near.device &&
                    self->m_near.wanted != PA_INVALID_INDEX && !self->m_near.stream && !self->m_paused) {
                    self->m_path.setMicGain(Voice::microphoneGain(*info, Voice::MicGain::Adaptive));
                    self->open(self->m_near, info->name, false);
                }
            }, this);
        if (operation)
            pa_operation_unref(operation);
    }
}

void Capture::close(Side &side) {
    if (side.stream) {
        pa_stream_disconnect(side.stream);
        pa_stream_unref(side.stream);
    }
    side.stream = nullptr;
    side.index = PA_INVALID_INDEX;
}

void Capture::open(Side &side, const std::string &source, bool farEnd) {
    const pa_sample_spec spec{PA_SAMPLE_S16LE, Rate, uint8_t(farEnd ? 2 : 1)};
    pa_channel_map map;
    if (farEnd)
        pa_channel_map_init_stereo(&map);
    else
        pa_channel_map_init_mono(&map);
    auto *properties = pa_proplist_new();
    // Once the call's stream is gone, ours must not go on with another one.
    pa_proplist_sets(properties, "node.dont-reconnect", "true");
    side.stream = pa_stream_new_with_proplist(m_context, farEnd ? "Recording of the far end" : "Recording of the microphone",
                                              &spec, &map, properties);
    pa_proplist_free(properties);
    if (!side.stream)
        return;
    side.index = side.wanted;
    if (farEnd && pa_stream_set_monitor_stream(side.stream, side.wanted) < 0)
        return close(side);
    const uint32_t chunk = Rate / 50 * spec.channels * sizeof(int16_t);
    const pa_buffer_attr buffer{uint32_t(-1), uint32_t(-1), uint32_t(-1), uint32_t(-1), chunk};
    const auto flags = pa_stream_flags_t(PA_STREAM_DONT_MOVE | PA_STREAM_NO_REMIX_CHANNELS | PA_STREAM_ADJUST_LATENCY);
    if (pa_stream_connect_record(side.stream, source.c_str(), &buffer, flags) < 0)
        close(side);
}

void Capture::setSpeaker(bool on) {
    if (on != m_mode.speaker)
        m_path.change({false, on});
}

void Capture::readFar() {
    std::vector<int16_t> samples;
    while (m_far.stream && pa_stream_get_state(m_far.stream) == PA_STREAM_READY) {
        const void *data = nullptr;
        size_t length = 0;
        if (pa_stream_peek(m_far.stream, &data, &length) < 0 || !length)
            break;
        const auto *stereo = static_cast<const int16_t *>(data);
        for (size_t i = 0; i < length / (2 * sizeof(int16_t)); ++i) {
            // The speaker is on the left and the earpiece on the right, and
            // only one of them plays.
            const int left = stereo ? stereo[2 * i] : 0, right = stereo ? stereo[2 * i + 1] : 0;
            m_left += (std::abs(left) - m_left) / (Rate * .05);
            m_right += (std::abs(right) - m_right) / (Rate * .05);
            const auto sample = int16_t(std::clamp(left + right, -32768, 32767));
            m_path.reference(sample);
            samples.push_back(m_level(sample));
        }
        pa_stream_drop(m_far.stream);
    }
    if (samples.empty())
        return;
    m_heard = true;
    m_farTrack.add(position(), samples.data(), samples.size());
    if (std::max(m_left, m_right) > 20.)
        setSpeaker(m_left > m_right);
}

void Capture::readNear() {
    std::vector<int16_t> samples;
    while (m_near.stream && pa_stream_get_state(m_near.stream) == PA_STREAM_READY) {
        const void *data = nullptr;
        size_t length = 0;
        if (pa_stream_peek(m_near.stream, &data, &length) < 0 || !length)
            break;
        const auto *input = static_cast<const int16_t *>(data);
        // The queue behind record() is short.
        for (size_t i = 0, n = length / sizeof(int16_t); i < n; i += 160) {
            const size_t count = std::min<size_t>(160, n - i);
            if (input)
                m_path.record(input + i, count);
            while (m_path.speech.size())
                samples.push_back(m_path.speech.pop());
        }
        pa_stream_drop(m_near.stream);
    }
    if (samples.empty())
        return;
    m_heard = true;
    m_nearTrack.add(position(), samples.data(), samples.size());
}

std::vector<Frame> Capture::take(bool all) {
    const int64_t until = position() - (all ? 0 : Behind);
    std::vector<Frame> frames;
    for (; m_taken < until; ++m_taken)
        frames.push_back({m_farTrack.take(), m_nearTrack.take()});
    return frames;
}
} // namespace Recording
