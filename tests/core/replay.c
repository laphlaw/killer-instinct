/* Standalone pure-core replay: no platform header, renderer, callbacks or I/O
 * during ticks. Its host owns reading inputs and the immutable effects bank. */
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "projected_asset.h"
static KiProjectedScene8 desert_rooftop_seed;
static KiProjectedScene6 castle_rooftop_seed;
static KiProjectedScene7 chicago_rooftop_seed;
static float sky_platform_world[KI_SKY_PLATFORM_POINTS][3];
static int32_t sky_platform_points[KI_SKY_PLATFORM_POINTS][3];

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof(x));
    assert(n && n == ki_game_save(b, y, sizeof(y)));
    assert(!memcmp(x, y, n));
}

static void spinal_landing_jump(const uint8_t *bank) {
    enum { RIGHT = 2, UP = 4, HEAVY_KICK = 512 };

    KiGame game;
    assert(ki_game_reset_players(&game, KI_CHARACTER_SPINAL, KI_CHARACTER_FULGORE, 0));
    const KiFighter *spinal = &game.simulation.fighters[0];
    unsigned first_hit_life = game.combat.vitals[1].life_q8;
    const unsigned full_life = first_hit_life;

    /* Arcade v1.5d: hold the forward jump through a late HK, land, and kick
     * again seven ticks after reaching the ground. Both kicks connect. */
    for (unsigned tick = 0; tick <= 62; ++tick) {
        KiTickInput input = {.tick = tick, .held = {tick >= 8 ? RIGHT | UP : 0}};
        if (tick == 42 || tick == 58) {
            input.held[0] |= HEAVY_KICK;
        }
        assert(ki_game_step(&game, bank, &input));
        if (tick == 46) {
            first_hit_life = game.combat.vitals[1].life_q8;
            assert(first_hit_life < full_life);
        }
        if (tick == 52) {
            assert(spinal->animation == KI_ANIM_LANDING && !spinal->airborne);
            assert(game.combat.players[0].active && (spinal->action_mask & 64));
        }
        if (tick == 53) {
            assert(spinal->animation == KI_ANIM_JUMP && spinal->velocity_y_q8 == 2688);
        }
        if (tick == 58) {
            assert(game.combat.players[0].action == 36 && game.combat.players[0].air);
            assert(spinal->shadow_height_q8 == 9408);
        }
    }
    assert(game.combat.vitals[1].life_q8 < first_hit_life);
}

static unsigned replay_stage;
static KiLayeredScene replay_scene;

static unsigned read_le32(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

static int16_t read_le16(const uint8_t *p) {
    return (int16_t)(p[0] | (unsigned)p[1] << 8);
}

static bool reset_players(KiGame *g, unsigned p1, unsigned p2, unsigned cpu_mask) {
    bool ok = replay_stage == KI1_STAGE_CASTLE_ROOFTOP
                  ? ki_game_reset_castle_rooftop_players_from(g, p1, p2, cpu_mask, NULL)
              : replay_stage == KI1_STAGE_CHICAGO_ROOFTOP
                  ? ki_game_reset_chicago_rooftop_players_from(g, p1, p2, cpu_mask, NULL)
              : replay_stage == KI1_STAGE_DESERT_ROOFTOP
                  ? ki_game_reset_desert_rooftop_players_from(g, p1, p2, cpu_mask, NULL)
              : replay_stage == KI1_STAGE_SKY_PLATFORM
                  ? ki_game_reset_sky_platform_players(g, p1, p2, cpu_mask)
              : replay_stage == KI1_STAGE_CANYON ? ki_game_reset_canyon_players(g, p1, p2, cpu_mask)
              : replay_stage == KI1_STAGE_COLISEUM
                  ? ki_game_reset_coliseum_players(g, p1, p2, cpu_mask)
                  : ki_game_reset_players(g, p1, p2, cpu_mask);
    if (ok && replay_stage == KI1_STAGE_CASTLE_ROOFTOP) {
        assert(ki_game_castle_rooftop_scene_init(g, &castle_rooftop_seed));
    }
    if (ok && replay_stage == KI1_STAGE_CHICAGO_ROOFTOP) {
        assert(ki_game_chicago_rooftop_scene_init(g, &chicago_rooftop_seed));
    }
    if (ok && replay_stage == KI1_STAGE_DESERT_ROOFTOP) {
        assert(ki_game_desert_rooftop_scene_init(g, &desert_rooftop_seed));
    }
    if (ok && replay_stage == KI1_STAGE_SKY_PLATFORM) {
        assert(ki_game_sky_platform_scene_init(g, sky_platform_world, sky_platform_points));
    }
    if (ok && (replay_stage == KI1_STAGE_CANYON || replay_stage == KI1_STAGE_COLISEUM)) {
        assert(g->simulation.stage == replay_stage);
        if (replay_scene.initialized) {
            g->layered_scene = replay_scene;
            g->layered_scene.view.origin_x = g->simulation.stage_points[0][0] >> 16;
        }
        for (unsigned p = 0; p < 2; ++p) {
            if (replay_stage == KI1_STAGE_COLISEUM) {
                assert(g->simulation.fighters[p].ground_q8 == 1);
            } else {
                assert(g->simulation.fighters[p].elevation_q8 ==
                       ki_simulation_ground(&g->simulation, p));
            }
            if (g->simulation.fighters[p].character == KI_CHARACTER_SABREWULF) {
                unsigned count = 0;
                for (unsigned i = 2; i < 32; ++i) {
                    const KiEffect *e = &g->effects.actors[i];
                    if (e->type == 18 && e->owner == p && e->kind == 20) {
                        ++count;
                    }
                }
                assert(count == 3 && g->combat.commands[p].orbit_count == 3);
            }
        }
    }
    return ok;
}

int main(int argc, char **argv) {
    bool compare_core_state = argc == 11 && !strcmp(argv[10], "--core-state-trace");
    if (compare_core_state) {
        --argc;
    }
    assert(argc >= 3 && argc <= 10);
    replay_stage = argc >= 9 ? atoi(argv[8]) : 0;
    assert(replay_stage == KI1_STAGE_BOXING_GYM || replay_stage == KI1_STAGE_CANYON ||
           replay_stage == KI1_STAGE_COLISEUM || replay_stage == KI1_STAGE_SKY_PLATFORM ||
           replay_stage == KI1_STAGE_DESERT_ROOFTOP || replay_stage == KI1_STAGE_CHICAGO_ROOFTOP ||
           replay_stage == KI1_STAGE_CASTLE_ROOFTOP);
    unsigned p1 = argc >= 6 ? atoi(argv[4]) : 0, p2 = argc >= 6 ? atoi(argv[5]) : 1;
    unsigned cpu_mask = argc >= 8 ? atoi(argv[7]) : 0;
    FILE *choice_file = argc >= 4 && strcmp(argv[3], "-") ? fopen(argv[3], "r") : NULL;
    if (argc >= 4 && strcmp(argv[3], "-")) {
        assert(choice_file);
    }
    FILE *fp = fopen(argv[1], "rb");
    assert(fp);
    if (replay_stage == KI1_STAGE_CASTLE_ROOFTOP) {
        assert(argc == 10);
        ki_test_castle_rooftop_seed(argv[9], &castle_rooftop_seed);
    } else if (replay_stage == KI1_STAGE_CHICAGO_ROOFTOP) {
        assert(argc == 10);
        ki_test_chicago_rooftop_seed(argv[9], &chicago_rooftop_seed);
    } else if (replay_stage == KI1_STAGE_DESERT_ROOFTOP) {
        assert(argc == 10);
        ki_test_desert_rooftop_seed(argv[9], &desert_rooftop_seed);
    } else if (replay_stage == KI1_STAGE_SKY_PLATFORM) {
        assert(argc == 10);
        ki_test_sky_platform_seed(argv[9], sky_platform_world, sky_platform_points);
    } else if (argc == 10) {
        assert(replay_stage == KI1_STAGE_CANYON || replay_stage == KI1_STAGE_COLISEUM);
        FILE *scene_file = fopen(argv[9], "rb");
        assert(scene_file);
        uint8_t data[336];
        assert(fread(data, 1, sizeof(data), scene_file) == sizeof(data));
        fclose(scene_file);
        assert(!memcmp(data, "KILS", 4) && read_le32(data + 4) == 1 &&
               read_le32(data + 12) == replay_stage &&
               read_le32(data + 16) == (unsigned)(replay_stage == KI1_STAGE_COLISEUM));
        KiLayeredObject objects[4];
        KiLayeredCloud clouds[6];
        for (unsigned i = 0; i < 4; ++i) {
            const uint8_t *p = data + 164 + i * 20;
            objects[i] = (KiLayeredObject){(int32_t)read_le32(p), (int32_t)read_le32(p + 4),
                                           (int32_t)read_le32(p + 8), (int32_t)read_le32(p + 12),
                                           (int32_t)read_le32(p + 16)};
        }
        for (unsigned i = 0; i < 6; ++i) {
            const uint8_t *p = data + 244 + i * 14;
            clouds[i] = (KiLayeredCloud){read_le16(p),     read_le16(p + 2), read_le16(p + 4),
                                         read_le16(p + 6), read_le16(p + 8), read_le16(p + 10),
                                         read_le16(p + 12)};
        }
        ki_layered_scene_boot(&replay_scene, objects, clouds, read_le16(data + 86),
                              read_le16(data + 88));
    }
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank && fread(bank, 1, KI_FX_BYTES, fp) == KI_FX_BYTES);
    fclose(fp);
    spinal_landing_jump(bank);
    fp = fopen(argv[2], "r");
    assert(fp);
    KiGame uninterrupted, resumed, other;
    assert(reset_players(&uninterrupted, p1, p2, cpu_mask));
    assert(reset_players(&resumed, p1, p2, cpu_mask));
    ki_game_reset(&other);
    /* A released attack/jump tap survives a checkpoint; the following tick must
     * not replay that edge during catch-up. Compare with the existing tick API. */
    KiTickInput tap = {.tick = 0, .pressed = {16, 4}};
    KiInput direct[2] = {{.pressed_attacks = 1}, {.pressed_up = true}};
    assert(ki_game_step(&uninterrupted, bank, &tap));
    ki_game_tick(&resumed, bank, direct);
    same(&uninterrupted, &resumed);
    uint8_t tap_data[KI_GAME_STATE_CAPACITY];
    size_t tap_size = ki_game_save(&uninterrupted, tap_data, sizeof(tap_data));
    assert(ki_game_load(&uninterrupted, tap_data, tap_size));
    tap = (KiTickInput){.tick = 1};
    assert(ki_game_step(&uninterrupted, bank, &tap));
    memset(direct, 0, sizeof(direct));
    ki_game_tick(&resumed, bank, direct);
    same(&uninterrupted, &resumed);
    assert(reset_players(&uninterrupted, p1, p2, cpu_mask));
    assert(reset_players(&resumed, p1, p2, cpu_mask));
    /* Reject invalid roster identifiers transactionally at both API boundaries. */
    uint32_t reset_hash = ki_game_hash(&resumed);
    assert(resumed.combat.cpu_mask == cpu_mask);
    assert(!reset_players(&resumed, p1, p2, 4));
    assert(reset_hash == ki_game_hash(&resumed));
    for (unsigned mask = 0; mask < 4; ++mask) {
        KiGame owned;
        assert(reset_players(&owned, p1, p2, mask));
        assert(owned.combat.cpu_mask == mask);
        uint8_t data[KI_GAME_STATE_CAPACITY];
        size_t n = ki_game_save(&owned, data, sizeof(data));
        KiGame restored;
        assert(ki_game_load(&restored, data, n));
        assert(restored.combat.cpu_mask == mask);
        same(&owned, &restored);
        /* All50 ground nodes are state, including anchors outside the42-node
         * physics footprint. Compare the decoded values independently of the codec
         * hash so an omitted field cannot disappear from both sides of same(). */
        KiGame ground_owned = owned, ground_restored;
        for (unsigned i = 0; i < 50; ++i) {
            for (unsigned j = 0; j < 12; ++j) {
                ground_owned.simulation.stage_mesh.node[i][j] = (float)(i * 12 + j + 1) / 1024.0f;
            }
        }
        size_t ground_size = ki_game_save(&ground_owned, data, sizeof(data));
        assert(ground_size && ki_game_load(&ground_restored, data, ground_size));
        assert(!memcmp(ground_owned.simulation.stage_mesh.node,
                       ground_restored.simulation.stage_mesh.node,
                       sizeof(ground_owned.simulation.stage_mesh.node)));
        /* The scene's unused vertices and persistent actor phases must survive
         * independently of codec hashes, even while another stage is active. */
        KiGame scene_owned = owned, scene_restored;
        assert(!ki_game_canyon_scene_init(&scene_owned, bank, KI_FX_BYTES - 1));
        same(&scene_owned, &owned);
        assert(ki_game_canyon_scene_init(&scene_owned, bank, KI_FX_BYTES));
        scene_owned.canyon_scene.range = .75f;
        scene_owned.canyon_scene.inside_y = 3.5f;
        scene_owned.canyon_scene.inside_y_q16 = 229376;
        for (unsigned i = 0; i < 4; ++i) {
            int32_t *q = scene_owned.canyon_scene.geometry.actor[i].value;
            for (unsigned j = 0; j < 18; ++j) {
                q[j] = (int32_t)(i * 18 + j + 1);
            }
            q[KI_CG_POINT] = (int32_t)i * 2;
            q[KI_CG_FLIGHT] = 1;
            q[KI_CG_FLAP] = (int32_t)i + 1;
            q[KI_CG_SCALE_SHIFT] = 1;
        }
        for (unsigned i = 0; i < 20; ++i) {
            for (unsigned j = 0; j < 3; ++j) {
                scene_owned.canyon_scene.geometry.world[i][j] = (float)(i * 3 + j + 1) / 32.0f;
                scene_owned.canyon_scene.geometry.projected[i][j] = (int32_t)(i * 3 + j + 7) * 123;
            }
        }
        scene_owned.canyon_scene.geometry.frame_bias = -10;
        scene_owned.canyon_scene.geometry.flat_height = 1;
        scene_owned.canyon_scene.reset_counters[0] = 19;
        scene_owned.canyon_scene.reset_counters[1] = 23;
        size_t scene_size = ki_game_save(&scene_owned, data, sizeof(data));
        assert(scene_size && ki_game_load(&scene_restored, data, scene_size));
        assert(!memcmp(&scene_owned.canyon_scene, &scene_restored.canyon_scene,
                       sizeof(KiCanyonScene)));
        KiGame scene_bad = scene_owned;
        scene_bad.canyon_scene.geometry.actor[0].value[KI_CG_POINT] = 2;
        size_t scene_bad_size = ki_game_save(&scene_bad, data, sizeof(data));
        uint32_t scene_hash = ki_game_hash(&scene_restored);
        assert(!ki_game_load(&scene_restored, data, scene_bad_size));
        assert(scene_hash == ki_game_hash(&scene_restored));
        KiGame bad = owned;
        bad.combat.cpu_mask = 4;
        size_t invalid = ki_game_save(&bad, data, sizeof(data));
        uint32_t hash = ki_game_hash(&restored);
        assert(!ki_game_load(&restored, data, invalid));
        assert(hash == ki_game_hash(&restored));
        assert(ki_game_reset_characters(&owned, p1, p2));
        assert(!owned.combat.cpu_mask);
    }
    assert(!ki_game_reset_characters(&resumed, 0, KI_CHARACTER_COUNT));
    assert(reset_hash == ki_game_hash(&resumed));
    KiGame invalid = resumed;
    invalid.simulation.fighters[1].character = KI_CHARACTER_COUNT;
    uint8_t invalid_data[KI_GAME_STATE_CAPACITY];
    size_t invalid_size = ki_game_save(&invalid, invalid_data, sizeof(invalid_data));
    assert(!ki_game_load(&resumed, invalid_data, invalid_size));
    assert(reset_hash == ki_game_hash(&resumed));
    /* Optional canonical initial state reuses the existing controlled-health
     * fixture; this is never an original actor/motion/RNG state import. */
    if (argc >= 7 && strcmp(argv[6], "-")) {
        FILE *seed = fopen(argv[6], "rb");
        assert(seed);
        uint8_t data[KI_GAME_STATE_CAPACITY];
        size_t n = fread(data, 1, sizeof(data), seed);
        assert(feof(seed));
        fclose(seed);
        assert(ki_game_load(&uninterrupted, data, n));
        assert(ki_game_load(&resumed, data, n));
    }
    unsigned covered = 0, checkpoints = 0, h0, h1;
    while (fscanf(fp, "%u %u", &h0, &h1) == 2) {
        KiTickInput in = {.tick = uninterrupted.simulation.tick, .held = {h0, h1}};
        int choices[2] = {-1, -1};
        if (choice_file) {
            assert(fscanf(choice_file, "%d %d", &choices[0], &choices[1]) == 2);
        }
        assert(ki_game_step_idle_choices(&uninterrupted, bank, &in, choices));
        /* Different unrelated matches run in between; no shared mutable match state. */
        KiTickInput noise = {.tick = other.simulation.tick,
                             .held = {in.tick % 2 ? 18 : 0, in.tick % 3 ? 33 : 0}};
        assert(ki_game_step(&other, bank, &noise));
        assert(ki_game_step_idle_choices(&resumed, bank, &in, choices));
        same(&uninterrupted, &resumed);
        unsigned branches = 0;
        for (unsigned p = 0; p < 2; ++p) {
            if (resumed.combat.announcer.timer[p]) {
                branches |= 2097152;
            }
            if (resumed.combat.announcer.suppression) {
                branches |= 4194304;
            }
            if (resumed.combat.players[p].active) {
                branches |= 1;
            }
            if (resumed.effects.status[p].ticks) {
                branches |= 65536;
            }
            if (resumed.combat.players[p].reaction) {
                branches |= 2;
            }
            if (resumed.combat.commands[p].invulnerability) {
                branches |= 8388608;
            }
            if (resumed.combat.breaker_notice || resumed.combat.breaker_force) {
                branches |= 16777216;
            }
            if (resumed.combat.commands[p].afterimage) {
                branches |= 1048576;
            }
            if (resumed.combat.guards[p].active) {
                branches |= 256;
            }
            if (resumed.combat.guards[p].block_script) {
                branches |= 512;
            }
            if (resumed.combat.cancels[p].pressed) {
                branches |= 2048;
            }
            if (resumed.combat.cancels[p].mask) {
                branches |= 4096;
            }
            if (resumed.combat.cancels[p].mask & resumed.combat.cancels[p].pressed) {
                branches |= 8192;
            }
            if (resumed.simulation.fighters[p].airborne) {
                branches |= 4;
            }
            if (resumed.combat.vitals[p].danger_ticks) {
                branches |= 8;
            }
            if (resumed.combat.vitals[p].defeated) {
                branches |= 16;
            }
        }
        for (unsigned i = 0; i < KI_PARTICLES; ++i) {
            if (resumed.effects.particles[i].type) {
                branches |= 262144;
                if (resumed.effects.particles[i].life < 16) {
                    branches |= 524288;
                }
            }
        }
        if (resumed.effects.active) {
            branches |= 32;
        }
        for (unsigned i = 2; i < 32; ++i) {
            const KiEffect *e = &resumed.effects.actors[i];
            if (e->type == 26) {
                branches |= 131072;
            }
            if (e->type == 18) {
                branches |= 16384;
                if (e->kind == 21) {
                    branches |= 268435456;
                }
                if (e->kind == 22) {
                    branches |= 536870912;
                }
                if (e->return_ticks) {
                    branches |= 1073741824;
                }
                if (e->flags & 64) {
                    branches |= 32768;
                }
            }
        }
        if (resumed.combat.round_ticks) {
            branches |= 64;
        }
        if (resumed.combat.freeze_ticks) {
            branches |= 128;
        }
        if (resumed.combat.finish_committed) {
            branches |= 1024;
        }
        if (resumed.combat.finishing.scene.phase) {
            branches |= 33554432;
        }
        if (resumed.combat.finishing.scene.phase > 4) {
            branches |= 67108864;
        }
        if (resumed.combat.finishing.flash_draw) {
            branches |= 134217728;
        }
        const KiProjectedFallScene *fall = &resumed.simulation.stage_fall_scene;
        bool fall_boundary =
            resumed.simulation.stage_fall_ticks == 1 ||
            (fall->disabled && (fall->scroll == -1170 || fall->scroll == 0 || fall->phase == 1 ||
                                resumed.simulation.stage_fall_draw_ticks == 48));
        bool morph_boundary = false;
        for (unsigned p = 0; p < 2; ++p) {
            if (resumed.combat.commands[p].morph_character ||
                resumed.simulation.body_push_disabled) {
                morph_boundary = true;
            }
        }
        if ((branches & ~covered) || in.tick % 257 == 0 || fall_boundary || morph_boundary) {
            uint8_t data[KI_GAME_STATE_CAPACITY];
            size_t n = ki_game_save(&resumed, data, sizeof(data));
            assert(n);
            KiGame decoded;
            memset(&decoded, 0xa5, sizeof(decoded));
            assert(ki_game_load(&decoded, data, n));
            same(&resumed, &decoded);
            /* Rejection must not partly overwrite a running match. */
            uint32_t before = ki_game_hash(&decoded);
            data[n - 1] ^= 1;
            assert(!ki_game_load(&decoded, data, n));
            assert(before == ki_game_hash(&decoded));
            data[n - 1] ^= 1;
            assert(!ki_game_load(&decoded, data, n - 1));
            assert(before == ki_game_hash(&decoded));
            data[4] ^= 1;
            assert(!ki_game_load(&decoded, data, n));
            assert(before == ki_game_hash(&decoded));
            data[4] ^= 1;
            uint8_t version = data[4];
            data[4] = 25;
            assert(!ki_game_load(&decoded, data, n));
            assert(before == ki_game_hash(&decoded));
            data[4] = 26;
            assert(!ki_game_load(&decoded, data, n));
            assert(before == ki_game_hash(&decoded));
            data[4] = 27;
            assert(!ki_game_load(&decoded, data, n));
            assert(before == ki_game_hash(&decoded));
            data[4] = 28;
            assert(!ki_game_load(&decoded, data, n));
            assert(before == ki_game_hash(&decoded));
            data[4] = 29;
            assert(!ki_game_load(&decoded, data, n));
            assert(before == ki_game_hash(&decoded));
            data[4] = 30;
            assert(!ki_game_load(&decoded, data, n));
            assert(before == ki_game_hash(&decoded));
            for (unsigned old_version = 31; old_version < version; ++old_version) {
                data[4] = old_version;
                assert(!ki_game_load(&decoded, data, n));
                assert(before == ki_game_hash(&decoded));
            }
            data[4] = version;
            uint8_t short_buffer[4] = {1, 2, 3, 4};
            assert(!ki_game_save(&decoded, short_buffer, 4));
            assert(short_buffer[0] == 1 && short_buffer[3] == 4);
            KiTickInput bad = {.tick = decoded.simulation.tick + 1};
            assert(!ki_game_step(&decoded, bank, &bad));
            assert(before == ki_game_hash(&decoded));
            bad.tick = decoded.simulation.tick;
            bad.held[1] = 1024;
            assert(!ki_game_step(&decoded, bank, &bad));
            assert(before == ki_game_hash(&decoded));
            int invalid_choices[2] = {0, 4};
            bad = (KiTickInput){.tick = decoded.simulation.tick};
            assert(!ki_game_step_idle_choices(&decoded, bank, &bad, invalid_choices));
            assert(before == ki_game_hash(&decoded));
            if (fall_boundary) {
                KiGame invalid = decoded;
                invalid.simulation.stage_fall_scene.phase = 6;
                size_t invalid_n = ki_game_save(&invalid, data, sizeof data);
                assert(invalid_n == n);
                assert(!ki_game_load(&decoded, data, n));
                assert(before == ki_game_hash(&decoded));
                invalid = decoded;
                invalid.simulation.stage_fall_scene.draw_overlay_frame = 31;
                assert(ki_game_save(&invalid, data, sizeof data) == n);
                assert(!ki_game_load(&decoded, data, n));
                assert(before == ki_game_hash(&decoded));
                invalid = decoded;
                invalid.simulation.stage_fall_scene.scroll = 241;
                assert(ki_game_save(&invalid, data, sizeof data) == n);
                assert(!ki_game_load(&decoded, data, n));
                assert(before == ki_game_hash(&decoded));
            }
            if (morph_boundary) {
                for (unsigned p = 0; p < 2; ++p) {
                    KiGame invalid = decoded;
                    invalid.combat.commands[p].body_palette = 127;
                    assert(ki_game_save(&invalid, data, sizeof data) == n);
                    assert(!ki_game_load(&decoded, data, n));
                    assert(before == ki_game_hash(&decoded));
                    if (decoded.combat.commands[p].morph_character) {
                        invalid = decoded;
                        invalid.combat.commands[p].morph_character = 6;
                        assert(ki_game_save(&invalid, data, sizeof data) == n);
                        assert(!ki_game_load(&decoded, data, n));
                        assert(before == ki_game_hash(&decoded));
                        invalid = decoded;
                        invalid.combat.commands[p].queued_action = 255;
                        assert(ki_game_save(&invalid, data, sizeof data) == n);
                        assert(!ki_game_load(&decoded, data, n));
                        assert(before == ki_game_hash(&decoded));
                    }
                }
            }
            resumed = decoded;
            covered |= branches;
            ++checkpoints;
        }
        assert(!resumed.combat.players[0].error && !resumed.combat.players[1].error &&
               !resumed.effects.errors);
        uint32_t hash = compare_core_state ? ki_game_hash_without_chicago_rooftop_feedback(&resumed)
                                           : ki_game_hash(&resumed);
        printf("%u,%08x\n", resumed.simulation.tick, hash);
    }
    fclose(fp);
    if (choice_file) {
        fclose(choice_file);
    }
    free(bank);
    fprintf(stderr, "CORE_RESULT ticks=%u checkpoints=%u branches=%u state_bytes=%zu\n",
            resumed.simulation.tick, checkpoints, covered, ki_game_save(&resumed, NULL, 0));
}
