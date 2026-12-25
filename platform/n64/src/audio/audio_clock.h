#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>

/* Decode every source sample at the actual fixed AI DAC cadence, relative to
 * the independent N64 simulation clock (58.981183 Hz). This intentionally
 * adopts that DAC's small rate/pitch difference; it does not resample PCM or
 * establish physical queue/drift acceptance. All storage is platform-owned. */
typedef struct {
    uint64_t numerator, denominator, phase;
    uint32_t tv_clock, divider;
} KiN64AudioClock;

/* The three standard TV clocks and their nearest fixed divider to 31250 Hz.
 * Reject unsupported input without changing the destination. */
static inline bool ki_n64_audio_clock_init(KiN64AudioClock *clock, uint32_t tv_clock,
                                           uint32_t divider) {
    if (!clock || (tv_clock != UINT32_C(48681818) && tv_clock != UINT32_C(49656530) &&
                   tv_clock != UINT32_C(48628322))) {
        return false;
    }
    uint32_t nearest = (tv_clock + UINT32_C(15625)) / UINT32_C(31250);
    if (divider != nearest || divider == 0 || divider > 16384) {
        return false;
    }
    KiN64AudioClock next;
    next.numerator = (uint64_t)tv_clock * UINT64_C(1000000);
    next.denominator = (uint64_t)divider * UINT64_C(58981183);
    next.phase = 0;
    next.tv_clock = tv_clock;
    next.divider = divider;
    *clock = next;
    return true;
}

static inline void ki_n64_audio_clock_reset(KiN64AudioClock *clock) {
    assert(clock);
    clock->phase = 0;
}

/* Requires an initialized clock. Even phase=denominator-1 plus numerator is
 * below2^46 for all three supported clocks, so uint64 arithmetic cannot wrap.
 * Call exactly once per simulation tick, regardless of presentation batching. */
static inline uint32_t ki_n64_audio_clock_next(KiN64AudioClock *clock) {
    assert(clock && clock->denominator && clock->phase < clock->denominator);
    uint64_t accumulated = clock->phase + clock->numerator;
    uint32_t samples = (uint32_t)(accumulated / clock->denominator);
    clock->phase = accumulated % clock->denominator;
    return samples;
}
