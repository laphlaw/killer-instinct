/* Fighter body sprites decoded into runs, and the arcade's blend for
 * partly covered pixels; shared by the fighter renderers. */

#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int16_t x, row;
    uint16_t length, flags, color_index, first_bgr, last_bgr, pad;
} KiFighterBodyRun;

typedef struct {
    const uint8_t *raw;
    const uint16_t *palette; /* 128 arcade BGR555 entries; must stay valid during prepare. */
    unsigned bytes, width, height;
} KiFighterBodySource;

/* Original independently truncated channel arithmetic, also used by the
 * portable reference painter. Coverage is1..3, not generic GPU alpha. */
static inline unsigned ki_fighter_body_blend(unsigned s, unsigned d, unsigned a) {
    if (a == 1) {
        return ((s & 0x739c) >> 2) + d - ((d & 0x739c) >> 2);
    }
    if (a == 2) {
        return ((s & 0x7bde) + (d & 0x7bde)) >> 1;
    }
    return s - ((s & 0x739c) >> 2) + ((d & 0x739c) >> 2);
}

/* Hardware body drawing, supplied by the N64 backend. */
void ki_platform_fighter_body_stage(unsigned stage);
bool ki_platform_fighter_body_prepare(unsigned player, const KiFighterBodySource *);
bool ki_platform_fighter_body_draw(uint16_t *pixels, unsigned player, int x, int y, int facing);
