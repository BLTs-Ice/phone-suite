#include "audio.h"
#include "streams.h"

#include <QElapsedTimer>
#include <QLoggingCategory>
#include <alsa/asoundlib.h>

namespace {
// ALSA sets the DMA buffer geometry. The I2S bus is externally clocked.
constexpr int nominal = 16000;
constexpr int period = nominal / 50;

struct Meter {
    int peak = 0;
    unsigned long long count = 0;
    void add(int16_t x) {
        peak = std::max(peak, std::abs(int(x)));
        ++count;
    }
};

struct Pcm {
    snd_pcm_t *pcm = nullptr;
    snd_pcm_sframes_t capacity = 0;
    ~Pcm() {
        if (pcm) {
            snd_pcm_drop(pcm);
            snd_pcm_close(pcm);
        }
    }

    bool open(snd_pcm_stream_t direction) {
        int rc = snd_pcm_open(&pcm, "hw:Plus,4", direction, SND_PCM_NONBLOCK);
        if (rc >= 0)
            rc = snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED,
                                    2, nominal, 0, 80000);
        if (rc >= 0 && direction == SND_PCM_STREAM_CAPTURE)
            rc = snd_pcm_start(pcm);
        if (rc >= 0 && direction == SND_PCM_STREAM_PLAYBACK) {
            capacity = snd_pcm_avail(pcm);
            if (capacity <= 0)
                rc = -EIO;
        }
        if (rc < 0)
            qWarning("phone-voice: modem %s: %s", direction == SND_PCM_STREAM_CAPTURE ? "rx" : "tx",
                     snd_strerror(rc));
        return rc >= 0;
    }
};
} // namespace

struct Audio::Impl {
    Pcm rx, tx;
    std::unique_ptr<Voice::Streams> sound;
    int call;
    Voice::Mode &mode;
    QElapsedTimer timer;
    qint64 lastRx = 0, lastTx = 0, lastMic = 0, lastEar = 0, lastReport = 0;
    bool stats;
    Meter dl, other, ul;
    Voice::Clock clock;
    unsigned int txMissing = 0;
    bool announced = false;

    Impl(bool report, int id, Voice::Mode &state) : call(id), mode(state), stats(report) { timer.start(); }

    bool ready() const {
        return sound && sound->canPlay() && sound->played && ul.count > size_t(tx.capacity) &&
               (mode.muted || (sound->received && sound->path.primed));
    }

    bool downlink(qint64 now) {
        int16_t raw[period * 2];
        for (int i = 0; i < 5; ++i) {
            const auto n = snd_pcm_readi(rx.pcm, raw, period);
            if (!n || n == -EAGAIN)
                break;
            if (n < 0) {
                qWarning("phone-voice: downlink: %s", snd_strerror(n));
                return false;
            }
            lastRx = now;
            for (int j = 0; j < n; ++j) {
                dl.add(raw[j * 2]);
                other.add(raw[j * 2 + 1]);
                if (sound && sound->canPlay())
                    sound->path.listen(raw[j * 2]);
            }
        }
        if (!sound)
            return true;
        const auto before = sound->played;
        if (!sound->write())
            return false;
        if (sound->played != before)
            lastEar = now;
        return true;
    }

    bool uplink(qint64 now) {
        auto space = snd_pcm_avail(tx.pcm);
        if (space < 0) {
            qWarning("phone-voice: uplink: %s", snd_strerror(space));
            return false;
        }
        // Let the transmitter run with about two periods of headroom after
        // its initial fill. Missing samples are always silence.
        if (snd_pcm_state(tx.pcm) == SND_PCM_STATE_RUNNING)
            space -= std::max<snd_pcm_sframes_t>(0, tx.capacity - 2 * period);
        auto &speech = sound->path.speech;
        auto &primed = sound->path.primed;
        if (!mode.muted && speech.size() >= 3 * period)
            primed = true;
        while (space > 0) {
            const int n = std::min<snd_pcm_sframes_t>(space, period);
            int16_t samples[period * 2];
            for (int i = 0; i < n; ++i)
                Voice::modemFrame(&samples[2 * i], (!mode.muted && primed) ? speech.peek(i) : 0);
            const auto written = snd_pcm_writei(tx.pcm, samples, n);
            if (written == -EAGAIN || !written)
                break;
            if (written < 0) {
                qWarning("phone-voice: modem write: %s", snd_strerror(written));
                return false;
            }
            if (primed) {
                if (size_t(written) > speech.size())
                    txMissing += size_t(written) - speech.size();
                speech.consume(written);
            }
            for (int i = 0; i < written; ++i)
                ul.add(samples[2 * i]);
            space -= written;
            lastTx = now;
        }
        return true;
    }

    bool advance() {
        auto now = timer.elapsed();
        if (!rx.pcm && !rx.open(SND_PCM_STREAM_CAPTURE))
            return false;
        if (sound) {
            const auto before = sound->received;
            if (!sound->service()) {
                qWarning("phone-voice: sound server or built-in route unavailable");
                return false;
            }
            if (sound->received != before || mode.muted)
                lastMic = now;
        }
        if (!downlink(now))
            return false;
        if (now - lastRx > (dl.count ? 350 : 2500)) {
            qWarning("phone-voice: modem clock stopped");
            return false;
        }
        if (!tx.pcm) {
            const int measured = clock.observe(now, dl.count);
            if (!measured)
                return true;
            if (measured < 0) {
                qWarning("phone-voice: unstable modem clock");
                return false;
            }
            qInfo("phone-voice: modem clock %d Hz", measured);
            sound = std::make_unique<Voice::Streams>(measured, call, mode, "Phone");
            if (!tx.open(SND_PCM_STREAM_PLAYBACK) || !sound->start())
                return false;
            lastEar = lastMic = now;
        }
        if (!uplink(now))
            return false;
        if (now - lastTx > 350 || now - lastMic > 2000 || now - lastEar > 2000 ||
            (!announced && !ready() && now > 4000)) {
            qWarning("phone-voice: audio stalled");
            return false;
        }
        if (!announced && ready()) {
            sound->controlsReady();
            announced = true;
            qInfo("phone-voice: call audio active");
        }
        if (stats && now - lastReport >= 1000) {
            qInfo("rx=%llu/%d/%d ear=%llu/%d mic=%llu/%d tx=%llu/%d queues=%zu/%zu "
                  "drops=%zu/%zu underruns=%u/%u/%u", dl.count, dl.peak, other.peak, sound->played,
                  sound->outputPeak, sound->received, sound->inputPeak, ul.count, ul.peak,
                  sound->path.listening.size(), sound->path.speech.size(), sound->path.listening.lost(),
                  sound->path.speech.lost(), sound->underruns, sound->holes, txMissing);
            dl.peak = other.peak = sound->outputPeak = sound->inputPeak = ul.peak = 0;
            lastReport = now;
        }
        return true;
    }
};

Audio::Audio(bool stats, int id, Voice::Mode &mode) : d(std::make_unique<Impl>(stats, id, mode)) {}
Audio::~Audio() = default;
bool Audio::advance() { return d->advance(); }
