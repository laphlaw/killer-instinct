/* Arcade v1.5d Eyedol victim launches retain each response's original velocity. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <stdio.h>

static void verify_canyon_scripted_jumps(const uint8_t *bank) {
    /* In the arcade trace, an Up+Away retreat on the rising Canyon floor
     * selects action 23. Cover all three inputs and both fighter slots. */
    const unsigned actions[] = {22, 15, 23};
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned variant = 0; variant < 3; ++variant) {
            KiGame game;
            assert(ki_game_reset_canyon_players(&game,
                                                slot ? KI_CHARACTER_JAGO : KI_CHARACTER_EYEDOL,
                                                slot ? KI_CHARACTER_EYEDOL : KI_CHARACTER_JAGO, 0));
            KiFighter *fighter = &game.simulation.fighters[slot];
            fighter->elevation_q8 -= 30; /* Floor advanced since +98 was sampled. */
            assert(fighter->shadow_height_q8 == 0 && !fighter->airborne);
            unsigned forward = slot ? 1 : 2;
            KiTickInput input = {0};
            input.held[slot] = 4 | (variant == 0 ? 0 : variant == 1 ? forward : (forward ^ 3));
            assert(ki_game_step(&game, bank, &input));
            const KiCombatState *state = &game.combat.players[slot];
            assert(state->active && state->action == actions[variant] && !state->error);
            assert(fighter->combat_lock && fighter->animation != KI_ANIM_JUMP);
        }
    }
}

static void verify_forward_jump_shake(const uint8_t *bank) {
    KiGame game;
    assert(ki_game_reset_characters(&game, KI_CHARACTER_EYEDOL, KI_CHARACTER_FULGORE));
    /* MAME v1.5d, Mountain Temple: action 15 starts shake 4 at tick 45.
     * Its hit at tick 46 has no flash and leaves that shake running. */
    const int offsets[] = {6, -6, 5, -5, 4, -4, 3, -3, 2, -2, 1, -1};
    for (unsigned t = 0; t < 180; ++t) {
        KiTickInput input = {.tick = t};
        if (t >= 10 && t < 40) {
            input.held[0] = t == 10 ? 6 : 2;
        }
        assert(ki_game_step(&game, bank, &input));
        unsigned tick = game.simulation.tick;
        int expected = tick >= 45 && tick < 92 ? offsets[(tick - 44) / 4] : 0;
        assert(game.simulation.camera_y_q8 == 218112 + expected * 256);
        assert(game.combat.vitals[1].received_hits == (tick >= 46 ? 1u : 0u));
        assert(!game.combat.players[0].error && !game.combat.players[1].error &&
               !game.effects.errors);
    }
}

static void verify_winner_idle(const uint8_t *bank) {
    for (unsigned winner = 0; winner < 2; ++winner) {
        unsigned loser = 1 - winner;
        KiGame game;
        assert(ki_game_reset_players(&game, winner ? KI_CHARACTER_COMBO : KI_CHARACTER_EYEDOL,
                                     winner ? KI_CHARACTER_EYEDOL : KI_CHARACTER_COMBO, 2));
        game.simulation.fighters[0].x_q8 = 110 * 256;
        game.simulation.fighters[1].x_q8 = 170 * 256;
        KiVitalState *v = &game.combat.vitals[loser];
        v->life_q8 = 1;
        v->second_bar = 1;
        v->danger = 20;
        apply_hit(&game.combat, NULL, &game.simulation, winner, 14, NULL);
        KiAnimationState *idle = &game.animation[winner];
        for (unsigned t = 0; t < 600 && !v->defeated; ++t) {
            /* Keep the idle script away from a natural frame boundary. */
            idle->script_active = 1;
            idle->timer_q8 = 0x487;
            idle->idle_next = 2;
            KiTickInput in = {.tick = game.simulation.tick};
            assert(ki_game_step(&game, bank, &in));
        }
        assert(v->defeated && game.combat.finishing.result_owner == loser + 8);
        if (!winner) {
            assert(!idle->script_active);
            KiTickInput in = {.tick = game.simulation.tick};
            assert(ki_game_step(&game, bank, &in));
        }
        assert(idle->script_active && idle->idle_next == 1 && idle->frame == 1);
    }
}

static void verify_stomp_result(const uint8_t *bank) {
    KiGame game;
    assert(ki_game_reset_players(&game, KI_CHARACTER_COMBO, KI_CHARACTER_EYEDOL, 2));
    game.simulation.fighters[0].x_q8 = 110 * 256;
    game.simulation.fighters[1].x_q8 = 170 * 256;
    game.combat.vitals[0].life_q8 = 1;
    game.combat.vitals[0].second_bar = 1;
    game.combat.vitals[0].danger = 20;
    assert(select_action(&game.combat, NULL, &game.simulation, 1, 14, 0));
    apply_hit(&game.combat, NULL, &game.simulation, 1, 14, NULL);
    assert(!game.combat.vitals[0].life_q8);

    unsigned first_retry = 0;
    for (unsigned t = 0; t < 600 && !game.combat.vitals[0].defeated; ++t) {
        unsigned previous = game.combat.defeat_retries;
        KiTickInput in = {.tick = game.simulation.tick};
        assert(ki_game_step(&game, bank, &in));
        assert(!game.combat.players[0].error && !game.combat.players[1].error &&
               !game.effects.errors);
        unsigned attempts = game.combat.defeat_retries;
        if (attempts == previous) {
            continue;
        }
        assert(attempts == previous + 1);
        if (attempts == 1) {
            first_retry = game.simulation.tick;
        }
        assert(game.simulation.tick == first_retry + 3 * (attempts - 1));
        if (attempts < 100) {
            assert(!game.combat.vitals[0].defeated && !game.combat.finishing.result_owner);
            assert(game.combat.players[1].active && game.combat.players[1].action == 14);
        }
        if (attempts == 50) {
            uint8_t saved[KI_GAME_STATE_CAPACITY];
            size_t size = ki_game_save(&game, saved, sizeof saved);
            assert(size && ki_game_load(&game, saved, size));
            assert(game.combat.defeat_retries == 50);
        }
    }
    assert(game.combat.defeat_retries == 100);
    assert(game.combat.vitals[0].defeated && game.combat.finishing.result_owner == 8);
}

static void verify_headbutt_crossover(const uint8_t *bank) {
    const unsigned headbutts[] = {9, 10, 24};
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned variant = 0; variant < sizeof headbutts / sizeof headbutts[0]; ++variant) {
            KiGame game;
            assert(ki_game_reset_castle_rooftop_players_from(
                &game, slot ? KI_CHARACTER_COMBO : KI_CHARACTER_EYEDOL,
                slot ? KI_CHARACTER_EYEDOL : KI_CHARACTER_COMBO, 0, NULL));
            KiSimulation *sim = &game.simulation;
            KiFighter *eyedol = &sim->fighters[slot];
            KiFighter *opponent = &sim->fighters[1 - slot];
            KiCombatState *state = &game.combat.players[slot];
            const KiCombatHooks hooks = {.effect_bank = bank};
            KiInput input[2] = {0};

            /* Start the rush as the juggled opponent comes down on the other
             * side. Eyedol still has the pre-crossover motion axis. */
            sim->fighters[0].x_q8 = 72 * 256;
            sim->fighters[1].x_q8 = -72 * 256;
            opponent->elevation_q8 = opponent->shadow_height_q8 = 8 * 256;
            opponent->velocity_y_q8 = -2 * 256;
            opponent->airborne = true;
            ki_simulation_project(sim);
            eyedol->facing = slot ? 1 : -1;
            eyedol->motion_axis_x = 256;
            assert(select_action(&game.combat, &hooks, sim, slot, headbutts[variant], 0));

            int32_t start_x = eyedol->x_q8;
            bool struck = false;
            for (unsigned t = 0; t < 150 && state->active; ++t) {
                ki_combat_prepare_state(&game.combat, &hooks, sim, input);
                ki_combat_simulate_state(&game.combat, &hooks, sim, input);
                ki_combat_tick_state(&game.combat, &hooks, sim, input);
                if (t == 0) {
                    assert(slot ? eyedol->x_q8 > start_x : eyedol->x_q8 < start_x);
                }
                struck |= state->group == 29;
                assert(!state->error && !game.combat.players[1 - slot].error);
            }
            assert(struck && !state->active && !eyedol->velocity_x_q8);

            input[slot].attacks = 1;
            ki_combat_prepare_state(&game.combat, &hooks, sim, input);
            ki_combat_simulate_state(&game.combat, &hooks, sim, input);
            assert(state->active && state->action != headbutts[variant] && !state->error);
        }
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    static uint8_t bank[KI_FX_BYTES];
    FILE *file = fopen(argv[1], "rb");
    assert(file && fread(bank, 1, sizeof(bank), file) == sizeof(bank));
    fclose(file);
    unsigned cases = 0;
    /* Original response14 is Eyedol's ordinary knockdown; these four rows
     * retain their original higher velocities in the generated bank. */
    const unsigned hits[] = {14, 15, 31, 35, 36};
    const int source_launch[] = {6, 14, 20, 20, 12};
    assert(knockdown_responses[KI_CHARACTER_EYEDOL] == 14);
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned elevated = 0; elevated < 2; ++elevated) {
            for (unsigned i = 0; i < sizeof(hits) / sizeof(hits[0]); ++i) {
                KiGame g;
                assert(ki_game_reset_players(&g, slot ? 0 : KI_CHARACTER_EYEDOL,
                                             slot ? KI_CHARACTER_EYEDOL : 0, 1u << slot));
                KiFighter *a = &g.simulation.fighters[slot];
                KiFighter *v = &g.simulation.fighters[1 - slot];
                a->elevation_q8 = a->shadow_height_q8 = 4096;
                a->velocity_y_q8 = 2345;
                a->gravity = 77;
                if (elevated) {
                    v->elevation_q8 = v->shadow_height_q8 = 8192;
                    v->velocity_y_q8 = 1068;
                }
                const unsigned char *row = hit_defs[KI_CHARACTER_EYEDOL][hits[i]];
                assert(row[6] == source_launch[i] && row[7] == 48);
                apply_hit(&g.combat, NULL, &g.simulation, slot, hits[i], NULL);
                assert(g.combat.hit_event.damage_q8 > 0);
                assert(g.combat.hit_event.hit_type == hits[i]);
                assert(g.combat.players[1 - slot].reaction == 19);
                assert(v->velocity_y_q8 == source_launch[i] * 256 && v->gravity == 96);
                assert(a->velocity_y_q8 == 2345 && a->gravity == 77);
                ++cases;
            }
        }
        /* Smaller Eyedol launches and other fighters' strong launches retain
         * their source values. Eyedol as the victim does not trigger the cap. */
        for (unsigned control = 0; control < 3; ++control) {
            KiGame g;
            unsigned attacker = control ? KI_CHARACTER_THUNDER : KI_CHARACTER_EYEDOL;
            unsigned victim = control == 2 ? KI_CHARACTER_EYEDOL : KI_CHARACTER_FULGORE;
            assert(
                ki_game_reset_characters(&g, slot ? victim : attacker, slot ? attacker : victim));
            unsigned hit = control ? 119 : 26;
            const unsigned char *row = hit_defs[attacker][hit];
            apply_hit(&g.combat, NULL, &g.simulation, slot, hit, NULL);
            assert(g.simulation.fighters[1 - slot].velocity_y_q8 == (int8_t)row[6] * 256);
            assert(g.simulation.fighters[1 - slot].gravity == row[7] * 2);
            ++cases;
        }
    }
    /* Actual VM/motion/contact routes, separately from the conditioned leaves.
     * Neutral Up uses ordinary input; the offensive cases enter source actions
     * directly to isolate their contact trajectories from command/AI selection. */
    const unsigned actions[] = {12, 20, 29, 30, 31, 34, 35, 22};
    const int peak_units[] = {255, 255, 187, 187, 187, 525, 525, 62};
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned i = 0; i < sizeof(actions) / sizeof(actions[0]); ++i) {
            KiGame g;
            assert(ki_game_reset_players(&g, slot ? 0 : KI_CHARACTER_EYEDOL,
                                         slot ? KI_CHARACTER_EYEDOL : 0, 1u << slot));
            g.simulation.fighters[0].x_q8 = 110 * 256;
            g.simulation.fighters[1].x_q8 = 170 * 256;
            bool jump = actions[i] == 22;
            if (!jump) {
                assert(select_action(&g.combat, NULL, &g.simulation, slot, actions[i], 0));
            }
            int peak[2] = {0};
            for (unsigned t = 0; t < 350; ++t) {
                KiTickInput in = {.tick = g.simulation.tick};
                if (jump && t == 10) {
                    in.held[slot] = 4;
                }
                assert(ki_game_step(&g, bank, &in));
                assert(!g.combat.players[0].error && !g.combat.players[1].error);
                for (unsigned p = 0; p < 2; ++p) {
                    if (g.simulation.fighters[p].elevation_q8 > peak[p]) {
                        peak[p] = g.simulation.fighters[p].elevation_q8;
                    }
                }
            }
            assert(!g.effects.errors);
            if (!jump) {
                assert(g.combat.vitals[1 - slot].received_hits > 0);
            }
            unsigned launched = jump ? slot : 1 - slot;
            assert(peak[launched] >= peak_units[i] * 256 &&
                   peak[launched] < (peak_units[i] + 1) * 256);
            assert(peak[1 - launched] == 0);
            ++cases;
        }
    }
    verify_stomp_result(bank);
    verify_winner_idle(bank);
    verify_forward_jump_shake(bank);
    verify_canyon_scripted_jumps(bank);
    verify_headbutt_crossover(bank);
    printf("EYEDOL_LAUNCH cases=%u both_slots ground_air original_rows attacker_preserved controls "
           "headbutt_crossover\n",
           cases);
}
