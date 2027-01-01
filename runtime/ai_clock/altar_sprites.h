#pragma once
#include "altar.h"
#include "castle_display.h"

/* Accounting boundaries in full scale 10DC4/11094 colour runs.
 * The two directions have the same timing inside the unclipped loop. */
static unsigned altar_sprite_delay(const uint8_t *r, size_t bytes, bool mirror, unsigned offset) {
    if (bytes < 8 || offset < 170 || offset >= 1695456u) {
        return 0;
    }
    unsigned pos = 155 + 3 * mirror, target = offset + 1;
    size_t end = 8;
    unsigned rows = castle_word(r + 4) >> 16;
    for (unsigned y = 0; y < rows; ++y) {
        if (end >= bytes || !r[end] || r[end] > bytes - end) {
            return 0;
        }
        size_t i = end + 1;
        end += r[end];
        unsigned lag;
        if ((lag = altar_group(&pos, 7, target)) || (lag = altar_group(&pos, 2, target)) ||
            (lag = altar_group(&pos, 5, target)) ||
            (lag = altar_group(&pos, i == end ? 3 : 5, target))) {
            return lag;
        }
        while (i < end) {
            if (end - i < 3 || !r[i + 2] || r[i + 2] > end - i - 3) {
                return 0;
            }
            unsigned n = r[i + 2], a = (r[i] >> 1) & 3, z = (r[i] >> 4) & 3;
            i += n + 3;
            pos += 3;
            if (pos >= target) {
                return 30;
            }
            if ((lag = altar_group(&pos, a ? 15 : 12, target))) {
                return lag;
            }
            if (a) {
                pos += 2;
                if (pos >= target) {
                    return 30;
                }
                if ((lag = altar_group(&pos, 2, target)) ||
                    (lag = altar_group(&pos, a == 2 ? 5 : 7, target)) ||
                    (lag = altar_group(&pos, 1, target))) {
                    return lag;
                }
            }
            if ((lag = altar_group(&pos, 4, target))) {
                return lag;
            }
            if (n < 32 && (lag = altar_group(&pos, 3, target))) {
                return lag;
            }
            /* Unrolled groups of 32 pixels. A whole block takes
             * the branch to 10E48 and joins the first load. */
            bool joined = false;
            while (n) {
                unsigned len = n < 32 ? n : 32;
                pos += len * 3 - joined;
                joined = false;
                if (pos >= target) {
                    return 30;
                }
                if ((lag = altar_group(&pos, 2, target))) {
                    return lag;
                }
                n -= len;
                if (n >= 32) {
                    if ((lag = altar_group(&pos, 3, target)) ||
                        (lag = altar_group(&pos, 2, target))) {
                        return lag;
                    }
                    joined = true;
                } else if (n && (lag = altar_group(&pos, 6, target))) {
                    return lag;
                }
            }
            if ((lag = altar_group(&pos, z ? 5 : 3, target))) {
                return lag;
            }
            if (z && ((lag = altar_group(&pos, 3, target)) ||
                      (lag = altar_group(&pos, z == 2 ? 5 : 7, target)))) {
                return lag;
            }
            if ((lag = altar_group(&pos, 2, target))) {
                return lag;
            }
            if (i < end && (lag = altar_group(&pos, 2, target))) {
                return lag;
            }
        }
    }
    return 0;
}

/* Walk back from 1308 through the last colours drawn. The terminal
 * priority slot leaves 1863 cycles. A group 1 effect takes eight
 * more setup cycles than the adjacent fighter path. Other orders
 * and clipped colour draws retain the wider timing interval. */
static inline unsigned altar_body_delay(const KiGame *g, const KiCastleBanks *b, uint64_t end,
                                        uint64_t due) {
    KiClockWork work = {0};
    KiCastleDisplay d = {.banks = b, .work = &work, .reflected = true};
    if (end < due + 1863) {
        return 0;
    }
    end -= 1863;
    for (unsigned k = 0; k < 3; k++) {
        unsigned slot = g->effects.order[k];
        if (slot >= 32) {
            return 0;
        }
        if (slot >= 2) {
            const KiEffect *e = &g->effects.actors[slot];
            if (e->type == 17 && e->group == 1) {
                const KiEffectGroup *bank = NULL;
                for (unsigned j = 0; j < sizeof ki_effect_groups / sizeof *ki_effect_groups; j++) {
                    if (ki_effect_groups[j].group == 1) {
                        bank = &ki_effect_groups[j];
                    }
                }
                if (!bank || bank->offset + bank->bytes > b->effects.size) {
                    return 0;
                }
                KiCastleSprite o = {.sx = e->sx,
                                    .sy = e->sy,
                                    .height = e->shadow_height,
                                    .scale = e->scale,
                                    .stretch = e->stretch_x ? e->stretch_x : 4096,
                                    .mirror = e->facing < 0};
                unsigned len = castle_display_call(
                    &d, slot, KI_CASTLE_BODY, o, e->stretch_y ? e->stretch_y : 4096,
                    b->effects.data + bank->offset, bank->bytes, e->frame, false);
                if (d.failed || end < due + len + 292) {
                    return 0;
                }
                end -= len + 292;
                continue;
            }
            return 0;
        }
        const KiFighter *f = &g->simulation.fighters[slot];
        KiFighterVisual v = ki_game_visual(g, slot);
        if (f->character >= KI_FIGHTER_ASSET_CHARACTERS || v.group >= 200 ||
            f->projection_scale != 4096) {
            return 0;
        }
        const KiFighterGroup *grp = &ki_fighter_groups[f->character][v.group];
        const uint8_t *raw = castle_display_bank(&d, grp, false);
        KiCastleSprite o = {.sx = f->screen_x_q16,
                            .sy = f->screen_y_q16,
                            .height = f->shadow_height_q8,
                            .scale = f->projection_scale,
                            .stretch = 4096,
                            .mirror = f->facing < 0};
        unsigned len =
            castle_display_call(&d, slot, KI_CASTLE_BODY, o, 4096, raw, grp->bytes, v.frame, false);
        if (d.failed || end < len) {
            return 0;
        }
        unsigned off = castle_word(raw + 4 + 4 * v.frame);
        end -= len;
        if (due >= end) {
            if (castle_cost_at(&d, raw + off, grp->bytes - off, 4096, o.mirror, 0) != len ||
                d.failed) {
                return 0;
            }
            return altar_sprite_delay(raw + off, grp->bytes - off, o.mirror, due - end);
        }
        if (end < due + 284 || slot != 1 || k >= 2 || g->effects.order[k + 1] != 0) {
            return 0;
        }
        end -= 284;
    }
    return 0;
}
