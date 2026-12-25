/* Linked only when building a release with Ares replay fixtures. */
#include "tests/core/controller_fixture.h"

enum { FINISHER_REPLAY_SHARDS = 8 };

static bool finisher_replay_active;
static uint32_t finisher_pose_seen[2][25][8];
static unsigned finisher_replay_case;

void ki_n64_finisher_replay_pose(unsigned seat, unsigned character, unsigned index, unsigned frame,
                                 const uint8_t *pose, unsigned bytes) {
    if (!finisher_replay_active) {
        return;
    }
    assertf(seat < 2 && index < 25 && frame < 256, "Invalid replay pose");
    uint32_t *seen = &finisher_pose_seen[seat][index][frame / 32];
    const uint32_t bit = UINT32_C(1) << (frame % 32);
    if (*seen & bit) {
        return;
    }
    *seen |= bit;
    uint32_t hash = UINT32_C(2166136261);
    for (unsigned i = 0; i < bytes; ++i) {
        hash = (hash ^ pose[i]) * UINT32_C(16777619);
    }
    debugf("FINISHER_POSE case=%u seat=%u character=%u index=%u frame=%u bytes=%u fnv=%lu\n",
           finisher_replay_case, seat, character, index, frame, bytes, (unsigned long)hash);
}

typedef struct {
    uint16_t fighter, opponent, distance, danger, depleted, life, action, trigger, ticks, arena,
        winner;
} KiReleaseFinisherCase;

_Static_assert(sizeof(KiReleaseFinisherCase) == 22, "Unexpected finisher fixture layout");

static void replay_release_finishers(KiN64ArenaRenderer *stage, unsigned shard) {
    FILE *file = ki_n64_asset_fopen("/finisher-replays.bin");
    assertf(file, "No release finisher fixtures");
    uint32_t header[2];
    assertf(fread(header, sizeof header, 1, file) == 1 && header[0] == UINT32_C(0x4b524632) &&
                header[1] && header[1] <= 4096,
            "Invalid release finisher fixtures");

    ki_n64_arena_close(stage);
    int selection_bytes = 0;
    assertf(ki_n64_asset_load_into("/selection-ui.bin", frontend.bank, frontend.bank_bytes,
                                   &selection_bytes) &&
                selection_bytes >= (int)(32 + sizeof frontend.source_palettes),
            "Cannot load replay palettes");
    memcpy(frontend.source_palettes, (uint8_t *)frontend.bank + 32,
           sizeof frontend.source_palettes);
    ki_fighters_source_palettes(frontend.source_palettes, 67);

    finisher_replay_active = true;
    unsigned loaded = UINT16_MAX, tested = 0;
    debugf("FINISHER_START shard=%u cases=%lu\n", shard, (unsigned long)header[1]);
    for (unsigned i = 0; i < header[1]; ++i) {
        KiReleaseFinisherCase scenario;
        uint16_t controls[257][2];
        assertf(fread(&scenario, sizeof scenario, 1, file) == 1 && scenario.trigger &&
                    scenario.trigger <= 257 && scenario.trigger <= scenario.ticks &&
                    fread(controls, sizeof controls[0], scenario.trigger, file) == scenario.trigger,
                "Invalid release finisher case");
        if (i % FINISHER_REPLAY_SHARDS != shard) {
            continue;
        }

        if (loaded != scenario.arena) {
            if (loaded != UINT16_MAX) {
                ki_n64_arena_close(stage);
            }
            load_reserved_stage(stage, scenario.arena);
            loaded = scenario.arena;
        }
        assertf(ki_controller_fixture_setup(&game,
                                            (KiControllerFixture){
                                                .fighter = scenario.fighter,
                                                .opponent = scenario.opponent,
                                                .facing = 1,
                                                .distance_q8 = scenario.distance,
                                                .danger = scenario.danger,
                                                .depleted = scenario.depleted,
                                                .opponent_life_q8 = scenario.life,
                                            }),
                "Invalid release finisher setup");
        if (game.simulation.stage != loaded) {
            game.simulation.stage = loaded;
            ki_simulation_project(&game.simulation);
        }

        finisher_replay_case = i;
        memset(finisher_pose_seen, 0, sizeof finisher_pose_seen);
        unsigned entered = 0, exited = 0, handoff = 0, type = 0, ultra = 0, drop = 0, clean = 0;
        unsigned winner_frames = 0, last_winner_frame = 0;
        unsigned defeated = 0, rendered = 0;
        surface_t *screen = display_get();
        for (unsigned tick = 1; tick <= scenario.ticks; ++tick) {
            KiTickInput input = {.tick = game.simulation.tick};
            if (tick <= scenario.trigger) {
                input.held[0] = controls[tick - 1][0];
                input.held[1] = controls[tick - 1][1];
            }
            if (!ki_game_step(&game, ki_hit_effects_bank(), &input) ||
                game.combat.players[0].error || game.combat.players[1].error ||
                game.effects.errors) {
                debugf("FINISHER_ERROR case=%u tick=%u p1=%u p2=%u effects=%u\n", i, tick,
                       game.combat.players[0].error, game.combat.players[1].error,
                       game.effects.errors);
                break;
            }
            ++clean;
            const KiCombatState *player = &game.combat.players[0];
            if (tick == scenario.trigger) {
                entered = player->action == scenario.action;
            }
            if (tick > scenario.trigger && (player->action != scenario.action || !player->active)) {
                exited = 1;
            }
            if (game.combat.finishing.result_owner == 9) {
                handoff = 1;
            }
            if (game.combat.finishing.type) {
                type = game.combat.finishing.type;
            }
            if (game.combat.announcer.ultra_mode > ultra) {
                ultra = game.combat.announcer.ultra_mode;
            }
            drop |= game.combat.finishing.scene.phase != 0;
            defeated |= game.combat.vitals[1].defeated != 0;
            if (handoff && player->active && player->action == scenario.winner && player->frame &&
                player->frame != last_winner_frame) {
                ++winner_frames;
                last_winner_frame = player->frame;
            }

            /* Render the trigger, the cinematic and result, including their scrolling arena. */
            if (tick == scenario.trigger || (tick > scenario.trigger && tick % 4 == 0 &&
                                             (!exited || !handoff || winner_frames < 3))) {
                assert(records_scene(screen, &game, stage));
                ++rendered;
            }
        }
        flat_display_submit(screen);
        debugf("FINISHER_RESULT case=%u fighter=%u opponent=%u action=%u arena=%u "
               "entered=%u exited=%u handoff=%u type=%u ultra=%u drop=%u ticks=%u "
               "defeated=%u winner_frames=%u rendered=%u\n",
               i, scenario.fighter, scenario.opponent, scenario.action, loaded, entered, exited,
               handoff, type, ultra, drop, clean, defeated, winner_frames, rendered);
        ++tested;
    }
    fclose(file);
    debugf("FINISHER_COMPLETE shard=%u tested=%u\n", shard, tested);
    for (;;) {
        wait_ms(100);
    }
}

static void arm_release_finisher_replay(KiN64ArenaRenderer *stage) {
    /* The three-button reset-time chord is polled only after ISViewer responds. */
    debugf("FINISHER_ARM shards=%u\n", FINISHER_REPLAY_SHARDS);
    const uint64_t deadline = get_ticks() + TIMER_TICKS_LL(1500000);
    do {
        joypad_poll();
        joypad_buttons_t held = joypad_get_buttons_held(JOYPAD_PORT_1);
        if (held.start && held.l && held.z) {
            unsigned shard = (held.c_left ? 1 : 0) | (held.c_down ? 2 : 0) | (held.c_right ? 4 : 0);
            replay_release_finishers(stage, shard);
        }
        wait_ms(10);
    } while (get_ticks() < deadline);
}
