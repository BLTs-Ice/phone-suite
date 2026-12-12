#pragma once

#include <QSize>
#include <QString>

#include <cstddef>
#include <cstdint>
#include <memory>

// Writes a video file as it is recorded: the encoder's pictures and the
// microphone's sound, each stamped on the same clock (CLOCK_MONOTONIC, in
// microseconds), go into one MP4 together. The file is written in
// fragments, so a recording cut short by a crash or an empty battery still
// plays up to its last second, and is made an ordinary MP4 when it ends.
class Recorder {
public:
    struct Setup {
        QString file;
        QSize size;
        int rate = 30;
        bool hevc = false;
        // Degrees the picture has to turn clockwise to stand upright:
        // written into the file, for the player to do.
        int rotation = 0;
        // Whether to record the microphone, when there is one.
        bool sound = true;
    };

    Recorder();
    ~Recorder();

    bool begin(const Setup &setup);
    // One buffer of the encoder's Annex B stream: its parameter sets, which
    // come first, or a picture, with the time its frame was captured at.
    void video(const uint8_t *data, size_t size, int64_t time, bool key);
    // Sound captured at time, as mono float samples at soundRate. The
    // microphone calls this from its own thread.
    void sound(const float *samples, size_t count, int64_t time);
    // Encodes and writes the sound that has come in; called between
    // pictures, from the thread that gives them.
    void pump();
    // Finishes the file; false when it could not be written whole.
    bool end();
    int frames() const;

    static constexpr int soundRate = 44100;

private:
    struct Private;
    std::unique_ptr<Private> d;
};

// Captures the default microphone through PipeWire and gives its samples,
// with the time each block was captured at, to a recorder.
class Microphone {
public:
    Microphone();
    ~Microphone();
    // False when there is no sound server to ask.
    bool begin(Recorder *recorder);
    void end();

private:
    struct Private;
    std::unique_ptr<Private> d;
};
