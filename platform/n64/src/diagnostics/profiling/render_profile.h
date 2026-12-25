#pragma once
#include <stdint.h>
#include <ki_platform.h>
extern uint64_t ki_render_profile[24];
#define RENDER_PROFILE(ID, OP)                                                                     \
    do {                                                                                           \
        uint64_t ki_prof_start = ki_ticks();                                                       \
        OP;                                                                                        \
        ki_render_profile[ID] += ki_ticks() - ki_prof_start;                                       \
    } while (0)

static inline void ki_render_profile_reset(void) {
    for (unsigned i = 0; i < 24; ++i) {
        ki_render_profile[i] = 0;
    }
}

static inline unsigned ki_render_profile_us(unsigned id) {
    return (unsigned)ki_ticks_to_us(ki_render_profile[id]);
}
