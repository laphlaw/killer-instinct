#include <libdragon.h>
#include <string.h>
#include "stage_profile.h"

static struct {
    uint64_t ticks;
    unsigned calls;
} costs[KI_SP_COUNT];

static unsigned active_stage = ~0u, frames;

void ki_n64_stage_profile_record(unsigned stage, unsigned kind, uint64_t ticks) {
    assert(kind < KI_SP_COUNT);
    if (active_stage != stage) {
        memset(costs, 0, sizeof costs);
        active_stage = stage;
        frames = 0;
    }
    costs[kind].ticks += ticks;
    ++costs[kind].calls;
}

void ki_n64_stage_profile_frame(unsigned stage, unsigned tick) {
    if (active_stage != stage) {
        return;
    }
    if (++frames < 16) {
        return;
    }
    for (unsigned k = 0; k < KI_SP_COUNT; ++k) {
        if (costs[k].calls) {
            debugf("STAGE_COST stage=%u tick=%u kind=%u calls=%u us=%llu frames=%u nested_roots=1 "
                   "diagnostic=1\n",
                   stage, tick, k, costs[k].calls, (unsigned long long)TIMER_MICROS(costs[k].ticks),
                   frames);
        }
    }
    memset(costs, 0, sizeof costs);
    frames = 0;
}
