#pragma once
/* Time both particle passes of the hit-effect renderer. */
#include <stdint.h>
uint64_t ki_explore_particles_begin(void);
void ki_explore_particles_end(uint64_t start);
#define KI_HIT_FX_PARTICLES(call)                                                                  \
    do {                                                                                           \
        uint64_t start = ki_explore_particles_begin();                                             \
        call;                                                                                      \
        ki_explore_particles_end(start);                                                           \
    } while (0)
