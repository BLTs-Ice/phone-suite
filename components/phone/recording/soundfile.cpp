#include "soundfile.h"

#include "capture.h"

#include <fcntl.h>
#include <unistd.h>

namespace Recording {

bool Writer::open(const std::string &path) {
    const int descriptor = ::open(path.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (descriptor < 0)
        return false;
    SF_INFO info{};
    info.samplerate = Rate;
    info.channels = 2;
    info.format = SF_FORMAT_OGG | SF_FORMAT_OPUS;
    m_file = sf_open_fd(descriptor, SFM_WRITE, &info, SF_TRUE);
    if (!m_file) {
        ::unlink(path.c_str());
        return false;
    }
    // libsndfile maps 0 to 256 and 1 to 6 kbit/s for each channel.
    // 20 is plenty for a voice at 16 kHz, and the sides stay apart.
    double compression = 1. - (20. - 6.) / (256. - 6.);
    sf_command(m_file, SFC_SET_COMPRESSION_LEVEL, &compression, sizeof compression);
    return true;
}

bool Writer::write(const std::vector<Frame> &frames) {
    if (frames.empty())
        return true;
    const auto count = sf_count_t(frames.size());
    if (!m_file || sf_writef_short(m_file, frames.data()->data(), count) != count)
        return false;
    m_written += count;
    return true;
}

bool Writer::close() {
    const bool ok = !m_file || sf_close(m_file) == 0;
    m_file = nullptr;
    return ok;
}

double Writer::seconds() const { return double(m_written) / Rate; }

double lengthOf(const std::string &path) {
    SF_INFO info{};
    SNDFILE *file = sf_open(path.c_str(), SFM_READ, &info);
    if (!file)
        return -1.;
    sf_close(file);
    return info.samplerate > 0 && info.frames >= 0 ? double(info.frames) / info.samplerate : -1.;
}
} // namespace Recording
