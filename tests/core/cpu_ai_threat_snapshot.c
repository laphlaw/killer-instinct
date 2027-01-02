/* Source06abc..06acc publication through actual private production paths.
 * TJ action8's immutable opcode8/frame prefix is supplied to both interpreters;
 * projectile use is a conditioned native fixture, not a natural shot witness.
 * Projectile Z includes the flat-stage origin at 68608. */
#include "core/combat/combat.c"
#include <limits.h>
#include <stdio.h>

#define PROGRAM UINT32_C(0x880479e4)

enum { PROJECTILE_SLOT = 7 };

static void original_program(void) {
    assert(action_defs[KI_CHARACTER_COMBO][8].script == PROGRAM);
    const unsigned char bytes[] = {0, 8, 150, 0x16, 1, 1};
    for (unsigned i = 0; i < sizeof bytes; ++i) {
        assert(script_byte(0, PROGRAM + i) == bytes[i]);
    }
}

static void fighter_publish(KiCombatRuntime *runtime, KiSimulation *simulation, unsigned source,
                            int32_t height) {
    KiFighter *fighter = &simulation->fighters[source];
    fighter->character = KI_CHARACTER_COMBO;
    fighter->shadow_height_q8 = height;
    fighter->airborne = height == 0; /* Deliberately contradict word98. */
    fighter->elevation_q8 = height == 0 ? 12345 : 0;
    runtime->players[source].active = 1;
    runtime->players[source].script = PROGRAM;
    runtime->players[source].timer_q8 = 0;
    const KiInput input = {0};
    advance_fighter_script(runtime, NULL, simulation, source, &input);
    assert(runtime->players[source].script == PROGRAM + 6);
    assert(runtime->players[source].error == 0);
}

static void projectile_publish(KiCombatRuntime *runtime, KiSimulation *simulation,
                               KiEffectsState *effects, unsigned owner, int32_t height) {
    KiEffect *effect = &effects->actors[PROJECTILE_SLOT];
    *effect = (KiEffect){.type = 18,
                         .owner = (uint8_t)owner,
                         .character = KI_CHARACTER_COMBO,
                         .pc = PROGRAM,
                         .z = 68608,
                         .shadow_height = height,
                         .y = height == 0 ? 12345 : 0};
    /* Notification belongs to the recipient and samples this pool actor,
     * even when the credited fighter's word98 says the opposite. */
    simulation->fighters[owner].shadow_height_q8 = height == 0 ? INT32_MIN : 0;
    simulation->fighters[owner].airborne = height == 0;
    advance_projectile_script(runtime, NULL, effects, simulation, PROJECTILE_SLOT);
    assert(effect->pc == PROGRAM + 6 && effects->errors == 0);
}

static void published(const KiGuardState *guard, unsigned source, int32_t height) {
    assert(guard->source_air == (height != 0));
    assert(guard->source == source && guard->held_source == source);
    assert(guard->kind == 6 && guard->ticks == 18);
}

static unsigned publication_cases(void) {
    const int32_t heights[] = {0, 1, -1, INT32_MIN, 0x4000};
    unsigned cases = 0;
    for (unsigned source = 0; source < 2; ++source) {
        for (unsigned h = 0; h < sizeof heights / sizeof heights[0]; ++h) {
            for (unsigned projectile = 0; projectile < 2; ++projectile) {
                KiCombatRuntime runtime = {0};
                KiSimulation simulation;
                ki_simulation_reset(&simulation);
                KiEffectsState effects = {0};
                runtime.guards[source].source_air = 173;
                runtime.guards[1 - source].source_air = 255;
                simulation.fighters[0].x_q8 = simulation.fighters[1].x_q8 = 0;
                if (projectile) {
                    projectile_publish(&runtime, &simulation, &effects, source, heights[h]);
                } else {
                    fighter_publish(&runtime, &simulation, source, heights[h]);
                }
                published(&runtime.guards[1 - source],
                          projectile ? PROJECTILE_SLOT + 1 : source + 1, heights[h]);
                assert(runtime.guards[source].source_air == 173);
                /* A later height change is not a new publication. */
                simulation.fighters[source].shadow_height_q8 = heights[h] == 0 ? -1 : 0;
                effects.actors[PROJECTILE_SLOT].shadow_height = heights[h] == 0 ? -1 : 0;
                assert(runtime.guards[1 - source].source_air == (heights[h] != 0));
                ++cases;
            }
        }
    }
    return cases;
}

static void rejection_and_overwrite(void) {
    for (unsigned projectile = 0; projectile < 2; ++projectile) {
        KiCombatRuntime runtime = {0};
        KiSimulation simulation;
        ki_simulation_reset(&simulation);
        KiEffectsState effects = {0};
        runtime.guards[1] = (KiGuardState){
            .source = 29, .kind = 9, .held_source = 31, .ticks = 7, .source_air = 181};
        KiGuardState before;
        memcpy(&before, &runtime.guards[1], sizeof before);
        simulation.fighters[0].x_q8 = 0;
        simulation.fighters[1].x_q8 = 151 * 256;
        if (projectile) {
            projectile_publish(&runtime, &simulation, &effects, 0, -1);
        } else {
            fighter_publish(&runtime, &simulation, 0, -1);
        }
        assert(memcmp(&before, &runtime.guards[1], sizeof before) == 0);
        /* Exact150 boundary qualifies at equal depth.
         * A new publication replaces the old raw byte, including1->0. */
        simulation.fighters[1].x_q8 = 150 * 256;
        if (projectile) {
            projectile_publish(&runtime, &simulation, &effects, 0, -1);
        } else {
            fighter_publish(&runtime, &simulation, 0, -1);
        }
        assert(runtime.guards[1].source_air == 1);
        if (projectile) {
            projectile_publish(&runtime, &simulation, &effects, 0, 0);
        } else {
            fighter_publish(&runtime, &simulation, 0, 0);
        }
        assert(runtime.guards[1].source_air == 0);
    }
}

/* The arcade rounds the signed world deltas, not the absolute range.
 * With X=90 and Z=120 the test sits exactly on a radius of 150. */
static void projected_boundary(void) {
    const unsigned stages[] = {KI1_STAGE_BOXING_GYM, KI1_STAGE_CASTLE_ROOFTOP,
                               KI1_STAGE_CHICAGO_ROOFTOP, KI1_STAGE_DESERT_ROOFTOP,
                               KI1_STAGE_SKY_PLATFORM};
    for (unsigned i = 0; i < sizeof stages / sizeof stages[0]; ++i) {
        int sign = stages[i] == KI1_STAGE_BOXING_GYM || stages[i] == KI1_STAGE_SKY_PLATFORM
                       ? 1
                       : -1;
        for (unsigned axis = 0; axis < 2; ++axis) {
            for (unsigned extra = 255; extra <= 256; ++extra) {
                for (unsigned projectile = 0; projectile < 2; ++projectile) {
                    KiCombatRuntime runtime = {0};
                    KiSimulation sim;
                    ki_simulation_reset(&sim);
                    sim.stage = stages[i];
                    sim.fighters[0].x_q8 = sim.fighters[0].depth_q8 = 0;
                    sim.fighters[1].x_q8 = sign * (90 * 256 + (axis ? 0 : (int)extra));
                    sim.fighters[1].depth_q8 = sign * (120 * 256 + (axis ? (int)extra : 0));
                    if (projectile) {
                        KiEffectsState effects = {0};
                        projectile_publish(&runtime, &sim, &effects, 0, 1);
                    } else {
                        fighter_publish(&runtime, &sim, 0, 1);
                    }
                    if (extra == 255) {
                        published(&runtime.guards[1], projectile ? PROJECTILE_SLOT + 1 : 1, 1);
                    } else {
                        assert(!runtime.guards[1].source && !runtime.guards[1].ticks);
                    }
                }
            }
        }
    }
}

static void expiry_retains(void) {
    for (unsigned player = 0; player < 2; ++player) {
        KiCombatRuntime runtime = {0};
        KiSimulation simulation;
        ki_simulation_reset(&simulation);
        KiInput inputs[2] = {{0}, {0}};
        KiCombatActorContext context = {.runtime = &runtime, .input = inputs};
        runtime.guards[player] =
            (KiGuardState){.source = 1, .kind = 6, .held_source = 1, .ticks = 1, .source_air = 255};
        actor_before(&context, &simulation, player);
        const KiGuardState *guard = &runtime.guards[player];
        assert(!guard->source && !guard->kind && !guard->held_source && !guard->ticks);
        assert(guard->source_air == 255);
        actor_before(&context, &simulation, player);
        assert(guard->source_air == 255); /* Already-zero countdown path too. */
    }
}

static void retained_natural_invariant(void) {
    /* Reused original direct-actors.csv tick1192 sampled invariant:
     * recipient0 {27=1,5c=2,5d=2,5f=14}, source player1 word98=0.
     * Supplying that tuple to native actor_before is conditioned; this does
     * not replay the original publication or its preceding actor chronology. */
    KiCombatRuntime runtime = {0};
    KiSimulation simulation;
    ki_simulation_reset(&simulation);
    KiInput inputs[2] = {{0}, {0}};
    KiCombatActorContext context = {.runtime = &runtime, .input = inputs};
    runtime.guards[0] = (KiGuardState){.source = 2, .kind = 2, .ticks = 14, .source_air = 1};
    simulation.fighters[1].shadow_height_q8 = 0;
    actor_before(&context, &simulation, 0);
    assert(runtime.guards[0].source == 2 && runtime.guards[0].kind == 2);
    assert(runtime.guards[0].ticks == 13 && runtime.guards[0].source_air == 1);
    assert(simulation.fighters[1].shadow_height_q8 == 0);
}

int main(void) {
    original_program();
    unsigned cases = publication_cases();
    rejection_and_overwrite();
    projected_boundary();
    expiry_retains();
    retained_natural_invariant();
    printf("THREAT_SNAPSHOT publication_cases=%u both_slots=1 integer_word98=1 "
           "radius_retention=1 overwrite=1 expiry_retention=1 retained_natural_tuple=1\n",
           cases);
    return 0;
}
