/* Cost of each optional effect, linked by N64_EFFECT_PROFILE=1. */
#include "platform/n64/src/render/effects/effect_options.h"
#include "core/render_effect_policy.h"
#include <libdragon.h>
#include <string.h>

static struct {
    uint64_t ticks;
    unsigned calls;
} costs[KI_RENDER_FX_COUNT][16];

static unsigned first_frame;

uint64_t ki_n64_effects_profile_begin(void) {
    return get_ticks();
}

void ki_n64_effects_profile_end(unsigned kind, unsigned detail, uint64_t start) {
    assert(kind < KI_RENDER_FX_COUNT && detail < 16);
    costs[kind][detail].ticks += get_ticks() - start;
    ++costs[kind][detail].calls;
}

void ki_n64_effects_profile_frame(unsigned frame, unsigned tick, unsigned stage) {
    if (!first_frame) {
        first_frame = frame;
    }
    if (frame % 120) {
        return;
    }
    for (unsigned k = 0; k < KI_RENDER_FX_COUNT; ++k) {
        for (unsigned d = 0; d < 16; ++d) {
            if (costs[k][d].calls) {
                debugf("FX_COST frame=%u tick=%u stage=%u extras=%u kind=%u detail=%u calls=%u "
                       "us=%llu frames=%u\n",
                       frame, tick, stage, ki_n64_effects_extras(), k, d, costs[k][d].calls,
                       (unsigned long long)TIMER_MICROS(costs[k][d].ticks),
                       frame - first_frame + 1);
            }
        }
    }
    memset(costs, 0, sizeof costs);
    first_frame = frame + 1;
}
