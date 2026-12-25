#include "music_track.h"
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>

static uint32_t le32(const uint8_t *p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24);
}

static unsigned le16(const uint8_t *p) {
    return p[0] | (p[1] << 8);
}

bool KiMusicTrack::load(const char *path, uint32_t loopStart, uint32_t loopEnd, double gainDb) {
    if (!path || !std::isfinite(gainDb) || gainDb < -60 || gainDb > 12) {
        return false;
    }
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file || file.tellg() < 44 || file.tellg() > 64 * 1024 * 1024) {
        return false;
    }
    size_t bytes = static_cast<size_t>(file.tellg());
    std::vector<uint8_t> data(bytes);
    file.seekg(0);
    if (!file.read(reinterpret_cast<char *>(data.data()), bytes)) {
        return false;
    }
    if (memcmp(data.data(), "RIFF", 4) || memcmp(data.data() + 8, "WAVE", 4) ||
        uint64_t(le32(data.data() + 4)) + 8 != bytes) {
        return false;
    }
    bool format = false, samples = false;
    size_t offset = 0, count = 0;
    for (size_t i = 12; i < bytes;) {
        if (bytes - i < 8) {
            return false;
        }
        uint32_t n = le32(data.data() + i + 4);
        if (uint64_t(i) + 8 + n + (n & 1) > bytes) {
            return false;
        }
        const uint8_t *p = data.data() + i + 8;
        if (!memcmp(data.data() + i, "fmt ", 4)) {
            if (format || n < 16 || le16(p) != 1 || le16(p + 2) != 1 || le32(p + 4) != 31250 ||
                le32(p + 8) != 62500 || le16(p + 12) != 2 || le16(p + 14) != 16) {
                return false;
            }
            format = true;
        } else if (!memcmp(data.data() + i, "data", 4)) {
            if (samples || !n || n % 2) {
                return false;
            }
            samples = true;
            offset = i + 8;
            count = n / 2;
        }
        i += 8 + n + (n & 1);
    }
    if (!format || !samples || (loopEnd && !(loopStart < loopEnd && loopEnd <= count)) ||
        (!loopEnd && loopStart)) {
        return false;
    }
    std::vector<int16_t> nextPcm(count);
    for (size_t i = 0; i < count; ++i) {
        nextPcm[i] = static_cast<int16_t>(le16(data.data() + offset + 2 * i));
    }
    pcm.swap(nextPcm);
    first = loopStart;
    last = loopEnd;
    gain = std::pow(10.0, gainDb / 20.0);
    position = 0;
    playing = false;
    return true;
}

int KiMusicTrack::next(unsigned cabinetVolume) {
    if (!playing) {
        return 0;
    }
    int value = static_cast<int>(
        std::lround(pcm[position++] * gain * (cabinetVolume > 255 ? 255 : cabinetVolume) / 255.0));
    if (last && position >= last) {
        position = first;
    } else if (position >= pcm.size()) {
        playing = false;
    }
    return value;
}
