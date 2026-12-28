#include "callgate.h"
#include "signalpath.h"
#ifdef PHONE_CALL_AUDIO
#include "callpath.h"
#include "residualecho.h"
#include "streams.h"
#include <cstring>
#include <random>
#endif

#include <QtTest>

namespace {
QJsonObject eventFor(int id, const QString &state) {
    return {{"id", id}, {"state", state}};
}

QJsonObject statusFor(int id, const QString &state) {
    return {{"call_id", id}, {"call", state}};
}
} // namespace

class VoiceTests : public QObject {
    Q_OBJECT

private slots:
    void selectsTheWireRateAfterDmaStarts() {
        for (int rate : {8000, 16000, 24000}) {
            Voice::Clock clock;
            QCOMPARE(clock.observe(100, 0), 0);
            QCOMPARE(clock.observe(400, 320), 0);
            QCOMPARE(clock.observe(410, 320), 0);
            QCOMPARE(clock.observe(560, 320 + rate * 160 / 1000), rate);
        }
        Voice::Clock stalled;
        QCOMPARE(stalled.observe(100, 320), 0);
        QCOMPARE(stalled.observe(720, 320), -1);
    }

    void microphoneUsesBothSlotsAndTheEarpieceOnlyUsesRight() {
        int16_t frame[2]{};
        for (int x : {0, -32768, 42, 32767}) {
            Voice::modemFrame(frame, int16_t(x));
            QCOMPARE(frame[0], x);
            QCOMPARE(frame[1], x);
            Voice::playbackFrame(frame, int16_t(x), false);
            QCOMPARE(frame[0], 0);
            QCOMPARE(frame[1], x);
            Voice::playbackFrame(frame, int16_t(x), true);
            QCOMPARE(frame[0], x);
            QCOMPARE(frame[1], 0);
        }
    }

#ifdef PHONE_CALL_AUDIO
    void onlyAnExplicitSourceFlagDisablesGain() {
        using Voice::MicGain;
        pa_source_info source{};
        source.name = "alsa_input.platform-sound.HiFi__Mic__source";
        source.description = "Bottom Microphone";
        std::unique_ptr<pa_proplist, decltype(&pa_proplist_free)> props(pa_proplist_new(), pa_proplist_free);
        for (auto fallback : {MicGain::Adaptive, MicGain::Fixed}) {
            source.proplist = nullptr;
            QCOMPARE(Voice::microphoneGain(source, fallback), fallback);
            pa_proplist_clear(props.get());
            source.proplist = props.get();
            QCOMPARE(Voice::microphoneGain(source, fallback), fallback);
            for (auto value : {"false", "", "unrecognized", "true-ish", "true"}) {
                QCOMPARE(pa_proplist_sets(source.proplist, "omarchy.microphone.gain-applied", value), 0);
                QCOMPARE(Voice::microphoneGain(source, fallback), !std::strcmp(value, "true") ? MicGain::Unity : fallback);
            }
        }
    }

    void onlyLimitMicrophonesWithSystemGain() {
        using Voice::MicGain;
        for (const int rate : {8000, 16000, 24000}) {
            Voice::Mode mode;
            Voice::CallPath path(rate, mode);
            for (const auto gain : {MicGain::Fixed, MicGain::Unity, MicGain::Fixed, MicGain::Unity}) {
                path.setMicGain(gain);
                QCOMPARE(path.speech.size(), 0U);
                QVERIFY(!path.primed);
                Voice::HighPass highPass(100, rate);
                Voice::Level expected(gain == MicGain::Unity ? 1. : 2.5, 12500., rate);
                // Include quiet words, a sudden overload and recovery.
                for (int i = 0; i < rate * 2; ++i) {
                    const double level = i < rate / 2 ? 2. : i == rate ? 31000. : 430.;
                    const auto sample = int16_t(std::round(level * std::cos(2 * M_PI * 750 * i / rate)));
                    path.record(&sample, 1);
                    QCOMPARE(path.speech.pop(), expected(highPass(sample)));
                }
                path.change({true, false});
                path.change({false, false});
                const int16_t speech = 750;
                path.record(&speech, 1);
                const auto value = path.speech.peek(0);
                QVERIFY(gain == MicGain::Unity ? value > 600 && value <= 750 : value > 1500);
                path.primed = true;
            }
            path.setMicGain(MicGain::Adaptive);
            const int16_t sample = 750;
            path.record(&sample, 1);
            QVERIFY(path.speech.pop() > 1500);
        }
    }

    void muteDiscardsSpeechAndSurvivesReopen() {
        for (const int hz : {8000, 16000, 24000}) {
            Voice::Mode mode;
            Voice::CallPath path(hz, mode);
            const int16_t talk[] = {2240, -2201, 2300};
            path.record(talk, 3);
            path.primed = true;
            QVERIFY(path.speech.peek(0));
            path.change({true, false});
            QVERIFY(!path.primed);
            QCOMPARE(path.speech.size(), 0U);
            path.change({true, true});
            path.record(talk, 3);
            QVERIFY(mode.speaker && mode.muted);
            QCOMPARE(path.speech.size(), 0U);
            Voice::CallPath retry(hz, mode);
            int16_t stereo[2]{};
            retry.listen(3100);
            retry.render(stereo);
            QVERIFY(stereo[0] && !stereo[1]);
            retry.record(talk, 3);
            QCOMPARE(retry.speech.size(), 0U);
            retry.change({false, true});
            // A partial 10 ms frame must never cross a mute boundary.
            retry.record(talk, 3);
            retry.change({true, true});
            retry.change({false, false});
            int16_t zero[16]{};
            retry.record(zero, 16);
            for (int i = 0; i < 16; ++i)
                QCOMPARE(retry.speech.pop(), 0);
            retry.record(talk, 3);
            QVERIFY(retry.speech.peek(0));
            retry.listen(-3200);
            retry.render(stereo);
            QVERIFY(!stereo[0] && stereo[1]);
        }
    }

    void speakerGainNeverReachesTheEarpiece() {
        for (const int hz : {8000, 16000, 24000}) {
            Voice::Mode mode;
            Voice::CallPath path(hz, mode);
            int16_t pair[2];
            path.change({true, true});
            for (int i = 0; i < hz/10; ++i) {
                path.listening.push(9000);
                path.render(pair);
                QVERIFY(pair[0] >= 9000 && pair[0] <= 30000);
                if (!i) QVERIFY(pair[0] < 9050);
                QCOMPARE(pair[1], 0);
            }
            QCOMPARE(pair[0], 30000);
            path.listening.push(-9000);
            path.listening.push(9000);
            path.change({false, true});
            path.render(pair);
            QCOMPARE(pair[0], -30000);
            path.change({false, false});
            path.render(pair);
            QCOMPARE(pair[0], 0);
            QCOMPARE(pair[1], 9000);
            path.change({true, true});
            for (int i = 0; i < hz/10; ++i) {
                path.listening.push(4000);
                path.render(pair);
            }
            QCOMPARE(pair[0], 17800);
            QCOMPARE(pair[1], 0);
            // Alternating strong and quiet speech stays inside the ceiling.
            for (int i = 0; i < hz; ++i) {
                path.listening.push(int16_t((i % 50 < 10 ? 9000 : 4000) * std::sin(i*.31)));
                path.render(pair);
                QVERIFY(std::abs(pair[0]) <= 30000);
                QCOMPARE(pair[1], 0);
            }
        }
    }

    void silentLineStaysQuietAndSpeechIsUntouched() {
        for (const int hz : {8000, 16000, 24000}) {
            for (const bool speaker : {false, true}) {
                Voice::Mode mode{true, speaker};
                Voice::CallPath path(hz, mode);
                std::mt19937 random(7);
                std::normal_distribution<double> line(0., 1.5);
                int16_t pair[2];
                const auto rms = [&](double seconds, auto input) {
                    double sum = 0.;
                    const int n = int(hz * seconds);
                    for (int i = 0; i < n; ++i) {
                        path.listen(int16_t(std::round(input(i))));
                        path.render(pair);
                        const double out = pair[speaker ? 0 : 1];
                        sum += out * out;
                    }
                    return std::sqrt(sum / n);
                };
                const auto noise = [&](int) { return line(random); };
                const auto tone = [&](double peak) {
                    return [=](int i) { return peak * std::sin(2*M_PI*900*i/hz); };
                };
                rms(1.5, noise);
                const double hiss = rms(1., noise);
                // Quiet speech right after silence: at most a soft first 10 ms.
                const double onset = rms(.02, tone(60));
                const double quiet = rms(.5, tone(60));
                qInfo("%d Hz speaker %d: hiss %.1f, onset %.0f, quiet speech %.0f", hz, speaker,
                      hiss, onset, quiet);
                QVERIFY(hiss < (speaker ? 6. : 2.));
                QVERIFY(onset > .5 * quiet);
                QVERIFY(quiet > (speaker ? 1000. : 200.));
                // A short pause between syllables does not close the path.
                rms(.1, [](int) { return 0; });
                QVERIFY(rms(.02, tone(60)) > .8 * quiet);
            }
        }
    }

    // Syllables of a third of a second with short breaks over steady noise,
    // then a silent room.
    void everyMicrophoneIsAsLoudAsACall() {
        struct { const char *name; double voice, noise; } mics[] = {
            {"iPhone 8 Plus", 260, 1.5}, {"laptop", 3000, 12}, {"noisy headset", 9000, 80}, {"too loud", 25000, 40}};
        for (const int hz : {8000, 16000, 24000}) {
            for (const auto &mic : mics) {
                Voice::Loudness loudness(hz);
                std::minstd_rand random(4);
                double most = 0., spoken = 0., hiss = 0., start = 0.;
                int words = 0, breaks = 0;
                for (int i = 0; i < hz * 12; ++i) {
                    const double t = double(i) / hz;
                    const bool word = t > 1 && t < 8 && std::fmod(t, .5) < .33;
                    const double noise = mic.noise * (int(random() % 2001) - 1000) / 1000.;
                    // The device gives zeros before it starts.
                    const double out = t < .1 ? loudness(0.) : loudness(noise + (word ? mic.voice * std::sin(2*M_PI*600*t) : 0.));
                    most = std::max(most, std::abs(out));
                    if (t < 1)
                        start = std::max(start, std::abs(out));
                    if (word && t > 2)
                        spoken += out * out, ++words;
                    if (t > 11)
                        hiss += out * out, ++breaks;
                }
                spoken = std::sqrt(spoken / words);
                hiss = std::sqrt(hiss / breaks);
                qInfo("%d Hz %s: voice %.0f of %.0f, start %.0f, silent room %.0f", hz, mic.name, spoken, mic.voice / std::sqrt(2.), start, hiss);
                QVERIFY(spoken > 6000 && most <= 12500);
                QVERIFY(start <= std::max(110., 2.6 * mic.noise));
                QVERIFY(hiss < std::max(70., 1.6 * mic.noise));
            }
        }
    }

    void aKnockOnThePhoneDoesNotHideTheVoice() {
        Voice::Loudness loudness(16000);
        double after = 0.;
        for (int i = 0; i < 16000 * 8; ++i) {
            const double t = i / 16000.;
            const bool knock = t > 3 && t < 3.005;
            const double out = loudness(knock ? 9000. : std::fmod(t, .5) < .33 ? 260 * std::sin(2*M_PI*600*t) : std::sin(i * 2.1));
            if (t > 7)
                after = std::max(after, std::abs(out));
        }
        qInfo("4 s after a knock: %.0f", after);
        QVERIFY(after > 3500);
    }

    // The user speaks, turns the speaker on and listens. What the quiet
    // microphone hears of the speaker must not be lifted like the voice.
    void aQuietMicrophoneDoesNotReturnTheSpeaker() {
        for (const int hz : {8000, 16000, 24000}) {
            Voice::Mode mode;
            Voice::CallPath path(hz, mode);
            const int n = hz / 100;
            std::vector<double> history(6 * n);
            std::vector<int16_t> mic(n);
            std::minstd_rand random(99);
            double echo = 0., voice = 0.;
            for (int frame = 0; frame < 1000; ++frame) {
                const bool user = frame < 200 || frame >= 700, far = !user && frame % 60 < 45;
                if (frame == 200) {
                    path.change({false, true});
                    path.setDelay(60);
                }
                for (int j = 0; j < n; ++j) {
                    const int index = frame * n + j;
                    int16_t pair[2];
                    path.listen(far ? int(random() % 1801) - 900 : 0);
                    path.render(pair);
                    double heard = (mode.speaker ? history[index % history.size()] / 60. : 0.) + (int(random() % 3) - 1);
                    history[index % history.size()] = pair[0];
                    if (user && frame % 50 < 33)
                        heard += 260 * std::sin(2*M_PI*index*600./hz);
                    mic[j] = int16_t(std::lround(heard));
                }
                path.record(mic.data(), n);
                for (int j = 0; j < n; ++j) {
                    const double sample = path.speech.pop();
                    if (frame >= 400 && !user)
                        echo += sample * sample;
                    if (frame >= 800)
                        voice += sample * sample;
                }
            }
            echo = std::sqrt(echo / (300 * n));
            voice = std::sqrt(voice / (200 * n));
            qInfo("quiet microphone, speaker, %d Hz: echo %.0f, voice %.0f", hz, echo, voice);
            QVERIFY(voice > 3000 && echo < voice / 10);
        }
    }

    void speakerRejectsDelayedEchoAndKeepsNearSpeech_data() {
        QTest::addColumn<Voice::MicGain>("gain");
        QTest::newRow("adaptive") << Voice::MicGain::Adaptive;
        QTest::newRow("fixed") << Voice::MicGain::Fixed;
        QTest::newRow("system") << Voice::MicGain::Unity;
    }

    void speakerRejectsDelayedEchoAndKeepsNearSpeech() {
        QFETCH(Voice::MicGain, gain);
        for (const int hz : {8000, 16000, 24000}) {
            Voice::Mode mode{false, true};
            Voice::CallPath path(hz, mode);
            path.setMicGain(gain);
            path.setDelay(60);
            const int n = hz / 100;
            std::vector<int16_t> history(6*n);
            std::minstd_rand random(23456);
            double echo = 0, input = 0, speech = 0;
            for (int frame = 0; frame < 600; ++frame) {
                std::vector<int16_t> mic(n);
                for (int j = 0; j < n; ++j) {
                    // A known reflected signal and, later, a different voice.
                    int16_t pair[2];
                    const int index = frame*n+j;
                    path.listen(frame < 430 ? int(random()%1801) - 900 : 0);
                    path.render(pair);
                    QCOMPARE(pair[1], 0);
                    mic[j] = history[index % history.size()] / 3;
                    history[index % history.size()] = pair[0];
                    if (frame >= 460)
                        mic[j] += int16_t(2800*std::sin(2*M_PI*index*(600 + frame%7)/hz));
                    if (frame >= 250 && frame < 430)
                        input += double(mic[j])*mic[j];
                }
                path.record(mic.data(), n);
                QCOMPARE(path.speech.size(), size_t(n));
                for (int j = 0; j < n; ++j) {
                    const double sample = path.speech.pop();
                    if (frame >= 250 && frame < 430)
                        echo += sample*sample;
                    if (frame >= 510)
                        speech += sample*sample;
                }
            }
            qInfo("speaker %d Hz: echo reduction %.1f dB, local RMS %.0f", hz,
                  10*std::log10(input/std::max(1., echo)), std::sqrt(speech/(90*n)));
            QVERIFY(echo < input/10.);
            QVERIFY(speech > 90.*n*300*300);
        }
    }

    void speakerRejectsDistortedEchoWhenDelayChanges() {
        for (const int hz : {8000, 16000, 24000}) {
            Voice::Mode mode{false, true};
            Voice::CallPath path(hz, mode);
            path.setDelay(60); // different from the actual acoustic path
            const int n = hz / 100;
            std::vector<int16_t> history(5 * hz), mic(n);
            std::minstd_rand rng(12579);
            auto noise = [&]() { return (int(rng() % 20001) - 10000) * .0001; };
            double raw[2]{}, sent[2]{};
            for (int f = 0; f < 400; ++f) {
                const int phase = f >= 220;
                const int delay = hz * (phase ? 140 : 116) / 1000 + 3;
                for (int i = 0; i < n; ++i) {
                    int j = hz + f * n + i;
                    double t = double(j) / hz;
                    const double pitch = 2*M_PI*169*t + 4*std::sin(2*M_PI*1.3*t+1)
                                       + 5*std::sin(2*M_PI*4*t+1);
                    const double level = .2 + .8*std::pow(std::abs(std::sin(2*M_PI*3*t+1)), 1.2);
                    const double sample = f % 90 < 74 ? level * (.5*std::sin(2*pitch)
                        + .7*std::sin(4*pitch+1) + .45*std::sin(6*pitch)
                        + .3*std::sin(8*pitch) + .14*std::sin(11*pitch) + .1*noise()) : 0.;
                    int16_t pair[2];
                    path.listen(int16_t(3600 * sample));
                    path.render(pair);
                    history[j] = pair[0];
                    // A nonlinear loudspeaker with three room reflections.
                    j -= delay;
                    double echo = .27*history[j] - .15*history[j-hz/500-1]
                                + .11*history[j-hz*21/1000] + .052*history[j-hz*55/1000];
                    mic[i] = int16_t(std::round(5700*std::tanh(echo/3600.) + 28*noise()));
                    raw[phase] += double(mic[i])*mic[i];
                }
                path.record(mic.data(), n/3);
                path.record(mic.data()+n/3, n-n/3);
                QCOMPARE(path.speech.size(), size_t(n));
                for (int i = 0; i < n; ++i) {
                    double v = path.speech.pop();
                    sent[phase] += v*v;
                }
            }
            for (int j : {0, 1}) {
                qInfo("speaker %d Hz, %d ms: %.1f dB rejection", hz, j ? 140 : 116,
                      10*std::log10(raw[j]/std::max(1., sent[j])));
                QVERIFY(raw[j] > 0. && sent[j] < raw[j] / 30.);
            }
        }
    }

    void residualFilterPreservesIndependentSpeechAndReleasesAfterUnderrun() {
        for (const int hz : {8000, 16000, 24000}) {
            Voice::ResidualEcho filter(hz);
            const int n = hz / 100;
            std::vector<float> block(n);
            double power[3]{};
            for (int f = 0; f < 90; ++f) {
                for (int i = 0; i < n; ++i) {
                    const double t = double(f*n+i) / hz;
                    if (f < 60)
                        filter.render(int16_t(22000 * std::sin(2*M_PI*510*t)));
                    // A second talker, then an inverted echo, then the speaker stops.
                    block[i] = -.1f * std::sin(2*M_PI*(f < 30 ? 920 : 510)*t);
                }
                filter.analyze(block.data(), block.size());
                for (auto v : block) {
                    const double y = filter.apply(int16_t(v*32768));
                    if (f % 30 >= 10)
                        power[f/30] += y*y;
                }
            }
            const double expected = 20*n*3276.8*3276.8/2;
            QVERIFY(power[0] > expected*.98);
            QVERIFY(power[1] < expected*.01);
            QVERIFY(power[2] > expected*.98);
        }
    }
#endif

    void needsBothAnEventAndTheMatchingSnapshot() {
        Voice::CallGate gate;
        auto active = statusFor(7, "active");
        gate.event(eventFor(7, "active"));
        QCOMPARE(gate.selected(active), -1);
        gate.connected(true);
        QCOMPARE(gate.selected(active), -1);
        for (const auto &state : {"incoming", "dialing", "alerting", "connecting", "held", "ending", "ended"}) {
            gate.event(eventFor(7, state));
            QCOMPARE(gate.selected(active), -1);
        }
        gate.event(eventFor(7, "active"));
        QCOMPARE(gate.selected(statusFor(8, "active")), -1);
        QCOMPARE(gate.selected({}), -1);
        QCOMPARE(gate.selected(statusFor(7, "held")), -1);
        QCOMPARE(gate.selected(active), 7);
        gate.event(eventFor(7, "held"));
        QCOMPARE(gate.selected(active), -1);
        gate.event(eventFor(7, "active"));
        QCOMPARE(gate.selected(active), 7);
        gate.event(eventFor(7, "ending"));
        QCOMPARE(gate.selected(active), -1);
        QVERIFY(!gate.pending());
    }

    void disconnectClearsEarlierEvents() {
        Voice::CallGate gate;
        gate.connected(true);
        gate.event(eventFor(1, "active"));
        gate.event(eventFor(2, "incoming"));
        QCOMPARE(gate.selected(statusFor(2, "incoming")), -1);
        QCOMPARE(gate.selected(statusFor(1, "active")), 1);
        gate.connected(false);
        QCOMPARE(gate.selected(statusFor(1, "active")), -1);
        gate.connected(true);
        QCOMPARE(gate.selected(statusFor(1, "active")), -1);
        gate.event(eventFor(256, "active"));
        gate.event(eventFor(-1, "active"));
        gate.event({{"id", "7"}, {"state", "active"}});
        QVERIFY(!gate.pending());
    }

    void fifoPreservesPartialWritesAndNeverReplaysOldSpeech() {
        Voice::Fifo<5> queue;
        QCOMPARE(queue.pop(), 0);
        for (int i = 1; i <= 5; ++i)
            queue.push(i);
        QCOMPARE(queue.pop(), 1);
        QCOMPARE(queue.pop(), 2);
        queue.push(6);
        queue.push(7);
        queue.push(8);
        QCOMPARE(queue.lost(), 1U);
        QCOMPARE(queue.peek(0), 4);
        QCOMPARE(queue.peek(4), 8);
        QCOMPARE(queue.peek(5), 0);
        for (int i = 4; i <= 8; ++i)
            QCOMPARE(queue.pop(), i);
        queue.push(11);
        queue.clear();
        QCOMPARE(queue.pop(), 0);
    }

    void receiverProtectsTheSmallSpeakerAndPassesSpeech() {
        auto gain = [](int hz) {
            Voice::Receiver receiver(16000);
            double power = 0.;
            for (int i = 0; i < 16000; ++i) {
                const auto y = receiver(std::sin(2. * 3.141592653589793 * i * hz / 16000));
                if (i >= 8000)
                    power += y * y;
            }
            return std::sqrt(power / 4000.);
        };
        QVERIFY(gain(80) < .08);
        QVERIFY(gain(650) > .8);
        QVERIFY(gain(1200) > .75);
        QVERIFY(gain(6200) < .75);
        Voice::Level ear(8., 9000., 16000);
        Voice::Level mic(2.5, 12500., 16000);
        for (int i = -65536; i <= 65536; ++i) {
            QVERIFY(std::abs(ear(i)) <= 9000);
            QVERIFY(std::abs(mic(i)) <= 12500);
        }
        QCOMPARE(ear(0), 0);
        QCOMPARE(mic(0), 0);
    }
};

QTEST_GUILESS_MAIN(VoiceTests)
#include "voice_tests.moc"
