#pragma once
#include "build/generated/cpu_ai_clock_data.h"
#include "core/stages.h"
#include <stdbool.h>

/* Delay until the next cycle accounting point in the MIPS recompiler.
 * Loads, stores and taken branches end groups. Count is read 30 cycles
 * after the deadline plus any uncompleted portion of the group. */
static inline unsigned altar_group(unsigned *cursor, unsigned cycles, unsigned target) {
    *cursor += cycles;
    return *cursor >= target ? 30 + *cursor - target : 0;
}

/* 3108C expands two 80-word strips of 18-bit indices. 310CC
 * fetches another word if the index straddles a word boundary. */
static inline unsigned altar_strip(unsigned target) {
    unsigned pos = 0, bits = 0, delay;
    if ((delay = altar_group(&pos, 10, target))) {
        return delay;
    }
    for (unsigned half = 0; half < 2; ++half) {
        if ((delay = altar_group(&pos, 1, target))) {
            return delay;
        }
        for (unsigned word = 0; word < 80; ++word) {
            if ((delay = altar_group(&pos, 1, target))) {
                return delay;
            }
            if (bits >= 15 && (delay = altar_group(&pos, 5, target))) {
                return delay;
            }
            if ((delay = altar_group(&pos, 4, target))) {
                return delay;
            }
            /* Address formation, unaligned load pair, then three
             * packed rows and the store in the branch delay slot. */
            if ((delay = altar_group(&pos, 3, target)) || (delay = altar_group(&pos, 1, target)) ||
                (delay = altar_group(&pos, 3, target))) {
                return delay;
            }
            pos += 8;
            if (pos >= target) {
                return 30;
            }
            if ((delay = altar_group(&pos, 2, target))) {
                return delay;
            }
            bits += 18;
            if (bits >= 32) {
                bits -= 32;
                if ((delay = altar_group(&pos, 2, target))) {
                    return delay;
                }
            }
            if (word < 79 && (delay = altar_group(&pos, 3, target))) {
                return delay;
            }
        }
        if (!half && (delay = altar_group(&pos, 6, target))) {
            return delay;
        }
    }
    return altar_group(&pos, 11, target);
}

/* 30C3C..30CA4. The odd path loads both neighbours and averages
 * their channels, taking 112 more cycles than the aligned path. */
static inline unsigned altar_tile(unsigned target, unsigned phase, bool odd) {
    unsigned pos = 0, delay;
    if ((delay = altar_group(&pos, 1, target)) || (delay = altar_group(&pos, 2, target)) ||
        (delay = altar_group(&pos, 7 + phase + 2 * odd, target))) {
        return delay;
    }
    if (odd) {
        pos += 8;
        if (pos >= target) {
            return 30;
        }
        for (unsigned row = 1; row < 8; row++) {
            if ((delay = altar_group(&pos, 9, target))) {
                return delay;
            }
            pos += 7;
            if (pos >= target) {
                return 30;
            }
        }
        if ((delay = altar_group(&pos, 25, target)) || (delay = altar_group(&pos, 2, target))) {
            return delay;
        }
    } else {
        pos += 31;
        if (pos >= target) {
            return 30;
        }
        if ((delay = altar_group(&pos, 2, target)) || (delay = altar_group(&pos, 4, target))) {
            return delay;
        }
    }
    pos += 15;
    if (pos >= target) {
        return 30;
    }
    if ((delay = altar_group(&pos, 2, target))) {
        return delay;
    }
    return altar_group(&pos, 5, target);
}

/* Offset from 12DC to the Compare deadline. Zero means the
 * deadline lies outside the qualified portion of the decoder. */
static inline unsigned planar_decode_delay(unsigned view, unsigned offset, unsigned stage,
                                           const uint8_t *tiles) {
    if (!tiles || view > 792 || offset > 500000 ||
        stage >= sizeof ki_planar_motion / sizeof *ki_planar_motion || !ki_planar_motion[stage]) {
        return 0;
    }
    unsigned phase = view & 7, frame = view >> 3;
    bool key = ki_planar_motion[stage]->keys[frame];
    unsigned pos = 169 + 3 * (stage >= 10) + !phase + 32;
    if (offset + 1 <= pos) {
        if (stage != KI1_STAGE_CASTLE_INTERIOR) {
            return 0;
        }
        /* 12DC includes the last foreground group. CD9C..CDB0
         * retires at the two loads, CDB4..CDD8 at the next load. */
        unsigned target = offset + 1;
        if (target > 18 && target <= 34) {
            return 30 + (target <= 24 ? 24 : 34) - target;
        }
        /* At 30B3C the aligned view falls through 30B48 to the
         * first address byte load. The 30BB0 setup then runs until
         * the first 30C30 call, before the 30C38 tile loop. */
        unsigned cursor = 146, lag;
        if (target <= cursor) {
            return 0;
        }
        if ((phase && (lag = altar_group(&cursor, 3, target))) ||
            (lag = altar_group(&cursor, phase ? 2 : 6, target)) ||
            (lag = altar_group(&cursor, 3, target)) ||
            (lag = altar_group(&cursor, 2, target)) ||
            (lag = altar_group(&cursor, 3, target)) ||
            (lag = altar_group(&cursor, 6, target)) ||
            (lag = altar_group(&cursor, 4, target))) {
            return lag;
        }
        return altar_group(&cursor, 34, target);
    }
    for (unsigned row = 0; row < 30; row++) {
        unsigned strip = key ? 11 : 4605;
        if (offset + 1 <= pos + strip) {
            if (key || offset + 1 <= pos + 2) {
                return 0;
            }
            return altar_strip(offset + 1 - pos - 2);
        }
        pos += strip + 1;
        if (offset + 1 <= pos) {
            return 0;
        }
        for (unsigned i = 0; i < 40; i++) {
            unsigned tile = row * 40 + i;
            /* Map 99 is the terminal key with no displacement map. */
            unsigned displacement = phase ? tiles[frame * 1200 + tile] : 0;
            bool odd = (displacement * phase) & 8;
            unsigned cost = 69 + phase + 112 * odd;
            if (offset + 1 <= pos + cost) {
                if (i == 39 && row == 29) {
                    return 0;
                }
                if (i == 39 && offset + 1 > pos + cost - 5) {
                    /* 30CA0 falls through on the last tile. Continue
                     * through the taken 30CB0 branch and delay slot. */
                    return 30 + pos + cost + 4 - (offset + 1);
                }
                return altar_tile(offset + 1 - pos, phase, odd);
            }
            pos += cost;
        }
        pos += 4;
        if (offset + 1 <= pos) {
            return row == 29 ? 0 : 30 + pos - (offset + 1);
        }
    }
    return 0;
}

static inline unsigned altar_decode_delay(unsigned view, unsigned offset, const uint8_t *tiles) {
    return planar_decode_delay(view, offset, KI1_STAGE_ALTAR, tiles);
}
