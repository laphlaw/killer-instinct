#pragma once
#include "core/simulation/animation.h"
#include "runtime/arcade_ai.h"
#include "runtime/session.h"

/* READY only, including both idle scripts and the actor pass through 09A4.
 * No stage drawing or following frame is inferred here. */
typedef struct {
    uint64_t cycles[2];
    unsigned count, actor_cycles;
} KiIdleDraws;

static inline bool ki_direct_idle_draws(KiIdleDraws *out, const KiGame *g, uint64_t entry) {
    if (!g || !out) {
        return false;
    }
    unsigned cpu = g->simulation.fighters[1].character;
    unsigned stage = g->simulation.stage;
    unsigned tick = g->simulation.tick;
    if (entry > UINT64_MAX - 1695456u || tick >= KI_SESSION_CPU_START || g->combat.cpu_mask != 2 ||
        g->combat.round_ticks != KI_SESSION_READY_TICKS - tick || g->combat.freeze_ticks ||
        g->combat.pending_freeze || g->simulation.fighters[0].character != KI_CHARACTER_COMBO ||
        !((stage == KI1_STAGE_TIGER_SHRINE && cpu == KI_CHARACTER_JAGO) ||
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
        if (start) {
            draws.cycles[draws.count++] = cycle + (!tick ? 33 : 62);
        }
        /* Reselection, a timed pose change, or just the duration decrement. */
        cycle += !tick ? 99 : start ? 131 : a->timer_q8 < 256 ? 59 : 9;
        cycle += 64 + (!tick ? 3 : 0);
    }
    *out = draws;
    return true;
}
