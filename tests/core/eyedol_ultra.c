/* Port-only Ultra. Exercise the controller path through the ordinary hit,
 * projectile, announcer and result clocks, including both facing directions. */
#include "core/combat/commands.h"
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include <assert.h>
#include <stdio.h>
#include "projected_asset.h"

static uint8_t bank[KI_FX_BYTES];

static void check_command(void) {
    uint32_t history[256] = {0};
    for (unsigned i = 0; i < 20; ++i) {
        history[i] = 256;
    }
    history[20] = 512 | 2;
    KiCommandContext c = {
        .history = history,
        .cursor = 21,
        .facing = 1,
        .self = {.character = ki_character_original(KI_CHARACTER_EYEDOL), .hits = 2},
        .opponent = {.character = ki_character_original(KI_CHARACTER_COMBO),
                     .flags = 16,
                     .life_q8 = 0x2000,
                     .second_bar = 1},
        .distance_q8 = 64 * 256,
        .pressed = 2,
        .permission_mask = 63,
        .gate = 2,
    };
    KiCommandResult result = ki_commands_select(&c);
    assert(result.candidate == KI_COMMAND_EYEDOL_ULTRA && result.action == 34);
    c.gate = 3;
    assert(ki_commands_select(&c).action < 0);
    c.gate = 2;
    c.opponent.second_bar = 0;
    assert(ki_commands_select(&c).candidate != KI_COMMAND_EYEDOL_ULTRA);
    c.opponent.second_bar = 1;
    ++c.opponent.life_q8;
    assert(ki_commands_select(&c).candidate != KI_COMMAND_EYEDOL_ULTRA);
    --c.opponent.life_q8;
    c.ultra_mode = 1;
    assert(ki_commands_select(&c).candidate != KI_COMMAND_EYEDOL_ULTRA);
    c.ultra_mode = 0;
    c.self.hits = 1;
    assert(ki_commands_select(&c).candidate != KI_COMMAND_EYEDOL_ULTRA);
    c.self.hits = 3;
    history[20] = 512 | 4;
    c.pressed = 4;
    result = ki_commands_select(&c);
    assert(result.action == 34 && result.candidate != KI_COMMAND_EYEDOL_ULTRA);
    history[20] = 512 | 2;
    c.pressed = 2;
    history[0] = 0;
    assert(ki_commands_select(&c).candidate != KI_COMMAND_EYEDOL_ULTRA);
}

static void sound(void *context, const KiSoundEvent *event) {
    if (event->direct && event->value == 5354) {
        ++*(unsigned *)context;
    }
}

/* Jago vs Eyedol, v1.5d. The CPU's sinking death bypasses the normal landing
 * script but queues the same 21-hit result and Ultra call on the same ticks. */
static void defeat_eyedol(unsigned cpu_mask) {
    KiGame game;
    assert(ki_game_reset_players(&game, KI_CHARACTER_JAGO, KI_CHARACTER_EYEDOL, cpu_mask));
    game.simulation.stage = KI1_STAGE_MOUNTAIN_TEMPLE;
    game.simulation.fighters[0].x_q8 = 242 * 256;
    game.simulation.fighters[1].x_q8 = 286 * 256;
    game.simulation.separation_distance_q8 = 44 * 256;
    ki_simulation_project(&game.simulation);
    KiCombatRuntime *combat = &game.combat;
    combat->vitals[1].second_bar = game.hud.players[1].second_bar = 1;
    combat->vitals[1].life_q8 = game.hud.players[1].life_q8 = game.hud.players[1].display_q8 =
        0x3800;

    static const uint16_t pads[] = {
        [0] = 10, [1] = 8, [2] = 73, [18] = 72, [40] = 10, [41] = 8, [42] = 137};
    unsigned calls = 0;
    for (unsigned tick = 0; tick < 600 && !combat->finishing.result_owner; ++tick) {
        KiTickInput input = {.tick = tick};
        if (tick < sizeof pads / sizeof *pads) {
            input.held[0] = pads[tick];
        }
        assert(ki_game_step_sound(&game, bank, &input, NULL, NULL, NULL, sound, &calls));
        assert(!combat->players[0].error && !combat->players[1].error && !game.effects.errors);
        if (tick + 1 == 298) {
            assert(combat->boss_death_ticks == (cpu_mask ? 2 : 0));
            assert(combat->announcer.count[0] == 21 && combat->announcer.timer[0] == 159);
            assert(!combat->commands[0].hits && combat->commands[0].best_combo == 21);
        }
        assert(calls == (tick + 1 >= 321));
    }
    assert(calls == 1 && combat->finishing.result_owner == 9);
}

static void setup_edge(KiGame *game, unsigned seat, unsigned stage, const char *cache) {
    unsigned p1 = seat ? KI_CHARACTER_FULGORE : KI_CHARACTER_EYEDOL;
    unsigned p2 = seat ? KI_CHARACTER_EYEDOL : KI_CHARACTER_FULGORE;
    int limit;
    switch (stage) {
    case KI1_STAGE_CASTLE_ROOFTOP: {
        static KiProjectedScene6 seed;
        ki_test_castle_rooftop_seed(cache, &seed);
        assert(ki_game_reset_castle_rooftop_players_from(game, p1, p2, 0, NULL));
        assert(ki_game_castle_rooftop_scene_init(game, &seed));
        limit = 560;
        break;
    }
    case KI1_STAGE_CHICAGO_ROOFTOP: {
        static KiProjectedScene7 seed;
        ki_test_chicago_rooftop_seed(cache, &seed);
        assert(ki_game_reset_chicago_rooftop_players_from(game, p1, p2, 0, NULL));
        assert(ki_game_chicago_rooftop_scene_init(game, &seed));
        limit = 512;
        break;
    }
    case KI1_STAGE_DESERT_ROOFTOP: {
        static KiProjectedScene8 seed;
        ki_test_desert_rooftop_seed(cache, &seed);
        assert(ki_game_reset_desert_rooftop_players_from(game, p1, p2, 0, NULL));
        assert(ki_game_desert_rooftop_scene_init(game, &seed));
        limit = 400;
        break;
    }
    case KI1_STAGE_SKY_PLATFORM: {
        static float world[KI_SKY_PLATFORM_POINTS][3];
        static int32_t points[KI_SKY_PLATFORM_POINTS][3];
        ki_test_sky_platform_seed(cache, world, points);
        assert(ki_game_reset_sky_platform_players_from(game, p1, p2, 0, NULL));
        assert(ki_game_sky_platform_scene_init(game, world, points));
        limit = 272;
        break;
    }
    default:
        abort();
    }
    game->simulation.fighters[0].x_q8 = (seat ? -limit : limit - 64) * 256;
    game->simulation.fighters[1].x_q8 = game->simulation.fighters[0].x_q8 + 64 * 256;
    game->simulation.separation_distance_q8 = 64 * 256;
    ki_simulation_project(&game->simulation);
}

static void play(unsigned seat, unsigned rival, uint8_t charge, unsigned stage, const char *cache) {
    KiGame game;
    unsigned victim = 1 - seat;
    if (cache) {
        setup_edge(&game, seat, stage, cache);
    } else {
        assert(ki_game_reset_characters(&game, seat ? rival : KI_CHARACTER_EYEDOL,
                                        seat ? KI_CHARACTER_EYEDOL : rival));
        game.simulation.stage = stage;
        game.simulation.fighters[0].x_q8 = 232 * 256;
        game.simulation.fighters[1].x_q8 = 296 * 256;
    }
    KiCombatRuntime *combat = &game.combat;
    combat->commands[seat].charge_count = charge;
    combat->vitals[victim].second_bar = game.hud.players[victim].second_bar = 1;
    combat->vitals[victim].life_q8 = game.hud.players[victim].life_q8 =
        game.hud.players[victim].display_q8 = 14336;

    unsigned calls = 0, shots = 0;
    int32_t peak_height = 0;
    bool restored = false;
    for (unsigned t = 0; t < 900; ++t) {
        KiTickInput input = {.tick = t};
        /* HK, MP, charge through the auto-double, forward + MP. */
        if (t == 2) {
            input.held[seat] = 512;
        } else if (t == 21) {
            input.held[seat] = 32;
        } else if (t > 21 && t < 52) {
            input.held[seat] = seat ? 2 : 1;
        } else if (t == 52) {
            assert(combat->commands[seat].hits == 4);
            input.held[seat] = (seat ? 1 : 2) | 32;
        }
        unsigned hits = combat->hit_event.serial;
        bool falling = game.simulation.stage_fall_ticks != 0;
        assert(ki_game_step_sound(&game, bank, &input, NULL, NULL, NULL, sound, &calls));
        assert(!combat->players[0].error && !combat->players[1].error && !game.effects.errors);
        if (t == 52) {
            assert(combat->announcer.ultra_mode == 1);
        }
        if (!falling && game.simulation.stage_fall_ticks) {
            assert(combat->finish_committed == 1 && combat->danger_lock == 1);
        }
        if (cache && combat->hit_event.serial < 22) {
            assert(!game.simulation.stage_fall_ticks && !game.simulation.stage_fall_eligible);
        }
        bool shadow = false;
        for (unsigned i = 2; i < 32; ++i) {
            const KiEffect *effect = &game.effects.actors[i];
            shadow |= effect->type == 31 && effect->owner == seat;
        }
        if (!charge) {
            assert(!shadow);
        }
        if (combat->hit_event.serial != hits) {
            assert(combat->hit_event.serial == hits + 1 && combat->hit_event.attacker == seat);
            assert(combat->commands[seat].hits == hits + 1);
            if (hits >= 4) {
                assert(shadow == (charge != 0));
            }
            if (hits >= 11 && hits < 14) {
                assert(combat->hit_event.hit_type == 27);
                assert(combat->last_attack_slot &&
                       combat->attacks[combat->last_attack_slot - 1].owner >= 2);
                ++shots;
            }
            if (hits == 21) {
                assert(combat->hit_event.hit_type == 31);
                assert(game.simulation.fighters[victim].velocity_y_q8 > 0);
            }
        }
        /* The fall camera can rotate the fighters after the final hit. */
        if (combat->hit_event.serial == 22 && !game.simulation.stage_fall_ticks) {
            const KiFighter *launched = &game.simulation.fighters[victim];
            if (launched->shadow_height_q8 > peak_height) {
                peak_height = launched->shadow_height_q8;
            }
            assert(game.simulation.fighters[seat].facing == (seat ? -1 : 1));
        }
        if (!restored && shots == 1) {
            uint8_t data[KI_GAME_STATE_CAPACITY];
            size_t size = ki_game_save(&game, data, sizeof data);
            assert(size && ki_game_load(&game, data, size));
            restored = true;
        }
        if (calls && combat->finishing.result_owner) {
            break;
        }
    }
    assert(restored && shots == 3 && combat->hit_event.serial == 4 + 18);
    if (cache) {
        assert(game.simulation.stage_fall_ticks && game.simulation.stage_fall_player == victim);
    } else {
        /* Thunder's comparable launch peaks around 4,000 units. */
        assert(peak_height > 4500 * 256);
    }
    assert(combat->announcer.ultra_mode == 2 && calls == 1);
    assert(combat->announcer.count[seat] == 22 && combat->commands[seat].best_combo == 22);
    assert(combat->finishing.result_owner == victim + 8);
    assert(!combat->commands[seat].afterimage && combat->commands[seat].charge_count == charge);
}

int main(int argc, char **argv) {
    assert(argc == 6);
    FILE *file = fopen(argv[1], "rb");
    assert(file && fread(bank, 1, sizeof bank, file) == sizeof bank && !fclose(file));
    check_command();
    defeat_eyedol(0);
    defeat_eyedol(2);
    for (unsigned seat = 0; seat < 2; ++seat) {
        for (unsigned rival = 0; rival < KI_CHARACTER_COUNT; ++rival) {
            play(seat, rival, 0, KI1_STAGE_CASTLE_INTERIOR, NULL);
            play(seat, rival, 1, KI1_STAGE_CASTLE_INTERIOR, NULL);
        }
        play(seat, KI_CHARACTER_FULGORE, 0, KI1_STAGE_MOUNTAIN_TEMPLE, NULL);
        for (unsigned stage = KI1_STAGE_CASTLE_ROOFTOP; stage <= KI1_STAGE_SKY_PLATFORM; ++stage) {
            play(seat, KI_CHARACTER_FULGORE, 0, stage, argv[2 + stage - KI1_STAGE_CASTLE_ROOFTOP]);
        }
    }
    puts("EYEDOL_ULTRA_PASS");
}
