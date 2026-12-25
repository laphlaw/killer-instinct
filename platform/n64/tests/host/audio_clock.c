/* Integer phase versus an independent full-width rational prefix oracle.
 * This is scheduling arithmetic, not a physical AI queue test. */
#include "platform/n64/src/audio/audio_clock.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static uint64_t oracle(uint64_t ticks, uint32_t tv_clock, uint32_t divider) {
    return (uint64_t)(((__uint128_t)ticks * tv_clock * UINT64_C(1000000)) /
                      ((__uint128_t)divider * UINT64_C(58981183)));
}

int main(void) {
    const uint32_t tv_clocks[] = {48681818, 49656530, 48628322};
    const uint32_t dividers[] = {1558, 1589, 1556};
    const unsigned batches[] = {0, 1, 0, 3, 4, 0, 17, 8, 2, 63, 1, 0, 128, 31};
    uint64_t day_ticks = (UINT64_C(86400) * UINT64_C(58981183)) / UINT64_C(1000000);
    unsigned invalid = 0;
    uint64_t total_checks = 0;
    for (unsigned tv = 0; tv < 3; ++tv) {
        KiN64AudioClock clock;
        assert(ki_n64_audio_clock_init(&clock, tv_clocks[tv], dividers[tv]));
        assert(clock.numerator == (uint64_t)tv_clocks[tv] * 1000000);
        assert(clock.denominator == (uint64_t)dividers[tv] * 58981183);
        assert(clock.denominator - 1 + clock.numerator < (UINT64_C(1) << 46));
        uint64_t samples = 0;
        uint32_t minimum = UINT32_MAX, maximum = 0;
        for (uint64_t tick = 1; tick <= day_ticks; ++tick) {
            uint32_t n = ki_n64_audio_clock_next(&clock);
            samples += n;
            assert(samples == oracle(tick, tv_clocks[tv], dividers[tv]));
            assert(clock.phase < clock.denominator);
            if (n < minimum) {
                minimum = n;
            }
            if (n > maximum) {
                maximum = n;
            }
            ++total_checks;
        }
        assert(minimum == 529 && maximum == 530);
        printf("CLOCK_DAY tv=%u divider=%u ticks=%" PRIu64 " samples=%" PRIu64 " phase=%" PRIu64
               " minimum=%u maximum=%u\n",
               tv_clocks[tv], dividers[tv], day_ticks, samples, clock.phase, minimum, maximum);
        ki_n64_audio_clock_reset(&clock);
        assert(clock.phase == 0);
        samples = 0;
        uint64_t ticks = 0;
        for (unsigned iteration = 0; iteration < 100; ++iteration) {
            for (unsigned batch = 0; batch < sizeof batches / sizeof *batches; ++batch) {
                uint64_t before_phase = clock.phase, batch_samples = 0;
                for (unsigned i = 0; i < batches[batch]; ++i) {
                    batch_samples += ki_n64_audio_clock_next(&clock);
                }
                samples += batch_samples;
                ticks += batches[batch];
                assert(samples == oracle(ticks, tv_clocks[tv], dividers[tv]));
                if (!batches[batch]) {
                    assert(clock.phase == before_phase);
                }
                ++total_checks;
            }
        }
        // Reset returns the same initial prefix; nonzero remainder near its
        // upper bound cannot overflow the per-tick arithmetic.
        ki_n64_audio_clock_reset(&clock);
        for (uint64_t tick = 1, reset_samples = 0; tick <= 4096; ++tick) {
            reset_samples += ki_n64_audio_clock_next(&clock);
            assert(reset_samples == oracle(tick, tv_clocks[tv], dividers[tv]));
            ++total_checks;
        }
        clock.phase = clock.denominator - 1;
        uint64_t value = clock.phase + clock.numerator;
        uint32_t next = ki_n64_audio_clock_next(&clock);
        assert(next == value / clock.denominator && clock.phase == value % clock.denominator);
        ++total_checks;
        const uint32_t bad_dividers[] = {0,     1,         dividers[tv] - 1, dividers[tv] + 1,
                                         16385, UINT32_MAX};
        for (unsigned i = 0; i < sizeof bad_dividers / sizeof *bad_dividers; ++i) {
            KiN64AudioClock before = clock;
            assert(!ki_n64_audio_clock_init(&clock, tv_clocks[tv], bad_dividers[i]));
            assert(!memcmp(&clock, &before, sizeof clock));
            ++invalid;
        }
    }
    KiN64AudioClock unchanged = {1, 2, 1, 3, 4}, before = unchanged;
    const uint32_t unknown[] = {0, 1, 48681819, UINT32_MAX};
    for (unsigned i = 0; i < sizeof unknown / sizeof *unknown; ++i) {
        assert(!ki_n64_audio_clock_init(&unchanged, unknown[i], 1558));
        assert(!memcmp(&unchanged, &before, sizeof before));
        ++invalid;
    }
    assert(!ki_n64_audio_clock_init(NULL, tv_clocks[0], dividers[0]));
    ++invalid;
    printf("CLOCK_COMPLETE passed=1 tvs=3 virtual_seconds=86400 ticks_per_tv=%" PRIu64
           " prefix_checks=%" PRIu64 " invalid_cases=%u\n",
           day_ticks, total_checks, invalid);
}
