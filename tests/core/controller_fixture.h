#ifndef KI_TEST_CONTROLLER_FIXTURE_H
#define KI_TEST_CONTROLLER_FIXTURE_H

#include "core/game/game.h"

typedef struct {
    unsigned fighter, opponent, player;
    int facing;
    int32_t distance_q8;
    bool danger, depleted;
    unsigned opponent_life_q8, initial_resources, initial_last_landed;
    unsigned combo_hits, combo_stun_ticks, combo_flags, combo_initial_held;
} KiControllerFixture;

enum { KI_FIXTURE_COMBO_AIRBORNE = 1, KI_FIXTURE_COMBO_CORNER = 2, KI_FIXTURE_COMBO_HIGH = 4 };

static inline bool ki_controller_fixture_setup(KiGame *game, KiControllerFixture fixture) {
    const unsigned player = fixture.player, victim = 1 - player;
    if (player > 1 || (fixture.facing != -1 && fixture.facing != 1) || fixture.distance_q8 < 0 ||
        fixture.distance_q8 > 255 * 256 || fixture.opponent_life_q8 > 0x7800 ||
        fixture.initial_resources > 5 || fixture.initial_last_landed > UINT8_MAX ||
        fixture.combo_hits > UINT8_MAX || fixture.combo_stun_ticks > 260 ||
        fixture.combo_flags > 7 || fixture.combo_initial_held > 1023 ||
        (fixture.combo_hits &&
         (fixture.opponent != KI_CHARACTER_SABREWULF || !fixture.combo_stun_ticks)) ||
        (!fixture.combo_hits &&
         (fixture.combo_stun_ticks || fixture.combo_flags || fixture.combo_initial_held)) ||
        !ki_game_reset_characters(game, player ? fixture.opponent : fixture.fighter,
                                  player ? fixture.fighter : fixture.opponent)) {
        return false;
    }
    game->simulation.stage = 1;
    game->simulation.fighters[player].x_q8 = 264 * 256 - fixture.facing * fixture.distance_q8 / 2;
    game->simulation.fighters[victim].x_q8 = 264 * 256 + fixture.facing * fixture.distance_q8 / 2;
    game->simulation.fighters[player].facing = fixture.facing;
    game->simulation.fighters[victim].facing = -fixture.facing;
    game->simulation.separation_distance_q8 = fixture.distance_q8;
    game->combat.commands[player].charge_count = fixture.initial_resources;
    game->combat.commands[player].hit_action = fixture.initial_last_landed;
    if (fixture.combo_hits) {
        /* Sabrewulf reaction 0 from the recovered arcade table. Extend the
         * timer in this fixture so the full controller charge can be sampled. */
        game->combat.commands[player].hits = fixture.combo_hits;
        game->previous_held[player] = fixture.combo_initial_held;
        game->combat.players[victim] = (KiCombatState){
            .script = UINT32_C(0x8806b7d4),
            .timer_q8 = fixture.combo_stun_ticks * 256,
            .group = 17,
            .frame = 2,
            .flags = 52,
            .active = 1,
            .reaction = 1,
        };
        KiFighter *target = &game->simulation.fighters[victim];
        target->combat_lock = target->reaction_lock = true;
        target->motion_controls = false;
        target->action_mask = target->command_mask = 0;
        target->action_visual = true;
        target->action_group = 17;
        target->action_frame = 2;
        if (fixture.combo_flags & KI_FIXTURE_COMBO_AIRBORNE) {
            target->airborne = true;
            target->elevation_q8 = target->shadow_height_q8 = 16384;
            if (fixture.combo_flags & KI_FIXTURE_COMBO_HIGH) {
                target->elevation_q8 = target->shadow_height_q8 = 49152;
                target->gravity = 0;
            }
        }
        if (fixture.combo_flags & KI_FIXTURE_COMBO_CORNER) {
            const int corner = fixture.facing == 1 ? -128 : 682 + 128;
            game->simulation.fighters[player].x_q8 = corner * 256;
            target->x_q8 = corner * 256 + fixture.facing * fixture.distance_q8;
            game->simulation.target_x_q8 = game->simulation.camera_x_q8 =
                (corner + fixture.facing * 128) * 256;
        }
    }
    ki_simulation_project(&game->simulation);
    if (fixture.danger || fixture.opponent_life_q8) {
        KiVitalState *life = &game->combat.vitals[victim];
        life->life_q8 = fixture.opponent_life_q8 ? fixture.opponent_life_q8
                        : fixture.depleted       ? 0
                                                 : 0x1000;
        life->second_bar = 1;
        if (fixture.danger && fixture.depleted) {
            game->simulation.fighters[victim].zero_life = true;
        } else if (fixture.danger) {
            life->danger = 1;
            life->danger_ticks = 100;
            game->combat.commands[victim].finish = 1;
        }
        game->hud.players[victim].life_q8 = game->hud.players[victim].display_q8 = life->life_q8;
        game->hud.players[victim].second_bar = 1;
    }
    return true;
}

#endif
