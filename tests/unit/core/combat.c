/* Exercise the hit-resolution boundary with a synthetic contact, independent of
 * stage geometry, asset banks and action scripts. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <stdio.h>

static void input_edges(void) {
    KiCommandHistory history = {.cursor = 255, .count = 255};
    const uint8_t pressed[14] = {0x01, 0x02, 0x01, 0, 0x04, 0, 0x04, 0};
    const uint8_t released[14] = {0, 0x02, 0, 0, 0x04, 0, 0, 0, 1, 0};
    ki_combat_history_publish_raw(&history, pressed);
    assert(history.cursor == 0 && history.count == 256);
    assert(history.held[0] == 0x201 && history.pressed[0] == 1);
    assert(history.pressed[1] == 4 && history.samples[0][255] == 0x10201);
    ki_combat_history_publish_raw(&history, released);
    assert(history.cursor == 1 && history.count == 256);
    assert(history.held[0] == 0x200 && !history.pressed[0] && history.released[0] == 1);
    assert(history.held[1] == 4 && !history.pressed[1] && !history.released[1]);
}

static void commands(void) {
    uint32_t history[256] = {[255] = 512};
    KiCommandContext context = {
        .history = history,
        .facing = 1,
        .pressed = 1,
        .permission_mask = 1,
    };
    KiCommandResult result = ki_commands_select(&context);
    assert(result.matched && result.action == 17 && result.metadata == 23);
    context.facing = -1;
    assert(!ki_commands_select(&context).matched);
    history[255] = 256;
    context.gate = 1; /* Allow only the release action. */
    result = ki_commands_select(&context);
    assert(result.matched && result.action == -1);
    context.gate = 129; /* Invert the allow-list. */
    assert(ki_commands_select(&context).action == 17);

    context.pressed = 0;
    context.released = 1;
    context.gate = 0;
    context.self.flags = 4; /* Queue the release until a gate is available. */
    history[254] = 1;
    assert(!ki_commands_select(&context).matched);
    history[253] = 1;
    result = ki_commands_select(&context);
    assert(result.matched && result.action == -1 && context.pending == 19);
    context.gate = 1;
    context.released = 0;
    result = ki_commands_select(&context);
    assert(result.action == 19 && result.release == 1 && result.metadata == 29);
}

static void contact(unsigned attacker, bool blocked) {
    KiGame game;
    assert(ki_game_reset_players(&game, 0, 0, 0));
    const unsigned defender = 1 - attacker;
    if (blocked) {
        game.combat.players[defender].flags = 8;
        game.combat.guards[defender].active = 1;
    }
    apply_hit(&game.combat, NULL, &game.simulation, attacker, 1, NULL);
    const unsigned damage = blocked ? 2 * 256 : 10 * 256;
    assert(game.combat.hit_event.serial == 1 && game.combat.hit_event.damage_q8 == damage);
    assert(game.combat.vitals[defender].life_q8 == 0x7800 - damage);
    assert(game.combat.vitals[attacker].life_q8 == 0x7800);
    assert(game.combat.pending_freeze == (blocked ? 3u : 5u));
}

static void breaker_delay_lifetime(void) {
    KiGame game;
    const KiInput inputs[2] = {{0}};
    assert(ki_game_reset_players(&game, 0, 1, 0));
    game.combat.cpu_breaker_frequency = KI_CPU_BREAKERS_REDUCED;
    game.combat.cpu_breaker_delay[1] = 3;
    game.combat.players[1].flags = 16;

    (void)prepare_actor(&game.combat, NULL, &game.simulation, inputs, 0, 0, false);
    assert(game.combat.cpu_breaker_delay[1] == 3);
    /* The reaction continues even while the command gate closes. */
    game.combat.players[1].command_gate = 0;
    (void)prepare_actor(&game.combat, NULL, &game.simulation, inputs, 1, 0, false);
    assert(game.combat.cpu_breaker_delay[1] == 2);
    (void)prepare_actor(&game.combat, NULL, &game.simulation, inputs, 1, 0, false);
    assert(game.combat.cpu_breaker_delay[1] == 1);
    (void)prepare_actor(&game.combat, NULL, &game.simulation, inputs, 1, 0, false);
    assert(game.combat.cpu_breaker_delay[1] == 1);
    game.combat.players[1].flags = 0;
    (void)prepare_actor(&game.combat, NULL, &game.simulation, inputs, 1, 0, false);
    assert(game.combat.cpu_breaker_delay[1] == 0);
}

static void result_clock_scoring(void) {
    KiGame game;
    assert(ki_game_reset_players(&game, 0, 1, 0));
    game.combat.finishing.result_owner = 9;
    game.combat.finishing.result_ticks = 101;
    ki_combat_announcer_tick(&game.combat, NULL, &game.simulation, true);
    assert(game.combat.vitals[0].score == 100000);
    game.combat.vitals[0].score = 0;
    const unsigned timeout_modes[] = {KI_RESULT_TIMEOUT, KI_RESULT_TIMEOUT_DRAW};
    for (unsigned i = 0; i < sizeof timeout_modes / sizeof *timeout_modes; ++i) {
        game.combat.result_mode = timeout_modes[i];
        game.combat.finishing.result_ticks = 101;
        ki_combat_announcer_tick(&game.combat, NULL, &game.simulation, true);
        assert(game.combat.vitals[0].score == 0);
    }
}

static void round_transition_preserves_jump(void) {
    /* Reproduce the neutral human and forward CPU Cinder jumps captured on
     * Mountain Temple. The first life bar changes while P2 is airborne. */
    for (unsigned cpu = 0; cpu < 2; ++cpu) {
        KiGame game;
        assert(ki_game_reset_players(&game, KI_CHARACTER_COMBO, KI_CHARACTER_CINDER, cpu << 1));
        KiInput inputs[2] = {{0}, {.direction = cpu ? -1 : 0, .up = true}};
        ki_game_tick(&game, NULL, inputs);
        inputs[1] = (KiInput){0};
        ki_game_tick(&game, NULL, inputs);
        KiFighter *jumper = &game.simulation.fighters[1];
        assert(jumper->animation == KI_ANIM_JUMP && jumper->airborne);
        assert(jumper->elevation_q8 == (cpu ? 2083 : 2187));
        assert(jumper->velocity_y_q8 == (cpu ? 2564 : 2692));

        game.combat.round_ticks = game.combat.round_6229 = 111;
        game.combat.round_loser = 0;
        game.combat.vitals[0].second_bar = 1;
        ki_game_tick(&game, NULL, inputs);
        assert(game.combat.round_ticks == 110 && jumper->animation == KI_ANIM_JUMP);
        assert(jumper->elevation_q8 == (cpu ? 4065 : 4273));
        assert(jumper->velocity_y_q8 == (cpu ? 2440 : 2568));

        const unsigned touchdown = cpu ? 44 : 46;
        while (game.simulation.tick < touchdown) {
            assert(jumper->elevation_q8 > 0);
            ki_game_tick(&game, NULL, inputs);
        }
        assert(jumper->animation == KI_ANIM_LANDING && !jumper->airborne);
        assert(jumper->elevation_q8 == 0 && jumper->velocity_y_q8 == -1536);
    }
}

static void downed_priority_checkpoint(void) {
    KiGame game, restored;
    assert(ki_game_reset_players(&game, 0, 1, 0));
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    size_t bytes = ki_game_save(&game, wire, sizeof wire);
    assert(bytes && wire[4] == 72);
    for (unsigned p = 0; p < 2; ++p) {
        game.combat.downed_priority = 128 + p;
        game.combat.danger_lock = 1;
        game.combat.defeat_retries = p;
        assert(ki_game_save(&game, wire, sizeof wire) == bytes && wire[4] == 75);
        assert(ki_game_load(&restored, wire, bytes));
        assert(restored.combat.downed_priority == 128 + p && restored.combat.danger_lock == 1);
        assert(restored.combat.defeat_retries == p);
        wire[4] = p ? 74 : 72;
        assert(!ki_game_load(&restored, wire, bytes));
    }
    game.combat.downed_priority = 130;
    assert(ki_game_save(&game, wire, sizeof wire) == bytes);
    assert(!ki_game_load(&restored, wire, bytes));
}

static void clock_and_checkpoint(void) {
    KiGame game, restored;
    assert(ki_game_reset_players(&game, 0, 1, 0));
    assert(game.match_clock == 0x909c0);
    const KiInput inputs[2] = {{0}};
    game.match_clock = 0x100;
    ki_game_tick(&game, NULL, inputs);
    assert(game.match_clock == 70 && game.clock_counter == 1);
    game.combat.danger_lock = 1;
    ki_game_tick(&game, NULL, inputs);
    assert(game.match_clock == 70 && game.clock_counter == 1);
    game.combat.danger_lock = 0;

    uint8_t wire[KI_GAME_STATE_CAPACITY], roundtrip[KI_GAME_STATE_CAPACITY];
    size_t size = ki_game_save(&game, wire, sizeof wire);
    assert(size > 16 && ki_game_load(&restored, wire, size));
    assert(restored.combat.cpu_breaker_frequency == KI_CPU_BREAKERS_ARCADE);
    game.combat.cpu_breaker_frequency = KI_CPU_BREAKERS_OFF;
    assert(ki_game_save(&game, wire, sizeof wire) == size);
    assert(ki_game_load(&restored, wire, size));
    assert(restored.combat.cpu_breaker_frequency == KI_CPU_BREAKERS_OFF);
    assert(ki_game_save(&restored, roundtrip, sizeof roundtrip) == size);
    assert(memcmp(wire, roundtrip, size) == 0);
    wire[size - 1] ^= 1;
    assert(!ki_game_load(&restored, wire, size));
    assert(!ki_game_load(&restored, wire, size - 1));
    int facing = game.simulation.fighters[0].facing;
    game.simulation.fighters[0].facing = 0;
    assert(ki_game_save(&game, wire, sizeof wire) == size);
    assert(!ki_game_load(&restored, wire, size)); /* Valid checksum, invalid state. */
    game.simulation.fighters[0].facing = facing;
    assert(ki_game_save(&restored, wire, sizeof wire) == size);
    assert(memcmp(wire, roundtrip, size) == 0);
    ki_game_tick(&game, NULL, inputs);
    ki_game_tick(&restored, NULL, inputs);
    assert(game.match_clock == 69 && game.clock_counter == 2);
    assert(ki_game_save(&game, wire, sizeof wire) == size);
    assert(ki_game_save(&restored, roundtrip, sizeof roundtrip) == size);
    assert(memcmp(wire, roundtrip, size) == 0);
    ki_game_reset_fight_in_place(&restored, 0, 1);
    assert(restored.combat.cpu_breaker_frequency == KI_CPU_BREAKERS_OFF);

    game.combat.cpu_breaker_frequency = KI_CPU_BREAKERS_REDUCED;
    game.combat.cpu_breaker_delay[0] = 1;
    game.combat.cpu_breaker_delay[1] = 31;
    assert(ki_game_save(&game, wire, sizeof wire) == size);
    assert(ki_game_load(&restored, wire, size));
    assert(restored.combat.cpu_breaker_frequency == KI_CPU_BREAKERS_REDUCED);
    assert(restored.combat.cpu_breaker_delay[0] == 1 && restored.combat.cpu_breaker_delay[1] == 31);
    ki_game_reset_fight_in_place(&restored, 0, 1);
    assert(restored.combat.cpu_breaker_frequency == KI_CPU_BREAKERS_REDUCED);
    assert(restored.combat.cpu_breaker_delay[0] == 0 && restored.combat.cpu_breaker_delay[1] == 0);
}

static void hud_score_display(void) {
    assert(ki_hud_display_score(0) == 0);
    assert(ki_hud_display_score(999998) == 999998);
    assert(ki_hud_display_score(999999) == 999999);
    assert(ki_hud_display_score(1000000) == 999999);
    assert(ki_hud_display_score(0x7fffffffu) == 999999);
    assert(ki_hud_display_score(0x80000000u) == 0);
    assert(ki_hud_display_score(UINT32_MAX) == 0);
}

static void camera_snap_matches_fight_framing(void) {
    static void (*const reset[])(KiSimulation *) = {
        ki_simulation_canyon_reset,         ki_simulation_coliseum_reset,
        ki_simulation_castle_rooftop_reset, ki_simulation_chicago_rooftop_reset,
        ki_simulation_desert_rooftop_reset, ki_simulation_sky_platform_reset,
    };
    for (unsigned i = 0; i < sizeof reset / sizeof *reset; ++i) {
        KiSimulation scene;
        ki_simulation_reset(&scene);
        reset[i](&scene);
        KiSimulation settled = scene;
        const bool layered = i < 2;
        const int32_t *instant =
            layered ? scene.stage_camera.camera.value : scene.projected_motion.camera.value;
        const int32_t *normal =
            layered ? settled.stage_camera.camera.value : settled.projected_motion.camera.value;
        const int32_t opening_distance = instant[3];
        const int32_t sky_phase = scene.projected_motion.sky_phase;
        const int32_t wobble_phase = scene.projected_motion.wobble_phase;
        for (unsigned frame = 0; frame < 480; ++frame) {
            ki_simulation_camera_tick(&settled);
        }
        ki_simulation_snap_camera(&scene);
        assert(instant[3] < opening_distance / 2 && abs(instant[3] - normal[3]) < 1024);
        assert(scene.projected_motion.sky_phase == sky_phase);
        assert(scene.projected_motion.wobble_phase == wobble_phase);
        assert(scene.tick == 0);
        if (layered) {
            for (unsigned point = 1; point < 45; ++point) {
                assert(scene.stage_points[point][2] > 0);
            }
        }
        for (unsigned p = 0; p < 2; ++p) {
            assert(scene.fighters[p].x_q8 == settled.fighters[p].x_q8);
            assert(fabsf(scene.fighters[p].screen_x - settled.fighters[p].screen_x) < 4.0f);
            assert(fabsf(scene.fighters[p].screen_y - settled.fighters[p].screen_y) < 4.0f);
        }
    }
}

static void planar_corner_reaction(void) {
    for (unsigned projected = 0; projected < 2; ++projected) {
        for (int side = -1; side <= 1; side += 2) {
            KiSimulation sim;
            ki_simulation_reset(&sim);
            const int32_t edge = 300 * 256;
            sim.planar_world = (KiPlanarWorld){.lower_x = -edge,
                                               .upper_x = edge,
                                               .lower_z = -edge,
                                               .upper_z = edge,
                                               .depth_enabled = projected,
                                               .pair_limit_q8 = 256 * 256};
            sim.separation_distance_q8 = 40 * 256;
            KiFighter *attacker = &sim.fighters[0], *victim = &sim.fighters[1];
            attacker->x_q8 = side * (edge - 40 * 256);
            victim->x_q8 = side * (edge + 3 * 256);
            victim->shadow_height_q8 = 50 * 256;
            ki_simulation_world_tick(&sim, 1, 16);
            assert(victim->x_q8 == side * edge && victim->boundary_hold == 21);
            assert(attacker->x_q8 == side * (edge - 43 * 256));

            /* Clipping at the maximum pair span should still stop only the mover. */
            sim.separation_distance_q8 = 256 * 256;
            victim->x_q8 = side * edge;
            attacker->x_q8 = -side * edge;
            ki_simulation_world_tick(&sim, 0, 16);
            assert(attacker->x_q8 == side * (edge - 256 * 256));
            assert(victim->x_q8 == side * edge);
        }
    }
}

/* Walking along a wall must not move an opponent who stands still. */
static void planar_wall_leaves_opponent(void) {
    for (int side = -1; side <= 1; side += 2) {
        KiSimulation sim;
        ki_simulation_reset(&sim);
        const int32_t edge = 264 * 256;
        sim.planar_world = (KiPlanarWorld){.lower_x = -edge,
                                           .upper_x = edge,
                                           .lower_z = -edge,
                                           .upper_z = edge,
                                           .depth_enabled = 1,
                                           .pair_limit_q8 = 2000 * 256};
        sim.separation_distance_q8 = 528 * 256;
        KiFighter *walker = &sim.fighters[0], *idle = &sim.fighters[1];
        walker->x_q8 = side * edge;
        walker->depth_q8 = 100 * 256;
        idle->x_q8 = -side * edge;
        idle->depth_q8 = -190 * 256;
        for (unsigned tick = 0; tick < 120; ++tick) {
            walker->x_q8 += side * 265;
            walker->depth_q8 += 165;
            ki_simulation_world_tick(&sim, 0, 0);
            ki_simulation_world_tick(&sim, 1, 0);
            assert(idle->x_q8 == -side * edge && idle->depth_q8 == -190 * 256);
        }
        assert(walker->x_q8 == side * edge && walker->depth_q8 == 140 * 256);
    }
}

int main(void) {
    input_edges();
    commands();
    result_clock_scoring();
    for (unsigned attacker = 0; attacker < 2; ++attacker) {
        contact(attacker, false);
        contact(attacker, true);
    }
    breaker_delay_lifetime();
    round_transition_preserves_jump();
    downed_priority_checkpoint();
    for (int facing = -1; facing <= 1; facing += 2) {
        assert(ki_push_radius_applies(0x1000000 + facing, 0x1000000, facing));
        assert(!ki_push_radius_applies(0x1000000 - facing, 0x1000000, facing));
        assert(ki_push_radius_applies(0x1000000, 0x1000000, facing) == (facing > 0));
    }
    clock_and_checkpoint();
    hud_score_display();
    camera_snap_matches_fight_framing();
    planar_corner_reaction();
    planar_wall_leaves_opponent();
    puts("PASS core input edges, command gates, hit/block, round clock, checkpoint and score");
}
