// A synthetic, externally clocked modem. This target links the same
// audio.cpp and user bus client as the phone. Only ALSA's PCM API is fake.
// Run in the private PipeWire instance of tools/test-call-controls.
#include "audio.h"
#include "callpath.h"
#include "phoneclient.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QElapsedTimer>
#include <filesystem>
#include <QProcess>
#include <alsa/asoundlib.h>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#ifdef NDEBUG
#error The modem fixture needs assertions
#endif

namespace {
QElapsedTimer elapsed;
unsigned frames = 0, written = 0, voiced = 0;
int hz = 16000;
}

struct _snd_pcm {
    snd_pcm_stream_t stream;
    bool playing = false;
    qint64 mark = 0;
};

int snd_pcm_open(snd_pcm_t **p, const char *name, snd_pcm_stream_t stream, int flags) {
    assert(!strcmp(name, "hw:Plus,4") && (flags & SND_PCM_NONBLOCK));
    *p = new _snd_pcm{stream};
    return 0;
}
int snd_pcm_set_params(snd_pcm_t *, snd_pcm_format_t fmt, snd_pcm_access_t access,
                       unsigned ch, unsigned rate, int, unsigned) {
    assert(ch == 2 && fmt == SND_PCM_FORMAT_S16_LE && rate == 16000 && access == SND_PCM_ACCESS_RW_INTERLEAVED);
    return 0;
}
int snd_pcm_drop(snd_pcm_t *) { return 0; }
int snd_pcm_close(snd_pcm_t *p) { delete p; return 0; }
int snd_pcm_start(snd_pcm_t *p) { p->mark = elapsed.elapsed(); return 0; }
snd_pcm_state_t snd_pcm_state(snd_pcm_t *p) { return p->playing ? SND_PCM_STATE_RUNNING : SND_PCM_STATE_PREPARED; }

snd_pcm_sframes_t snd_pcm_avail(snd_pcm_t *p) {
    // One partial write per 5 ms of the simulated wire clock.
    return !p->playing ? 1280 : 640 + std::max<qint64>(0, (elapsed.elapsed() - p->mark) / 5) * hz / 200;
}

snd_pcm_sframes_t snd_pcm_writei(snd_pcm_t *p, const void *raw, snd_pcm_uframes_t n) {
    assert(p->stream == SND_PCM_STREAM_PLAYBACK);
    if (!p->playing) {
        p->mark = elapsed.elapsed();
        p->playing = true;
    } else {
        p->mark += n * 1000 / hz;
    }
    auto *s = static_cast<const int16_t *>(raw);
    for (size_t i = 0; i < n; ++i) {
        assert(s[2*i] == s[2*i+1]);
        ++written;
        if (s[2*i])
            ++voiced;
    }
    return n;
}

snd_pcm_sframes_t snd_pcm_readi(snd_pcm_t *p, void *raw, snd_pcm_uframes_t n) {
    assert(p->stream == SND_PCM_STREAM_CAPTURE);
    if (elapsed.elapsed() - p->mark < 5)
        return -EAGAIN;
    assert(n >= unsigned(hz/200));
    n = hz/200;
    auto *s = static_cast<int16_t *>(raw);
    for (size_t i = 0; i < n; ++i) {
        s[2*i] = static_cast<int16_t>(1950 * std::sin(2*M_PI*(frames++)*500/hz));
        s[2*i+1] = 0;
    }
    p->mark += 5;
    return n;
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    assert(argc == 2);
    const QByteArray server = qgetenv("PULSE_SERVER");
    assert(server.startsWith("unix:/tmp/") && server.endsWith("/run/pulse/native"));
    assert(!qgetenv("ORIGINAL_NET").isEmpty() &&
           std::filesystem::read_symlink("/proc/self/ns/net") != qgetenv("ORIGINAL_NET").toStdString());
    hz = std::atoi(argv[1]);
    assert(hz == 8000 || hz == 16000 || hz == 24000);
    auto bus = QDBusConnection::sessionBus();
    assert(bus.registerService("org.omarchy.PhoneApp"));
    DBusPhoneClient client;
    Voice::Mode mode;
    QProcess input;
    input.start("pacat", {"-p", "-d", "synthetic_input", "--channels=1", "--rate=16000",
                          "--format=s16le", "--latency-msec=40", "--raw"});
    assert(input.waitForStarted(1400));
    std::vector<int16_t> samples(320);
    for (int i = 0; i < 320; ++i)
        samples[i] = static_cast<int16_t>(3500 * std::sin(2*M_PI*i*950/16000));
    elapsed.start();
    Audio audio(false, 7, mode);
    auto advance = [&](int ms) {
        auto end = elapsed.elapsed() + ms;
        while (elapsed.elapsed() < end) {
            app.processEvents();
            if (input.bytesToWrite() < 1920)
                input.write(reinterpret_cast<const char *>(samples.data()), 640);
            assert(audio.advance());
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
    };
    auto change = [&](PhoneClient::Control control, bool on) {
        bool done = false;
        client.setAudio(7, control, on, [&](bool ok, const QString &) { assert(ok); done = true; });
        advance(150);
        assert(done && (control == PhoneClient::Control::Mute ? mode.muted : mode.speaker) == on);
    };
    advance(1200);
    assert(client.voice().id == 7 && voiced > 100);
    change(PhoneClient::Control::Mute, true);
    const auto frozen = voiced, before = written;
    advance(1400);
    change(PhoneClient::Control::Speaker, true);
    advance(1100);
    assert(voiced == frozen && written > before + unsigned(hz)*2);
    change(PhoneClient::Control::Mute, false);
    advance(850);
    assert(voiced > frozen + 100);
    change(PhoneClient::Control::Speaker, false);
    advance(300);
    assert(!mode.muted && !mode.speaker);
    input.terminate();
    input.waitForFinished(900);
    std::printf("CS %d Hz, %u frames: identical slots, mute, speaker and unmute OK\n", hz, written);
}
