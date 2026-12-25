
#pragma once
#include "audio_logpcm_table.h"
#include "audio_mixer_direct.h"

static inline void logpcm_accumulate(int32_t *sum, const uint8_t *source, unsigned gain) {
    for (unsigned i = 0; i < 128; ++i) {
        sum[i] += ((int32_t)ki_logpcm_table[source[i]] * (int32_t)gain) >> 16;
    }
}

static inline void logpcm_half_finish(const int16_t *mixed, int shift, uint16_t *output,
                                      uint16_t *overlap, const uint16_t *coeff, unsigned *rails,
                                      unsigned *clamps) {
    unsigned r = 0, c = 0;
    for (unsigned i = 0; i < 8; ++i) {
        int32_t value = ki_audio_mixer_normalize(mixed[2 * i], shift, &r, &c);
        unsigned k = i * 2;
        int32_t sum =
            value * (int32_t)coeff[k] + (int32_t)(int16_t)overlap[k] * (int32_t)coeff[15 - k];
        output[k] = (uint16_t)((sum + 16384) >> 15);
    }
    for (unsigned i = 8; i < 120; ++i) {
        output[2 * i] = (uint16_t)ki_audio_mixer_normalize(mixed[2 * i], shift, &r, &c);
    }
    for (unsigned i = 120; i < 128; ++i) {
        uint16_t v = (uint16_t)ki_audio_mixer_normalize(mixed[2 * i], shift, &r, &c);
        overlap[2 * (i - 120)] = overlap[2 * (i - 120) + 1] = v;
    }
    *rails += 2 * r;
    *clamps += 2 * c;
}
