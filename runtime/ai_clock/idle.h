#pragma once
#include "core/simulation/animation.h"
#include "runtime/arcade_ai.h"
#include "runtime/session.h"

/* READY only, including both idle scripts and the actor pass through 09A4.
 * No stage drawing or following frame is inferred here. */
typedef struct {
    uint64_t cycles[7];
    unsigned count, actor_cycles;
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
