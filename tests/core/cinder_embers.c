/* Source03c28/0ae3c/054ec boundary checks; natural replay is separate. */
#include "core/effects/effects.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned calls;

static unsigned random_output(void *user) {
    static const unsigned values[] = {255, 0, 255, 255};
    (void)user;
    return values[calls++ % 4];
}

static bool same_lifecycle(const KiEffectsState *a, const KiEffectsState *b) {
    for (unsigned i = 0; i < KI_PARTICLES; ++i) {
        const KiParticle *x = &a->particles[i], *y = &b->particles[i];
        if (x->type != y->type ||
            (x->type && (x->life != y->life || x->phase != y->phase || x->color != y->color))) {
            return false;
        }
    }
    return true;
}

static void replay_from_clock(KiEffectsState *pool, KiSimulation *simulation, unsigned start) {
    ki_effects_reset(pool);
    for (unsigned clock = start; clock < 222; ++clock) {
        simulation->tick = clock & 1; /* Clock222 is even; only parity is sampled. */
        ki_effects_cinder_embers(pool, simulation, 0, clock, random_output, NULL);
        ki_effects_tick(pool, NULL, simulation);
    }
    simulation->tick = 0;
}

int main(void) {
    KiSimulation simulation = {0};
    simulation.fighters[0] = (KiFighter){.character = 7, .facing = 1, .x_q8 = 10000};
    KiEffectsState pool, short_run, long_run, wrong_phase;
    ki_effects_reset(&pool);
    ki_effects_cinder_bootstrap(&pool, &simulation);
    static const unsigned lives[] = {17, 0, 1, 3, 5, 7, 9, 11, 13, 15};
    for (unsigned i = 0; i < KI_PARTICLES; ++i) {
        assert(pool.particles[i].type == (i < 10 && lives[i] ? 2 : 0));
        if (pool.particles[i].type) {
            assert(pool.particles[i].life == lives[i]);
            assert(pool.particles[i].phase == 19 - lives[i] && pool.particles[i].color == 2);
        }
    }
    replay_from_clock(&short_run, &simulation, 200);
    replay_from_clock(&long_run, &simulation, 0);
    replay_from_clock(&wrong_phase, &simulation, 202);
    assert(same_lifecycle(&pool, &short_run) && same_lifecycle(&pool, &long_run));
    assert(!same_lifecycle(&pool, &wrong_phase));

    for (unsigned i = 0; i < KI_PARTICLES; ++i) {
        pool.particles[i].type = 1;
    }
    calls = 0;
    ki_effects_cinder_embers(&pool, &simulation, 0, simulation.tick + 222, random_output, NULL);
    assert(calls == 0); /* Exhaustion must not advance the shared RNG. */
    pool.particles[199].type = 0;
    ki_effects_cinder_embers(&pool, &simulation, 0, simulation.tick + 222, random_output, NULL);
    const KiParticle *spark = &pool.particles[199];
    assert(calls == 4 && spark->type == 2 && spark->life == 19 && spark->phase == 0);
    assert(spark->x == 10000 + 31 * 256 && spark->z == 68608 + 15 * 256);
    assert(spark->y == 255 * 96 && spark->vy == 830 && spark->gravity == 0);

    ki_effects_reset(&pool);
    simulation.stage = 9;
    simulation.fighters[1] = (KiFighter){.character = 7,
                                         .motion_axis_x = -128,
                                         .motion_axis_z = 64,
                                         .impact_axis_x = 128,
                                         .impact_axis_z = -64,
                                         .impact_impulse_q8 = 1024,
                                         .impact_speed_q8 = 900,
                                         .x_q8 = 10000,
                                         .depth_q8 = 2000,
                                         .elevation_q8 = 3000};
    calls = 0;
    ki_effects_cinder_embers(&pool, &simulation, 1, simulation.tick + 222, random_output, NULL);
    spark = &pool.particles[0];
    assert(calls == 4 && spark->x == 10000 + 512 + 31 * 128 + 15 * 64);
    assert(spark->z == 68608 + 2000 - 256 - 31 * 64 + 15 * 128);
    assert(spark->y == 3000 + 255 * 96);
    assert(simulation.fighters[1].x_q8 == 10000 &&
           simulation.fighters[1].impact_impulse_q8 == 1024);
    simulation.tick = 1;
    ki_effects_cinder_embers(&pool, &simulation, 1, simulation.tick + 222, random_output, NULL);
    simulation.tick = 0;
    simulation.fighters[1].character = 1;
    ki_effects_cinder_embers(&pool, &simulation, 1, simulation.tick + 222, random_output, NULL);
    assert(calls == 4);
    puts("Cinder ember allocation, clock, RNG, axes, impact and bootstrap checks passed");
}
