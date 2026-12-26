// phone-recording: records the call in progress, and plays recordings. The
// phone agent and the window start one for each and talk to it over its
// standard input and output. So neither needs a sound library, and a fault
// here cannot end a call.
#include "capture.h"
#include "player.h"
#include "soundfile.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <sys/prctl.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace {

constexpr unsigned long long Reserve = 500ull << 20;

bool roomFor(const std::string &path) {
    struct statvfs disk{};
    return statvfs(path.c_str(), &disk) != 0 || (unsigned long long)(disk.f_bavail) * disk.f_frsize > Reserve;
}

// The service manager ends the agent and this together.
volatile std::sig_atomic_t ended = 0;

// Lines from the agent. False once it has closed its end.
bool commands(std::string &buffer, std::string &line) {
    line.clear();
    char bytes[64];
    const ssize_t count = read(STDIN_FILENO, bytes, sizeof bytes);
    if (count == 0 || (count < 0 && errno != EAGAIN && errno != EINTR))
        return false;
    if (count > 0)
        buffer.append(bytes, size_t(count));
    if (const auto end = buffer.find('\n'); end != std::string::npos) {
        line = buffer.substr(0, end);
        buffer.erase(0, end + 1);
    }
    return buffer.size() < 256;
}

// Records until "stop" or the end of the input. Prints "recording" with the
// first sound, and last "saved SECONDS" or "failed REASON". The reason "full"
// after a "saved" means that the disk ended the recording.
int record(const std::string &path) {
    if (!roomFor(path.substr(0, path.rfind('/') + 1))) {
        std::puts("failed full");
        return 1;
    }
    Recording::Writer file;
    if (!file.open(path)) {
        std::puts("failed file");
        return 1;
    }
    Recording::Capture capture;
    const char *reason = "";
    bool ok = capture.start(), announced = false;
    if (!ok)
        reason = "sound";
    std::string buffer, line;
    fcntl(STDIN_FILENO, F_SETFL, fcntl(STDIN_FILENO, F_GETFL) | O_NONBLOCK);
    for (unsigned turn = 0; ok; ++turn) {
        if (!capture.service(20)) {
            reason = "sound";
            break;
        }
        if (!announced && capture.heard()) {
            announced = true;
            std::puts("recording");
        }
        if (!file.write(capture.mixed())) {
            reason = "file";
            break;
        }
        if (turn % 500 == 499 && !roomFor(path)) {
            reason = "full";
            break;
        }
        if (!commands(buffer, line) || line == "stop" || ended)
            break;
        if (line == "pause" || line == "resume")
            capture.pause(line == "pause");
    }
    file.write(capture.mixed(true));
    const double seconds = file.seconds();
    const bool closed = file.close();
    if (!capture.heard() || !closed) {
        // Nothing of the call is in it.
        if (!capture.heard())
            unlink(path.c_str());
        std::printf("failed %s\n", *reason ? reason : closed ? "silent" : "file");
        return 1;
    }
    std::printf("saved %.1f%s%s\n", seconds, *reason ? " " : "", reason);
    return 0;
}

// Plays a file from this second on. Takes "pause", "resume", "seek SECONDS" and "speed FACTOR", and
// ends with the input. Prints "length SECONDS", then "at SECONDS" a few times a
// second, and "end" when the file is over. It then waits for a "seek".
int play(const std::string &path, double from, double speed) {
    Recording::Player player;
    if (!player.open(path)) {
        std::puts("failed");
        return 1;
    }
    player.seek(from);
    player.setSpeed(speed);
    std::printf("length %.1f\n", player.seconds());
    fcntl(STDIN_FILENO, F_SETFL, fcntl(STDIN_FILENO, F_GETFL) | O_NONBLOCK);
    std::string buffer, line;
    bool paused = false, over = false;
    for (unsigned turn = 0; !ended && commands(buffer, line); ++turn) {
        if (line == "pause" || line == "resume") {
            paused = line == "pause";
            player.pause(paused);
        } else if (line.rfind("seek ", 0) == 0) {
            player.seek(std::atof(line.c_str() + 5));
            over = false;
        } else if (line.rfind("speed ", 0) == 0) {
            player.setSpeed(std::atof(line.c_str() + 6));
        }
        if (!player.service(20)) {
            std::puts("failed");
            return 1;
        }
        if (over)
            continue;
        if (!paused && player.atEnd()) {
            over = true;
            std::puts("end");
        } else if (turn % 10 == 0 || !line.empty()) {
            std::printf("at %.2f\n", player.position());
        }
    }
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    prctl(PR_SET_DUMPABLE, 0);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGTERM, [](int) { ended = 1; });
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (argc == 3 && !strcmp(argv[1], "record"))
        return record(argv[2]);
    if (argc >= 3 && argc <= 5 && !strcmp(argv[1], "play"))
        return play(argv[2], argc > 3 ? std::atof(argv[3]) : 0., argc > 4 ? std::atof(argv[4]) : 1.);
    if (argc == 3 && !strcmp(argv[1], "length")) {
        const double seconds = Recording::lengthOf(argv[2]);
        std::printf("%.1f\n", seconds);
        return seconds < 0.;
    }
    std::fputs("Usage: phone-recording record|length FILE\n       phone-recording play FILE [SECONDS [SPEED]]\n", stderr);
    return 2;
}
