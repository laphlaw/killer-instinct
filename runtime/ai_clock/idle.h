#pragma once
#include "core/simulation/animation.h"
#include "runtime/arcade_ai.h"
#include "runtime/session.h"

/* READY only, including both idle scripts and the actor pass through 09A4.
 * Extra passes end at 1408. A normal pass excludes stage drawing. */
typedef struct {
    uint64_t cycles[7];
    unsigned count, actor_cycles, extra_cycles;
} KiIdleDraws;

static inline bool ki_direct_idle_draws(KiIdleDraws *out, const KiGame *g,
                                        const KiCpuAiClock *clock) {
    if (!g || !out || !clock || clock->count_epoch > clock->entry_cycles) {
        return false;
    }
    uint64_t entry = clock->entry_cycles;
    unsigned cpu = g->simulation.fighters[1].character;
    unsigned stage = g->simulation.stage;
    unsigned tick = g->simulation.tick;
    if (entry > UINT64_MAX - 1695456u || tick >= KI_SESSION_CPU_START || g->combat.cpu_mask != 2 ||
        g->combat.round_ticks != KI_SESSION_READY_TICKS - tick || g->combat.freeze_ticks ||
        g->combat.pending_freeze || g->simulation.fighters[0].character != KI_CHARACTER_COMBO ||
        !((stage == KI1_STAGE_MOUNTAIN_TEMPLE && cpu == KI_CHARACTER_GLACIUS) ||
          (stage == KI1_STAGE_TIGER_SHRINE && cpu == KI_CHARACTER_JAGO) ||
          (stage == KI1_STAGE_ALTAR && cpu == KI_CHARACTER_RIPTOR) ||
          (stage == KI1_STAGE_LAVA_BRIDGE && cpu == KI_CHARACTER_EYEDOL) ||
          (stage == KI1_STAGE_INDUSTRIAL_WAREHOUSE && cpu == KI_CHARACTER_FULGORE))) {
        return false;
    }
    /* Frame start to 09A4 before pose changes. The initial setup and
     * P2 extensions are measured on the direct selection route. */
    KiIdleDraws draws = {.actor_cycles = 2844 + (!tick ? 208 : 0)};
    if (!tick && cpu == KI_CHARACTER_RIPTOR) {
        draws.actor_cycles += 331;
    }
    bool frost = cpu == KI_CHARACTER_GLACIUS;
    unsigned extension = 0;
    uint64_t cycle = entry + 36;
    for (unsigned p = 0; p < 2; ++p) {
        const KiAnimationState *a = &g->animation[p];
        const KiFighter *f = &g->simulation.fighters[p];
        unsigned start = ki_animation_idle_entry(a, p, f);
        if (f->frozen || f->action_visual || f->animation != KI_ANIM_IDLE ||
            (!tick) != (start == 1)) {
            return false;
        }
        /* 0918 or 3C28 to 2060, then the common planar path to 6670. */
        cycle += (p ? 219 : 33) + 272 + (!tick ? 11 : 0);
        if (tick && a->timer_q8 < 256) {
            draws.actor_cycles += start ? 122 : 50;
        }
        if (start && p && cpu == KI_CHARACTER_FULGORE) {
            draws.actor_cycles += 17;
        }
        if (frost && start && p) {
            extension = tick ? 31 : 17;
            draws.actor_cycles += extension;
        }
        if (start) {
            draws.cycles[draws.count++] = cycle + (!tick ? 33 : 62) + 14 * (frost && tick && p);
        }
        /* Reselection, a timed pose change, or just the duration decrement. */
        cycle += !tick ? 99 : start ? 131 : a->timer_q8 < 256 ? 59 : 9;
        cycle += 64 + (!tick ? 3 : 0);
    }
    if (frost) {
        /* The frost actor takes the first empty slot. Its insertion
         * changes the painter order on the following pass. */
        unsigned slot = 32;
        draws.actor_cycles += 5 + 331 * (tick % 16 == 1);
        for (unsigned i = 2; i < 32; ++i) {
            const KiEffect *e = &g->effects.actors[i];
            if (!e->type) {
                if (slot == 32) {
                    slot = i;
                }
                continue;
            }
            if (e->type != 22 || e->character != KI_CHARACTER_GLACIUS || e->group != 2 ||
                !e->frame || e->frame > 25) {
                return false;
            }
            draws.actor_cycles += 68;
            if (e->timer < 256) {
                /* Terminal opcode after the forward or reversed sequence. */
                bool last = e->pc == 0x5e6b8 - 0x5e310 || e->pc == 0x5e6f0 - 0x5e310;
                draws.actor_cycles += 50 + 160 * last;
            }
        }
        if (!(tick & 15)) {
            if (slot == 32) {
                return false;
            }
            unsigned scan = 6 * (slot - 2);
            cycle += extension + 279 + scan;
            draws.cycles[draws.count++] = cycle;
            draws.cycles[draws.count++] = cycle + 22;
            /* AF98 branches on the second draw. Evaluate on a copy
             * so the live stream advances only in the actor callback. */
            uint32_t state = clock->rng_state, value = 0;
            for (unsigned i = 0; i < draws.count; ++i) {
                value = ki_cpu_ai_random_advance(
                    &state, (uint32_t)((draws.cycles[i] - clock->count_epoch) >> 1));
            }
            unsigned extra = (value & 31) <= 18;
            draws.cycles[draws.count++] = cycle + 45 + extra;
            draws.cycles[draws.count++] = cycle + 76 + extra;
            draws.cycles[draws.count++] = cycle + 101 + extra;
            draws.actor_cycles += 843 + scan + extra;
        }
    }
    *out = draws;
    return true;
}

/* Opening draws on the two layered layouts and the three rooftops.
 * 13C0 re-entry skips 09A4 and returns zero actor_cycles. */
static inline bool ki_spatial_idle_draws(KiIdleDraws *out, const KiGame *g,
                                         const KiCpuAiClock *clock, bool extra) {
    if (!g || !clock || !out || clock->entry_cycles > UINT64_MAX - 1695456u ||
        clock->count_epoch > clock->entry_cycles) {
        return false;
    }
    unsigned stage = g->simulation.stage, tick = g->simulation.tick;
    unsigned cpu = g->simulation.fighters[1].character;
    bool canyon = stage == KI1_STAGE_CANYON && cpu == KI_CHARACTER_THUNDER;
    bool bridge = stage == KI1_STAGE_COLISEUM && cpu == KI_CHARACTER_EYEDOL;
    bool desert = stage == KI1_STAGE_DESERT_ROOFTOP && cpu == KI_CHARACTER_CINDER;
    bool roof = desert || (stage == KI1_STAGE_CASTLE_ROOFTOP && cpu == KI_CHARACTER_SPINAL) ||
                (stage == KI1_STAGE_CHICAGO_ROOFTOP && cpu == KI_CHARACTER_ORCHID);
    if ((!roof && !bridge && !canyon) || (extra && (!tick || !roof)) ||
        tick >= KI_SESSION_CPU_START || g->combat.cpu_mask != 2 ||
        g->combat.round_ticks != KI_SESSION_READY_TICKS - tick || g->combat.freeze_ticks ||
        g->combat.pending_freeze || g->simulation.fighters[0].character != KI_CHARACTER_COMBO) {
        return false;
    }
    unsigned pose[2] = {0};
    KiIdleDraws draws = {0};
    /* 13C8 calls C020 again before 2038. C114 skips the three
     * increment instructions when the match halfword saturates. */
    uint64_t base = clock->entry_cycles + (extra ? 51 + 3 * (g->clock_half != 0x2200) : 0);
    for (unsigned p = 0; p < 2; ++p) {
        const KiAnimationState *a = &g->animation[p];
        const KiFighter *f = &g->simulation.fighters[p];
        unsigned start = ki_animation_idle_entry(a, p, f);
        if (f->frozen || f->action_visual || f->animation != KI_ANIM_IDLE ||
            (!tick) != (start == 1)) {
            return false;
        }
        if (tick && a->timer_q8 < 256) {
            pose[p] = start ? 122 : 50;
        }
        if (!start) {
            continue;
        }
        unsigned offset;
        if (!p) {
            offset = roof ? (tick ? 429 : 411) : canyon ? (tick ? 517 : 555) : (tick ? 402 : 440);
        } else if (!tick) {
            offset = roof ? 1129 : canyon ? 1526 : 1149;
        } else if (canyon && !g->simulation.fighters[0].shadow_height_q8 && !f->shadow_height_q8) {
            /* Grounded 6670 is 811 cycles after P1 plus its pose extension.
             * Both actors reach 674C after the same 62-cycle idle branch. */
            offset = 517 + 811 + pose[0];
        } else if (desert || bridge) {
            offset = pose[0] + (desert ? 1075 : 983);
        } else {
            return false;
        }
        draws.cycles[draws.count++] = base + offset;
    }
    unsigned scan = 0;
    if (desert && !(tick & 1)) {
        unsigned i = 0;
        while (i < KI_PARTICLES && g->effects.particles[i].type) {
            ++i;
        }
        if (i == KI_PARTICLES) {
            return false;
        }
        /* AE64 walks occupied particles. The four ember draws
         * follow both pose updates and the turn at 03B50. */
        unsigned actor = !tick ? 1389
                               : 1180 + pose[0] + pose[1] + 32 * (pose[1] == 122) +
                                     (g->simulation.fighters[1].facing < 0);
        scan = 8 * i;
        uint64_t cycle = base + actor + scan;
        draws.cycles[draws.count++] = cycle;
        draws.cycles[draws.count++] = cycle + 28;
        draws.cycles[draws.count++] = cycle + 57;
        draws.cycles[draws.count++] = cycle + 79;
    }
    /* Entry to 09A4. The extra pass starts at 13C0 and
     * continues through the shorter second display instead. */
    unsigned work;
    if (desert) {
        /* The even pass adds a new ember before particle traversal.
         * An expiring particle skips its last motion and projection. */
        work = 2877;
        for (unsigned i = 0; i < KI_PARTICLES; ++i) {
            const KiParticle *p = &g->effects.particles[i];
            if (p->type) {
                if (p->type != 2) {
                    return false;
                }
                work += p->life ? 81 : 34;
            }
        }
        if (!(tick & 1)) {
            work += 81 + 127 + scan;
        }
        work += !tick ? 209 : (g->simulation.fighters[1].facing < 0);
    } else if (canyon) {
        /* The opening springs fall faster than the fighters for
         * two updates. Both actors skip the grounded 3310 path.
         * Previous height still affects the landing pass. */
        bool high[2];
        for (unsigned p = 0; p < 2; ++p) {
            const KiFighter *f = &g->simulation.fighters[p];
            int64_t rate = f->motion_rate ? f->motion_rate : 208;
            int64_t velocity = (int64_t)f->velocity_y_q8 * 256 - f->gravity * rate;
            high[p] = f->elevation_q8 + ((velocity * rate) >> 16) >
                      ki_simulation_ground(&g->simulation, p);
        }
        bool prior = g->simulation.fighters[0].shadow_height_q8 != 0;
        if (high[0] != high[1] || prior != (g->simulation.fighters[1].shadow_height_q8 != 0)) {
            return false;
        }
        work = !tick ? 3518 : high[0] ? (prior ? 3163 : 3165) : prior ? 3193 : 3198;
    } else if (bridge) {
        work = 2738 + (!tick ? 288 : 0);
    } else if (cpu == KI_CHARACTER_SPINAL) {
        work = 2868 + (!tick ? 507 : 0);
    } else {
        work = 2850 + (!tick ? 193 : 0);
    }
    unsigned cycles =
        work + pose[0] + pose[1] + 140 - (roof && g->simulation.fighters[1].facing > 0);
    if (extra) {
        /* 13C0 through 1408, no 09A4 world pass. The abbreviated
         * HUD path still plays the READY voice at tick 31. */
        unsigned actors = cycles + 274 + 3 * (g->clock_half != 0x2200) + 32 * (pose[1] == 122);
        unsigned hud = 354 - 3 * (tick >= 32) + 10275 * (tick == 31);
        draws.extra_cycles = actors + hud;
    } else {
        draws.actor_cycles = cycles;
    }
    *out = draws;
    return true;
}
