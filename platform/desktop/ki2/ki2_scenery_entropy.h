#pragma once
#include <stdint.h>

/*094e8 itself is unchanged. CP0 Count belongs to the original whole machine;
 * these are explicit deterministic host inputs, separate from KI1 combat RNG.
 * Mixed input avoids the linear-counter correlation in rare scenery branches. */
static inline uint32_t ki2_scenery_random_next(uint32_t *state, uint32_t *entropy, unsigned mixed) {
    uint32_t count;
    if (mixed) {
        *entropy += 0x9e3779b9u;
        count = *entropy;
        count = (count ^ (count >> 16)) * 0x85ebca6bu;
        count = (count ^ (count >> 13)) * 0xc2b2ae35u;
        count ^= count >> 16;
    } else {
        count = ++*entropy;
    }
    *state = (*state >> 9) ^ *state ^ (*state << 23) ^ count;
    return *state;
}
