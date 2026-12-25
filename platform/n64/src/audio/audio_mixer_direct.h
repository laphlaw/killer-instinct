
#pragma once
#include <stdint.h>

static inline int32_t ki_audio_mixer_normalize(int16_t sample, int shift, unsigned *rails,
                                               unsigned *clamps) {
    *rails += sample == 32767 || sample == -32768;
    int32_t value = ((int32_t)sample * 2) >> shift;
    *clamps += value < -32768 || value > 32767;
    return value < -32768 ? -32768 : value > 32767 ? 32767 : value;
}

static inline void ki_audio_mixer_direct(const int16_t *mixed, int shift, uint16_t *output,
                                         uint16_t *overlap, const uint16_t *coeff, unsigned *rails,
                                         unsigned *clamps) {
    // Preserve pre-overlap normalization, rail/clamp counters and signed16 clamp.
    // co[i]+co[15-i] <=53013: both signed products and their sum+16384 fit int32.
    // RoundMultiplyResult(2*sum,0) is round-up then wrap, NOT saturating or even.
    for (int i = 0; i < 16; ++i) {
        int32_t value = ki_audio_mixer_normalize(mixed[2 * i], shift, rails, clamps);
        int32_t sum =
            value * (int32_t)coeff[i] + (int32_t)(int16_t)overlap[i] * (int32_t)coeff[15 - i];
        output[i] = (uint16_t)((sum + 16384) >> 15);
    }
    for (int i = 16; i < 240; ++i) {
        output[i] = (uint16_t)ki_audio_mixer_normalize(mixed[2 * i], shift, rails, clamps);
    }
    for (int i = 240; i < 256; ++i) {
        overlap[i - 240] = (uint16_t)ki_audio_mixer_normalize(mixed[2 * i], shift, rails, clamps);
    }
}
