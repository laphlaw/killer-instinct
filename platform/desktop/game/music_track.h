#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>

/* Native current-output-format provider. Loaded once, sampled only by audio
 * ticks; file/decode/device timing cannot advance gameplay or consume its RNG. */
class KiMusicTrack {
  public:
    bool load(const char *path, uint32_t loopStart, uint32_t loopEnd, double gainDb);

    bool loaded() const {
        return !pcm.empty();
    }

    size_t sampleCount() const {
        return pcm.size();
    }

    void start() {
        position = 0;
        playing = loaded();
    }

    void stop() {
        playing = false;
    }

    bool active() const {
        return playing;
    }

    int next(unsigned cabinetVolume);

  private:
    std::vector<int16_t> pcm;
    size_t position = 0;
    uint32_t first = 0, last = 0;
    double gain = 1;
    bool playing = false;
};
