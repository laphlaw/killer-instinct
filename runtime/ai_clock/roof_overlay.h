#pragma once
#include "runtime/ai_clock/roof_sprites.h"

/* 1662C packed overlay. Each nonempty group of four pixels
 * executes the ten-instruction saturating add. */
static inline unsigned roof_packed(const KiProjectedAsset *asset, const uint32_t offset[4],
                                   int center, int y) {
    int left = center - 160;
    if (y <= -51) {
        return 0;
    }
    if (left >= 320) {
        return 3;
    }
    if (left <= -320) {
        return 6;
    }
    unsigned cost = 11;
    if (y > 188) {
        return cost;
    }
    int aligned = left & ~3;
    int groups = (320 - abs(aligned)) / 4;
    int skip = aligned < 0 ? -aligned : 0;
    cost += 25 + 7 * (y < 0) + 6 * (aligned < 0) + 2 * (aligned > 0);
    if (!groups) {
        return cost;
    }
    const uint8_t *data = asset->bundle + offset[center & 3] + 2 * skip;
    cost += 5;
    for (int row = y < 0 ? -y : 0; row < 51; row++) {
        cost += 5 + 7 * groups;
        for (int j = 0; j < groups; j++) {
            uint64_t value;
            memcpy(&value, data + 640 * row + 8 * j, 8);
            cost += 10 * (value != 0);
        }
    }
    return cost;
}

static inline unsigned roof_screen_sprite(const KiProjectedAsset *asset, unsigned frame,
                                          unsigned end, int x, int y, bool add) {
    KiCastleDisplay d = {0};
    KiCastleSprite o = {.scale = 4096, .stretch = 4096, .sx = x * 65536, .sy = y * 65536};
    const uint8_t *r = asset->bundle + frame;
    if (add) {
        int left = x - (int16_t)castle_word(r);
        if (y + (int16_t)castle_word(r + 2) >= 0) {
            if (left >= 320) {
                return 101;
            }
            if (left + (int)(castle_word(r + 4) & 65535) <= 0) {
                return 108;
            }
        }
        return castle_add_cost(&d, &o, r, end - frame, 4096);
    }
    if (x - (int16_t)castle_word(r) >= 320) {
        return 99;
    }
    return castle_regular(&d, &o, r, end - frame);
}

/* 162C8. Castle suppresses its
 * additive sprite during READY. Chicago installs the shared
 * palette once and advances all six lights and two overlays. */
static inline unsigned roof_overlay(const KiProjectedAsset *asset, const KiGame *g) {
    const KiProjectedMotion *m = &g->simulation.projected_motion;
    unsigned wrap = (m->yaw_base + m->yaw_delta >= 960 * 186);
    if (g->simulation.stage == 8) {
        const KiProjectedScreen8 *s = &g->projected_scene8.screen;
        KiProjectedScreen8Asset a;
        if (!ki_projected_screen8_open(&a, asset)) {
            return 0;
        }
        unsigned total = 453 + 12 * wrap;
        for (unsigned i = 0; i < 3; i++) {
            total +=
                (s->center[i] >= s->x[i]) + roof_packed(asset, a.overlay, s->center[i], s->y[i]);
        }
        return total;
    }
    if (g->simulation.stage == 6) {
        const KiProjectedScreen6 *s = &g->projected_scene6.screen;
        if (!s->draw_enabled) {
            return 45 + (s->x < 13);
        }
        unsigned sprite = 0;
        if (g->simulation.tick > KI_SESSION_CPU_START) {
            KiProjectedScreen6Asset a;
            if (!ki_projected_screen6_open(&a, asset) || (unsigned)s->draw_frame >= 3 ||
                s->center >= -30) {
                return 0;
            }
            /* 16418 takes the short left exit, then 165DC draws the
             * additive layer that was disabled during READY. */
            sprite = 19 + roof_screen_sprite(asset, a.frame[s->draw_frame], a.end[s->draw_frame],
                                             s->center, s->y, true);
        }
        return sprite + 140 + 5 * (s->elapsed == 0) + 3 * (s->delay != 0) +
               2 * (s->flash_request != 0);
    }
    KiProjectedScreen7Asset a;
    const KiProjectedScreen7 *s = &g->projected_scene7.screen;
    if (!ki_projected_screen7_open(&a, asset)) {
        return 0;
    }
    unsigned total = 2254 + 8 * wrap;
    for (unsigned i = 0; i < 6; i++) {
        unsigned frame = s->draw_frame[i], k = i < 3 ? i : 0;
        total += 2 * (s->center[i] > s->x[i]) + 5 * (s->elapsed[i] == 0) +
                 3 * (s->frame[i] < s->draw_frame[i]);
        for (unsigned j = 0; j < 2; j++, k += 3) {
            total += roof_screen_sprite(asset, a.frame[k][frame], a.end[k][frame], s->center[i],
                                        s->y[i], j);
        }
    }
    for (unsigned i = 6; i < 8; i++) {
        total += (s->center[i] >= s->x[i]) + roof_packed(asset, a.overlay, s->center[i], s->y[i]);
    }
    return total;
}
