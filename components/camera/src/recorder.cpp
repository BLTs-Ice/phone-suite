#include "recorder.h"

#include <QByteArray>
#include <QList>
#include <QMutex>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/display.h>
#include <libavutil/opt.h>
}

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

namespace {

// The NAL units of an Annex B buffer: where each begins, past its start
// code, and where it ends.
struct Nal {
    size_t begin;
    size_t end;
};

QList<Nal> nals(const uint8_t *data, size_t size) {
    QList<Nal> found;
    size_t at = 0;
    while (at + 3 <= size) {
        if (data[at] == 0 && data[at + 1] == 0 && data[at + 2] == 1) {
            if (!found.isEmpty()) {
                // The zeros before a start code belong to it.
                size_t end = at;
                while (end > found.last().begin && data[end - 1] == 0)
                    --end;
                found.last().end = end;
            }
            found << Nal{at + 3, size};
            at += 3;
        } else {
            ++at;
        }
    }
    return found;
}

// A parameter set: what a player needs before the first picture.
bool isParameterSet(uint8_t first, bool hevc) {
    if (hevc) {
        const int type = (first >> 1) & 0x3f;
        return type >= 32 && type <= 34; // VPS, SPS, PPS
    }
    const int type = first & 0x1f;
    return type == 7 || type == 8; // SPS, PPS
}

bool isPicture(uint8_t first, bool hevc) {
    if (hevc)
        return ((first >> 1) & 0x3f) < 32;
    const int type = first & 0x1f;
    return type >= 1 && type <= 5;
}

} // namespace

struct Recorder::Private {
    Setup setup;
    AVFormatContext *out = nullptr;
    AVStream *pictures = nullptr;
    AVStream *sounds = nullptr;
    AVCodecContext *aac = nullptr;
    AVFrame *block = nullptr;
    AVPacket *packet = nullptr;
    bool started = false;
    bool broken = false;
    int frames = 0;
    // The first picture's time: where the file's own time begins.
    int64_t origin = 0;
    int64_t lastPicture = -1;

    // Sound as it came in, waiting for pump().
    struct Chunk {
        int64_t time;
        std::vector<float> samples;
    };
    QMutex mutex;
    QList<Chunk> incoming;
    // Sound on its way into the encoder, and the place in the file, in
    // samples, of the first of them.
    std::vector<float> pending;
    int64_t cursor = 0;
    bool anchored = false;

    void encode(bool flush);
    void write(AVStream *stream, AVRational base);
};

Recorder::Recorder() : d(new Private) {
    // The libraries' remarks, such as the encoder's statistics, are not
    // the app's to print.
    av_log_set_level(AV_LOG_ERROR);
}

Recorder::~Recorder() {
    end();
}

int Recorder::frames() const {
    return d->frames;
}

bool Recorder::begin(const Setup &setup) {
    end();
    d.reset(new Private);
    d->setup = setup;
    if (avformat_alloc_output_context2(&d->out, nullptr, "mp4", setup.file.toLocal8Bit().constData()) < 0)
        return false;
    d->packet = av_packet_alloc();
    d->pictures = avformat_new_stream(d->out, nullptr);
    if (!d->packet || !d->pictures)
        return false;
    AVCodecParameters *picture = d->pictures->codecpar;
    picture->codec_type = AVMEDIA_TYPE_VIDEO;
    picture->codec_id = setup.hevc ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264;
    picture->width = setup.size.width();
    picture->height = setup.size.height();
    picture->format = AV_PIX_FMT_YUVJ420P;
    // The name Apple's players know HEVC in an MP4 by.
    if (setup.hevc)
        picture->codec_tag = MKTAG('h', 'v', 'c', '1');
    // The camera's pictures are full-range BT.601 with sRGB's curve; the
    // file says so as the stream does.
    picture->color_range = AVCOL_RANGE_JPEG;
    picture->color_primaries = AVCOL_PRI_BT709;
    picture->color_trc = AVCOL_TRC_IEC61966_2_1;
    picture->color_space = AVCOL_SPC_SMPTE170M;
    d->pictures->time_base = AVRational{1, 90000};
    d->pictures->avg_frame_rate = AVRational{setup.rate, 1};
    if (setup.rotation) {
        AVPacketSideData *turn = av_packet_side_data_new(&picture->coded_side_data, &picture->nb_coded_side_data,
                                                        AV_PKT_DATA_DISPLAYMATRIX, 9 * sizeof(int32_t), 0);
        if (turn)
            av_display_rotation_set(reinterpret_cast<int32_t *>(turn->data), setup.rotation);
    }
    if (setup.sound) {
        // iOS's sound for a video: AAC at 44.1 kHz, 96 kbit/s a channel.
        const AVCodec *codec = avcodec_find_encoder(AV_CODEC_ID_AAC);
        d->aac = codec ? avcodec_alloc_context3(codec) : nullptr;
        if (d->aac) {
            d->aac->sample_rate = soundRate;
            d->aac->sample_fmt = AV_SAMPLE_FMT_FLTP;
            d->aac->bit_rate = 96000;
            av_channel_layout_default(&d->aac->ch_layout, 1);
            d->aac->time_base = AVRational{1, soundRate};
            d->aac->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
            d->block = av_frame_alloc();
            if (!d->block || avcodec_open2(d->aac, codec, nullptr) < 0)
                avcodec_free_context(&d->aac);
        }
        if (d->aac) {
            d->sounds = avformat_new_stream(d->out, nullptr);
            if (!d->sounds || avcodec_parameters_from_context(d->sounds->codecpar, d->aac) < 0)
                return false;
            d->sounds->time_base = AVRational{1, soundRate};
        }
    }
    return avio_open(&d->out->pb, setup.file.toLocal8Bit().constData(), AVIO_FLAG_WRITE) >= 0;
}

void Recorder::Private::write(AVStream *stream, AVRational base) {
    av_packet_rescale_ts(packet, base, stream->time_base);
    packet->stream_index = stream->index;
    if (av_interleaved_write_frame(out, packet) < 0)
        broken = true;
    av_packet_unref(packet);
}

void Recorder::video(const uint8_t *data, size_t size, int64_t time, bool key) {
    if (!d->out || !d->out->pb || d->broken || !size)
        return;
    const bool hevc = d->setup.hevc;
    const QList<Nal> units = nals(data, size);
    bool picture = false;
    for (const Nal &unit : units)
        picture = picture || (unit.end > unit.begin && isPicture(data[unit.begin], hevc));
    if (!d->started) {
        // The parameter sets, wherever the encoder first gives them, are
        // what the file's header is written from.
        QByteArray sets;
        for (const Nal &unit : units) {
            if (unit.end > unit.begin && isParameterSet(data[unit.begin], hevc)) {
                sets.append("\0\0\0\1", 4);
                sets.append(reinterpret_cast<const char *>(data + unit.begin), qsizetype(unit.end - unit.begin));
            }
        }
        if (sets.isEmpty())
            return;
        AVCodecParameters *parameters = d->pictures->codecpar;
        parameters->extradata = static_cast<uint8_t *>(av_mallocz(size_t(sets.size()) + AV_INPUT_BUFFER_PADDING_SIZE));
        if (!parameters->extradata) {
            d->broken = true;
            return;
        }
        memcpy(parameters->extradata, sets.constData(), size_t(sets.size()));
        parameters->extradata_size = int(sets.size());
        // In fragments of a second each, at the key frames, while it is
        // recorded; an ordinary MP4 once it is finished.
        AVDictionary *options = nullptr;
        av_dict_set(&options, "movflags", "+hybrid_fragmented+frag_keyframe", 0);
        const int wrote = avformat_write_header(d->out, &options);
        av_dict_free(&options);
        if (wrote < 0) {
            d->broken = true;
            return;
        }
        d->started = true;
        d->origin = time;
    }
    if (!picture)
        return;
    // Never backwards, and never twice the same: a player takes neither.
    int64_t stamp = av_rescale_q(time - d->origin, AVRational{1, 1000000}, AVRational{1, 90000});
    if (stamp <= d->lastPicture)
        stamp = d->lastPicture + 1;
    d->lastPicture = stamp;
    if (av_new_packet(d->packet, int(size)) < 0) {
        d->broken = true;
        return;
    }
    memcpy(d->packet->data, data, size);
    d->packet->pts = d->packet->dts = stamp;
    d->packet->duration = 90000 / qMax(1, d->setup.rate);
    if (key)
        d->packet->flags |= AV_PKT_FLAG_KEY;
    d->write(d->pictures, AVRational{1, 90000});
    ++d->frames;
}

void Recorder::sound(const float *samples, size_t count, int64_t time) {
    if (!d->aac || !count)
        return;
    QMutexLocker lock(&d->mutex);
    d->incoming << Private::Chunk{time, std::vector<float>(samples, samples + count)};
    // Before the first picture there is nothing to set the sound against;
    // only the last moments of it are kept.
    while (d->incoming.size() > 200)
        d->incoming.removeFirst();
}

void Recorder::Private::encode(bool flush) {
    const size_t size = size_t(aac->frame_size > 0 ? aac->frame_size : 1024);
    size_t taken = 0;
    while (pending.size() - taken >= size || (flush && pending.size() > taken)) {
        const size_t count = std::min(size, pending.size() - taken);
        block->nb_samples = int(size);
        block->format = AV_SAMPLE_FMT_FLTP;
        block->sample_rate = Recorder::soundRate;
        av_channel_layout_copy(&block->ch_layout, &aac->ch_layout);
        if (av_frame_get_buffer(block, 0) < 0) {
            broken = true;
            return;
        }
        float *to = reinterpret_cast<float *>(block->data[0]);
        std::copy(pending.begin() + long(taken), pending.begin() + long(taken + count), to);
        // The last block is filled out with silence.
        std::fill(to + count, to + size, 0.0f);
        block->pts = cursor;
        cursor += int64_t(size);
        taken += count;
        const int sent = avcodec_send_frame(aac, block);
        av_frame_unref(block);
        if (sent < 0) {
            broken = true;
            return;
        }
        while (avcodec_receive_packet(aac, packet) == 0)
            write(sounds, aac->time_base);
    }
    pending.erase(pending.begin(), pending.begin() + long(taken));
    if (flush) {
        avcodec_send_frame(aac, nullptr);
        while (avcodec_receive_packet(aac, packet) == 0)
            write(sounds, aac->time_base);
    }
}

void Recorder::pump() {
    if (!d->aac || !d->started || d->broken)
        return;
    QList<Private::Chunk> chunks;
    {
        QMutexLocker lock(&d->mutex);
        chunks.swap(d->incoming);
    }
    for (Private::Chunk &chunk : chunks) {
        // Where the chunk belongs in the file, by the time it was captured.
        const int64_t place = av_rescale(chunk.time - d->origin, soundRate, 1000000);
        const int64_t next = d->cursor + int64_t(d->pending.size());
        size_t skip = 0;
        if (!d->anchored) {
            // The encoder's first block carries none of the sound (it is
            // what the decoder needs to get going), so the file's first
            // block is left to it and the sound begins after: what came
            // before that is left out, and what begins later waits in
            // silence, so the sound has no hole for a player to close.
            const int64_t first = d->aac->frame_size > 0 ? d->aac->frame_size : 1024;
            if (place + int64_t(chunk.samples.size()) <= first)
                continue;
            if (place < first)
                skip = size_t(first - place);
            else
                d->pending.insert(d->pending.end(), size_t(place - first), 0.0f);
            d->cursor = first;
            d->anchored = true;
        } else if (place - next > soundRate / 10) {
            // The microphone lost a stretch: silence keeps what follows
            // in its place. Smaller differences are the clock's jitter,
            // and the samples simply follow one another.
            d->pending.insert(d->pending.end(), size_t(place - next), 0.0f);
        }
        d->pending.insert(d->pending.end(), chunk.samples.begin() + long(skip), chunk.samples.end());
    }
    d->encode(false);
}

bool Recorder::end() {
    if (!d->out)
        return false;
    bool whole = false;
    if (d->started) {
        if (d->aac && !d->broken) {
            pump();
            // Sound past the last picture would outlast the video.
            const int64_t last = av_rescale(d->lastPicture, soundRate, 90000) + soundRate / qMax(1, d->setup.rate);
            const int64_t have = d->cursor + int64_t(d->pending.size());
            if (have > last)
                d->pending.resize(size_t(qMax<int64_t>(0, last - d->cursor)));
            d->encode(true);
        }
        whole = av_write_trailer(d->out) >= 0 && !d->broken && d->frames > 0;
    }
    if (d->out->pb)
        whole = avio_closep(&d->out->pb) >= 0 && whole;
    avformat_free_context(d->out);
    d->out = nullptr;
    avcodec_free_context(&d->aac);
    av_frame_free(&d->block);
    av_packet_free(&d->packet);
    return whole;
}

struct Microphone::Private {
    Recorder *recorder = nullptr;
    pw_thread_loop *loop = nullptr;
    pw_stream *stream = nullptr;
    spa_hook hook{};

    static void process(void *data) {
        auto *self = static_cast<Private *>(data);
        pw_buffer *buffer = pw_stream_dequeue_buffer(self->stream);
        if (!buffer)
            return;
        const spa_data &samples = buffer->buffer->datas[0];
        if (samples.data && samples.chunk->size >= sizeof(float)) {
            const size_t count = samples.chunk->size / sizeof(float);
            // The graph's clock is CLOCK_MONOTONIC: this cycle began at
            // now, and the block's first sample reached the microphone the
            // device's delay before that (the delay counts back to the
            // oldest sample the device held, which is the first one here).
            pw_time when{};
            timespec fallback{};
            clock_gettime(CLOCK_MONOTONIC, &fallback);
            int64_t begin = int64_t(fallback.tv_sec) * 1000000 + fallback.tv_nsec / 1000
                - int64_t(count) * 1000000 / Recorder::soundRate;
            if (pw_stream_get_time_n(self->stream, &when, sizeof(when)) == 0 && when.rate.denom && when.now) {
                begin = when.now / 1000;
                begin -= when.delay * 1000000 * int64_t(when.rate.num) / int64_t(when.rate.denom);
            }
            self->recorder->sound(static_cast<const float *>(SPA_PTROFF(samples.data, samples.chunk->offset, void)),
                                  count, begin);
        }
        pw_stream_queue_buffer(self->stream, buffer);
    }
};

Microphone::Microphone() : d(new Private) {}

Microphone::~Microphone() {
    end();
}

bool Microphone::begin(Recorder *recorder) {
    end();
    static const pw_stream_events events = [] {
        pw_stream_events table{};
        table.version = PW_VERSION_STREAM_EVENTS;
        table.process = Private::process;
        return table;
    }();
    pw_init(nullptr, nullptr);
    d->recorder = recorder;
    d->loop = pw_thread_loop_new("camera-microphone", nullptr);
    if (!d->loop)
        return false;
    d->stream = pw_stream_new_simple(pw_thread_loop_get_loop(d->loop), "Camera",
                                     pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Capture",
                                                       PW_KEY_MEDIA_ROLE, "Camera", nullptr),
                                     &events, d.get());
    uint8_t space[1024];
    spa_pod_builder builder = SPA_POD_BUILDER_INIT(space, sizeof(space));
    spa_audio_info_raw wanted{};
    wanted.format = SPA_AUDIO_FORMAT_F32;
    wanted.rate = Recorder::soundRate;
    wanted.channels = 1;
    wanted.position[0] = SPA_AUDIO_CHANNEL_MONO;
    const spa_pod *parameters[1] = {spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &wanted)};
    const auto flags = pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS);
    if (!d->stream || pw_stream_connect(d->stream, PW_DIRECTION_INPUT, PW_ID_ANY, flags, parameters, 1) < 0
        || pw_thread_loop_start(d->loop) < 0) {
        end();
        return false;
    }
    return true;
}

void Microphone::end() {
    if (d->loop)
        pw_thread_loop_stop(d->loop);
    if (d->stream)
        pw_stream_destroy(d->stream);
    if (d->loop)
        pw_thread_loop_destroy(d->loop);
    d->stream = nullptr;
    d->loop = nullptr;
}
