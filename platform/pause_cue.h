#pragma once

#include <stdint.h>

static constexpr unsigned KI_PAUSE_CUE_HOLD_SECONDS = 10;
static constexpr unsigned KI_PAUSE_CUE_FADE_SECONDS = 5;

/* Play at full volume, then fade linearly over five seconds of PCM. */
static constexpr unsigned ki_pause_cue_length(unsigned rate) {
    return (KI_PAUSE_CUE_HOLD_SECONDS + KI_PAUSE_CUE_FADE_SECONDS) * rate;
}

static inline int16_t ki_pause_cue_sample(int16_t sample, unsigned position, unsigned rate) {
    if (position < KI_PAUSE_CUE_HOLD_SECONDS * rate) {
        return sample;
    }
    const unsigned end = ki_pause_cue_length(rate);
    if (position >= end) {
        return 0;
    }
    return static_cast<int64_t>(sample) * (end - position) / (KI_PAUSE_CUE_FADE_SECONDS * rate);
}
