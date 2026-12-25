/* Phase boundary tests only; original actor continuation is tested separately. */
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    unsigned before[2], phase[2], after[2], order[8], count;
    unsigned stop_slot;
    KiActorPhaseResult result;
} Probe;

static void before(void *context, KiSimulation *s, unsigned p) {
    Probe *q = context;
    ++q->before[p];
    q->order[q->count++] = p * 3;
    assert(s->fighters[p].elevation_q8 == 3000);
}

static KiActorPhaseResult phase(void *context, KiSimulation *s, unsigned p, int32_t ground) {
    Probe *q = context;
    ++q->phase[p];
    q->order[q->count++] = p * 3 + 1;
    KiFighter *f = &s->fighters[p];
    assert(ground == 0 && f->elevation_q8 == 952 && f->velocity_y_q8 == -2048);
    assert(f->reaction_landing && !f->guard_interrupt);
    assert(f->animation == KI_ANIM_JUMP && f->shadow_height_q8 == 3000);
    return p == q->stop_slot ? q->result : KI_ACTOR_PHASE_HANDLED;
}

static unsigned after(void *context, KiSimulation *s, unsigned p) {
    Probe *q = context;
    ++q->after[p];
    q->order[q->count++] = p * 3 + 2;
    if (q->result == KI_ACTOR_PHASE_HANDLED) {
        assert(s->fighters[p].reaction_landing);
        assert(s->fighters[p].animation == KI_ANIM_JUMP);
    }
    return 2;
}

static bool gate(void *context, KiSimulation *s, unsigned p) {
    Probe *q = context;
    assert(s->fighters[p].elevation_q8 == 3000);
    return p != q->stop_slot;
}

static KiSimulation setup(void) {
    KiGame g;
    assert(ki_game_reset_players(&g, KI_CHARACTER_SABREWULF, KI_CHARACTER_SABREWULF, 0));
    for (unsigned p = 0; p < 2; ++p) {
        KiFighter *f = &g.simulation.fighters[p];
        f->elevation_q8 = f->shadow_height_q8 = 3000;
        f->velocity_y_q8 = -2048;
        f->motion_rate = 256;
        f->gravity = 0;
        f->animation = KI_ANIM_JUMP;
        f->reaction_landing = true;
        f->guard_interrupt = false;
        f->combat_lock = true;
        f->motion_controls = false;
    }
    return g.simulation;
}

static KiActorPhaseResult grounded_phase(void *context, KiSimulation *s, unsigned p,
                                         int32_t ground) {
    unsigned *seen = context;
    assert(s->fighters[p].elevation_q8 == ground);
    assert(s->fighters[p].velocity_y_q8 == -1536);
    *seen |= 1u << p;
    return KI_ACTOR_PHASE_HANDLED;
}

int main(void) {
    KiInput in[2] = {{0}};
    for (unsigned slot = 0; slot < 2; ++slot) {
        KiSimulation s = setup();
        KiFighter untouched = s.fighters[1];
        Probe q = {.stop_slot = slot, .result = KI_ACTOR_PHASE_STOP};
        assert(!ki_simulation_tick_interleaved_phase(&s, in, &q, before, after, phase, NULL));
        assert(q.before[slot] == 1 && q.phase[slot] == 1 && q.after[slot] == 0);
        assert(s.tick == 0 && s.fighters[slot].elevation_q8 == 952);
        if (!slot) {
            assert(!q.before[1] && !memcmp(&s.fighters[1], &untouched, sizeof untouched));
        } else {
            assert(q.after[0] == 1);
        }
        for (unsigned i = 0; i < q.count; ++i) {
            assert(q.order[i] == i);
        }
    }
    for (unsigned slot = 0; slot < 2; ++slot) {
        KiSimulation s = setup();
        Probe q = {.stop_slot = slot};
        assert(!ki_simulation_tick_interleaved_phase(&s, in, &q, before, after, phase, gate));
        assert(q.before[slot] == 1 && !q.phase[slot] && !q.after[slot]);
        assert(s.fighters[slot].elevation_q8 == 3000 && s.tick == 0);
        if (!slot) {
            assert(!q.before[1]);
        } else {
            assert(q.after[0] == 1);
        }
    }
    KiSimulation s = setup();
    Probe q = {.result = KI_ACTOR_PHASE_HANDLED};
    assert(ki_simulation_tick_interleaved_phase(&s, in, &q, before, after, phase, NULL));
    assert(q.count == 6 && q.after[0] == 1 && q.after[1] == 1 && s.tick == 1);
    for (unsigned i = 0; i < 6; ++i) {
        assert(q.order[i] == i);
    }
    KiSimulation legacy = setup(), forwarded = legacy;
    ki_simulation_tick_interleaved(&legacy, in, NULL, NULL, NULL);
    assert(ki_simulation_tick_interleaved_phase(&forwarded, in, NULL, NULL, NULL, NULL, NULL));
    assert(!memcmp(&legacy, &forwarded, sizeof legacy));
    s = setup();
    s.freeze_actors = 1;
    memset(&q, 0, sizeof q);
    assert(ki_simulation_tick_interleaved_phase(&s, in, &q, before, after, phase, NULL) &&
           !q.count);

    s = setup();
    s.stage = 12; /* Altar uses the flat floor path. */
    for (unsigned p = 0; p < 2; ++p) {
        KiFighter *f = &s.fighters[p];
        f->elevation_q8 = ki_simulation_ground(&s, p);
        f->shadow_height_q8 = 0;
        f->velocity_y_q8 = 0;
    }
    unsigned grounded_slots = 0;
    assert(ki_simulation_tick_interleaved_phase(&s, in, &grounded_slots, NULL, NULL, grounded_phase,
                                                NULL));
    assert(grounded_slots == 3);

    puts("PASS postvertical phase/order/handled/partial-stop/freeze/NULL forwarding/floor clamp");
    return 0;
}
