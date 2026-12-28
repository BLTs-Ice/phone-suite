// phone-transcribe MODEL RECORDING [OTHER_LANGUAGE MY_LANGUAGE]
// Only progress and the final JSON array go to stdout. No temporary audio,
// credentials, network client or microphone are needed.
#include "models.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <ggml.h>
#include <sndfile.h>
#include <whisper.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>
#include <vector>

namespace {
constexpr int Rate = WHISPER_SAMPLE_RATE;
constexpr int Block = 60 * Rate;
constexpr int MaxTurn = 25 * Rate;
constexpr int Threads = 2;

whisper_model_loader reader(QFile &file) {
    return {&file, [](void *ctx, void *data, size_t size) {
                return size_t(qMax<qint64>(0, static_cast<QFile *>(ctx)->read(static_cast<char *>(data), size)));
            },
            [](void *ctx) { return static_cast<QFile *>(ctx)->atEnd(); },
            [](void *ctx) { static_cast<QFile *>(ctx)->close(); }};
}

// Also verify models installed by hand. Hash and load the same open file.
const Speech::Model *verified(QFile &file) {
    if (!file.open(QIODevice::ReadOnly))
        return nullptr;
    for (const auto &model : Speech::Models) {
        if (QFileInfo(file).fileName() != model.file || file.size() != model.bytes)
            continue;
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (hash.addData(&file) && hash.result().toHex() == model.sha256 && file.seek(0))
            return &model;
    }
    return nullptr;
}

struct Turn {
    qint64 start, end; // milliseconds on the original stereo timeline
    int channel;
    QString language, text;
};

// A long uninterrupted sentence can exceed Whisper's 30-second window.
// Prefer the quietest 20 ms in the last five seconds for the cut.
int cut(const std::vector<float> &samples, int start) {
    constexpr int step = Rate / 50;
    int split = start + MaxTurn;
    double lowest = 1e30;
    for (int i = split - step; i >= start + MaxTurn - 5 * Rate; i -= step) {
        double energy = 0;
        for (int j = i; j < i + step; ++j)
            energy += samples[j] * samples[j];
        if (energy < lowest) {
            lowest = energy;
            split = i + step / 2;
        }
    }
    return split;
}

struct Recognizer {
    whisper_context *speech;
    whisper_vad_context *vad;
    std::array<const char *, 2> languages;
    std::vector<Turn> turns;
    qint64 frames;
    int minContext;
    int progress = -1;

    void report(qint64 processed) {
        const int percent = std::min<qint64>(99, processed * 50 / frames);
        if (percent > progress) {
            std::printf("progress %d\n", percent);
            progress = percent;
        }
    }

    bool recognize(const float *samples, int size, qint64 at, int channel) {
        auto params = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
        params.n_threads = Threads;
        // Whisper normally encodes 30 seconds even for a short answer.
        // Keep two seconds of padding. Base needs more context than the
        // larger models to recognize the language switch in our call test.
        params.audio_ctx = std::clamp(size / (Rate / 50) + 100, minContext, 1500);
        params.language = languages[channel];
        params.translate = false;
        params.no_context = true;
        params.single_segment = true;
        params.no_timestamps = true;
        params.print_progress = params.print_realtime = params.print_timestamps = false;
        params.greedy.best_of = 1;
        params.temperature_inc = 0;
        params.suppress_nst = true;
        if (whisper_full(speech, params, samples, size) != 0)
            return false;
        QString text;
        for (int i = 0; i < whisper_full_n_segments(speech); ++i)
            text += QString::fromUtf8(whisper_full_get_segment_text(speech, i));
        text = text.simplified();
        if (!text.isEmpty())
            turns.push_back({at * 1000 / Rate, (at + size) * 1000 / Rate, channel,
                             QString::fromLatin1(whisper_lang_str(whisper_full_lang_id(speech))), text});
        return true;
    }

    // Keep at most one unfinished turn across a block boundary. Each side
    // has its own buffer, its own VAD pass and its own language detection.
    bool process(std::vector<float> &audio, int channel, qint64 until, qint64 other, bool last) {
        const int length = int(audio.size());
        const qint64 offset = until - length;
        auto params = whisper_vad_default_params();
        params.min_speech_duration_ms = 160;
        params.min_silence_duration_ms = 650;
        params.speech_pad_ms = 180;
        std::unique_ptr<whisper_vad_segments, decltype(&whisper_vad_free_segments)> spans(
            whisper_vad_segments_from_samples(vad, params, audio.data(), length), whisper_vad_free_segments);
        if (!spans)
            return false;
        // Carry the last second even when a word has only just started
        // and has not yet passed the detector's minimum duration.
        int discard = last ? length : length - Rate;
        for (int i = 0; i < whisper_vad_segments_n_segments(spans.get()); ++i) {
            int begin = int(whisper_vad_segments_get_segment_t0(spans.get(), i) * (Rate / 100));
            const int end = std::min(length, int(whisper_vad_segments_get_segment_t1(spans.get(), i) * (Rate / 100)));
            while (end - begin > MaxTurn) {
                const int split = cut(audio, begin);
                if (!recognize(audio.data() + begin, split - begin, offset + begin, channel))
                    return false;
                report(other + offset + split);
                begin = split;
            }
            if (!last && end > length - Rate) {
                discard = begin;
                break;
            }
            if (end > begin && !recognize(audio.data() + begin, end - begin, offset + begin, channel))
                return false;
            report(other + offset + end);
        }
        audio.erase(audio.begin(), audio.begin() + discard);
        report(other + offset + discard);
        return true;
    }

    bool run(SNDFILE *recording) {
        std::array<std::vector<float>, 2> tracks;
        std::vector<float> input(2 * Block);
        report(0);
        for (qint64 pos = 0; pos < frames;) {
            const int count = int(std::min<qint64>(Block, frames - pos));
            if (sf_readf_float(recording, input.data(), count) != count || sf_error(recording))
                return false;
            for (int side = 0; side < 2; ++side) {
                auto &audio = tracks[side];
                audio.reserve(audio.size() + count);
                for (int i = 0; i < count; ++i)
                    audio.push_back(input[2 * i + side]);
                const qint64 other = pos + (side ? count : 0) - qint64(tracks[1 - side].size());
                if (!process(audio, side, pos + count, other, pos + count == frames))
                    return false;
            }
            pos += count;
        }
        std::stable_sort(turns.begin(), turns.end(), [](const Turn &a, const Turn &b) { return a.start < b.start; });
        QJsonArray result;
        for (const auto &turn : turns)
            result.append(QJsonObject{{"start", turn.start}, {"end", turn.end}, {"side", turn.channel ? "me" : "other"},
                                      {"language", turn.language}, {"text", turn.text}});
        return std::puts(QJsonDocument(result).toJson(QJsonDocument::Compact).constData()) >= 0;
    }
};
} // namespace

int main(int argc, char **argv) {
    if (argc != 3 && argc != 5)
        return 2;
    prctl(PR_SET_DUMPABLE, 0);
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    setpriority(PRIO_PROCESS, 0, 10);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    // On allocation failure, let the UI offer a smaller model. Do not
    // launch a debugger or print a backtrace from a private call.
    std::set_new_handler([] { std::_Exit(5); });
    ggml_set_abort_callback([](const char *) { std::_Exit(5); });
    whisper_log_set([](ggml_log_level, const char *, void *) {}, nullptr);
    const std::array<const char *, 2> languages{argc == 5 ? argv[3] : "auto", argc == 5 ? argv[4] : "auto"};
    for (const char *code : languages)
        if (QByteArray(code) != "auto" && whisper_lang_id(code) < 0)
            return 2;
    SF_INFO info{};
    std::unique_ptr<SNDFILE, decltype(&sf_close)> file(sf_open(argv[2], SFM_READ, &info), sf_close);
    if (!file || info.channels != 2 || info.samplerate != Rate || info.frames <= 0)
        return 3;

    QFile model(QFile::decodeName(argv[1]));
    const auto *weights = verified(model);
    if (!weights)
        return 4;
    auto loader = reader(model);
    auto params = whisper_context_default_params();
    params.use_gpu = false;
    std::unique_ptr<whisper_context, decltype(&whisper_free)> speech(whisper_init_with_params(&loader, params), whisper_free);
    if (!speech || !whisper_is_multilingual(speech.get()))
        return 5;

    QFile detector(":/silero.bin");
    if (!detector.open(QIODevice::ReadOnly))
        return 5;
    auto vadLoader = reader(detector);
    auto options = whisper_vad_default_context_params();
    options.use_gpu = false;
    options.n_threads = 1;
    std::unique_ptr<whisper_vad_context, decltype(&whisper_vad_free)> vad(
        whisper_vad_init_with_params(&vadLoader, options), whisper_vad_free);
    if (!vad)
        return 5;
    Recognizer recognizer{speech.get(), vad.get(), languages, {}, info.frames, weights->minAudioContext};
    return recognizer.run(file.get()) ? 0 : 5;
}
