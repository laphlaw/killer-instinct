/* Enhanced feature regression. Conditioned final-bar health; the production
 * combat VM, not the test, publishes defeat and the resting body pose. */
#include "platform/desktop/game/endurance.h"
#include "platform/desktop/game/stage.h"
#include "ki_platform.h"
#include "core/render/fighters.h"
#include "core/effects/hit_effects.h"
#include "core/stages.h"
#include "runtime/selection.h"
#include "runtime/arcade_ai.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static KiGame game, before;
static KiSession session;
static KiEndurance endurance;
static KiArcadeAi original;
static FILE *ai_trace;
static unsigned char hud74[256];
static const char *output_root;
static unsigned home_character, home_arena, home_bout;
static KiFighterVisual original_resting_pose;

static bool read_hud(void *context, uint32_t address, uint64_t *value) {
    (void)context;
    if (address < 0x88094b00u || address > 0x88094bf8u || (address & 7u)) {
        return false;
    }
    *value = 0;
    for (unsigned i = 0; i < 8; ++i) {
        *value |= (uint64_t)hud74[((address - 0x88094b00u) + i) ^ 1u] << (8 * i);
    }
    return true;
}

static void setup(const uint8_t *bank, bool mirror) {
    ki_session_init(&session, KI_CHARACTER_JAGO, home_character);
    session.phase = KI_SESSION_FIGHT;
    session.bout = home_bout;
    session.arena = home_arena;
    session.opponents[home_bout] = home_character;
    ki_stage_reset(&game, KI_CHARACTER_JAGO, home_character, 2, bank);
    if (mirror) {
        game.simulation.fighters[0].x_q8 = 24576;
        game.simulation.fighters[1].x_q8 = -24576;
        ki_simulation_project(&game.simulation);
    }
    ki_endurance_reset(&endurance);
    ki_arcade_ai_new_run(&original, ai_trace);
    KiArcadeAiBout initial = {.human_character = KI_CHARACTER_JAGO,
                              .cpu_character = home_character,
                              .stage = home_arena,
                              .difficulty = {.effective_level = 50}};
    assert(ki_arcade_ai_begin_bout(&original, &game, &initial, read_hud, NULL));
    /* Real sessions advance through READY before a lethal fight contact. */
    for (unsigned tick = 0; tick < KI_SESSION_READY_TICKS; ++tick) {
        KiTickInput input = {.tick = game.simulation.tick};
        assert(ki_game_step(&game, bank, &input));
    }
    game.combat.vitals[0].life_q8 = 0x2345;
    game.combat.vitals[0].second_bar = 1;
    game.combat.vitals[0].score = 12345;
    game.hud.players[0].life_q8 = game.hud.players[0].display_q8 = 0x2345;
    game.hud.players[0].second_bar = 1;
    game.combat.vitals[1].second_bar = 1;
    game.combat.vitals[1].life_q8 = 0;
    game.combat.vitals[1].danger = 0;
    before = game;
    /* Retained ordinary KO reference: force past recoverable danger only in
     * this comparison copy, and let the production VM find the resting pose. */
    game.combat.vitals[1].danger = 1;
    for (unsigned tick = 0; tick < 600 && !game.combat.vitals[1].defeated; ++tick) {
        KiTickInput input = {.tick = game.simulation.tick};
        assert(ki_game_step(&game, bank, &input));
    }
    assert(game.combat.vitals[1].defeated);
    assert(!game.simulation.fighters[1].airborne);
    original_resting_pose = ki_game_visual(&game, 1);
    game = before;
}

static void regular_session_load(const uint8_t *bank) {
    unsigned zero[2] = {0}, output[2];
    const char *wanted = home_arena == KI1_STAGE_CASTLE_ROOFTOP ? "stage6" : "catwalk";
    bool found = false;
    for (unsigned seed = 1; seed <= 128 && !found; ++seed) {
        ki_session_init_arcade(&session, KI_CHARACTER_JAGO);
        ki_session_set_enhanced(&session, true);
        session.stage_rng = seed;
        assert(ki_session_debug_jump_ladder(&session, home_bout));
        assert(ki_session_step(&session, &game, zero, zero, false, false, output));
        found = session.arena_key && !strcmp(session.arena_key, wanted);
    }
    assert(found && session.reset_match && session.phase == KI_SESSION_READY);
    ki_stage_reset(&game, session.characters[0], session.characters[1], 2, bank);
    ki_endurance_reset(&endurance);
    for (unsigned t = 0; t < KI_SESSION_READY_TICKS; ++t) {
        assert(ki_session_step(&session, &game, zero, zero, false, false, output));
        KiTickInput input = {.tick = game.simulation.tick};
        assert(ki_game_step(&game, bank, &input));
    }
    assert(session.phase == KI_SESSION_FIGHT && session.enhanced);
    game.combat.vitals[1].life_q8 = 0;
    game.combat.vitals[1].second_bar = 1;
    assert(!ki_endurance_step(&endurance, &session, &game, false));
    assert(ki_endurance_step(&endurance, &session, &game, session.enhanced));
    assert(session.phase == KI_SESSION_FIGHT && !session.reset_match);
    printf("endurance arena=%u: regular Enhanced bout load/READY enables handoff; Original gate "
           "rejects\n",
           home_arena);
}

static unsigned leaked_result_cues;

static void transition_sound(void *context, const KiSoundEvent *event) {
    (void)context;
    if (ki_endurance_suppress_sound(&endurance, &session, &game, true, event)) {
        return;
    }
    if (event->direct && (event->source == 0x880031cc || event->source == 0x88006fa4 ||
                          event->source == 0x8800abd0)) {
        ++leaked_result_cues;
    }
}

static void lethal_contact(const uint8_t *bank) {
    ki_session_init(&session, KI_CHARACTER_JAGO, home_character);
    session.phase = KI_SESSION_FIGHT;
    session.bout = home_bout;
    session.arena = home_arena;
    ki_stage_reset(&game, KI_CHARACTER_JAGO, home_character, 2, bank);
    ki_endurance_reset(&endurance);
    leaked_result_cues = 0;
    for (unsigned t = 0; t < KI_SESSION_READY_TICKS; ++t) {
        KiTickInput input = {.tick = game.simulation.tick};
        assert(ki_game_step(&game, bank, &input));
    }
    game.combat.vitals[1].life_q8 = 256;
    game.combat.vitals[1].second_bar = 1;
    for (unsigned t = 0; t < 1200 && !endurance.active; ++t) {
        unsigned controls = t < 100 ? 2u : (t % 24 == 0 ? 64u : 0u);
        KiTickInput input = {.tick = game.simulation.tick, .held = {controls, 0}};
        assert(ki_game_step_sound(&game, bank, &input, NULL, NULL, NULL, transition_sound, NULL));
        bool depleted = !game.combat.vitals[1].life_q8;
        bool replaced = ki_endurance_step(&endurance, &session, &game, true);
        assert(depleted == replaced);
        assert(!game.combat.players[0].error && !game.combat.players[1].error);
    }
    assert(endurance.active && !leaked_result_cues);
    printf("endurance arena=%u: actual lethal contact replaced on its depletion tick; no "
           "danger/result music cue\n",
           home_arena);
}

static int actors(uint16_t *pixels, const KiGame *g, unsigned flags, void *context) {
    (void)context;
    KiSurface surface = {.buffer = pixels, .bgr = flags & KI_STAGE_ACTORS_BGR};
    ki_fighters_present(g);
    ki_fighters_draw_begin(&surface, &g->simulation);
    KiEffect corpse = ki_endurance_corpse(&endurance, g);
    ki_fighters_draw_projectile(&surface, &corpse);
    ki_fighters_draw_end(&surface);
    ki_hit_effects_draw_state(&surface, &g->simulation, &g->effects);
    return 1;
}

static void snapshot(unsigned tick) {
    uint16_t pixels[76800];
    assert(ki_stage_compose(pixels, &game, actors, NULL));
    char path[4096];
    snprintf(path, sizeof path, "%s/arena%u-entrance-%03u.ppm", output_root, home_arena, tick);
    FILE *file = fopen(path, "wb");
    assert(file);
    fprintf(file, "P6\n320 240\n255\n");
    for (unsigned i = 0; i < 76800; ++i) {
        unsigned value = pixels[i];
        unsigned char rgb[3] = {(value >> 11) * 255 / 31, ((value >> 6) & 31) * 255 / 31,
                                ((value >> 1) & 31) * 255 / 31};
        assert(fwrite(rgb, 1, 3, file) == 3);
    }
    fclose(file);
    printf("entrance tick=%u character=%u x=%.1f y=%.1f group=%u corpse_group=%u corpse_frame=%u\n",
           tick, session.characters[1], game.simulation.fighters[1].screen_x,
           game.simulation.fighters[1].screen_y, ki_game_visual(&game, 1).group,
           endurance.corpse.group, endurance.corpse.frame);
}

int main(int argc, char **argv) {
    assert(argc == 3);
    ki_asset_root(argv[1]);
    output_root = argv[2];
    int bytes;
    uint8_t *bank = ki_asset_load("/hit-effects.bin", &bytes);
    assert(bank && bytes > 0);
    ki_fighters_init();
    ki_hit_effects_init();
    int art_bytes, ui_bytes;
    void *art = ki_asset_load("/selection/selection-art.bin", &art_bytes);
    void *ui = ki_asset_load("/selection/selection-ui.bin", &ui_bytes);
    KiSelection selection;
    assert(ki_selection_init(&selection, art, art_bytes, ui, ui_bytes));
    ki_fighters_source_palettes(selection.palettes, 67);
    int hud_bytes;
    unsigned char *hud_art = ki_asset_load("/hud.bin", &hud_bytes);
    assert(hud_bytes >= 272);
    memcpy(hud74, hud_art + 16, 256);
    free(hud_art);
    char trace_path[4096];
    snprintf(trace_path, sizeof trace_path, "%s/endurance-ai.trace", output_root);
    ai_trace = fopen(trace_path, "w");
    assert(ai_trace);
    for (unsigned arena_case = 0; arena_case < 2; ++arena_case) {
        home_character = arena_case ? KI_CHARACTER_FULGORE : KI_CHARACTER_SPINAL;
        home_arena = arena_case ? 15 : 6;
        home_bout = arena_case ? 9 : 8;
        ki_stage_select((unsigned)ki_stage_index_original(home_arena));
        unsigned seen = 0;
        for (unsigned seed = 1; seed <= 48; ++seed) {
            setup(bank, (seed & 1u) == 0);
            endurance.rng = seed;
            assert(!ki_endurance_step(&endurance, &session, &game, false));
            assert(!memcmp(&game, &before, sizeof game));
            session.mode = KI_SESSION_VERSUS;
            assert(!ki_endurance_step(&endurance, &session, &game, true));
            session.mode = KI_SESSION_ARCADE;
            game.combat.vitals[0].defeated = 1;
            assert(!ki_endurance_step(&endurance, &session, &game, true));
            game.combat.vitals[0].defeated = 0;
            assert(!game.combat.vitals[1].defeated && !game.combat.vitals[1].danger);
            game.combat.vitals[1].second_bar = 0;
            assert(!ki_endurance_step(&endurance, &session, &game, true));
            game.combat.vitals[1].second_bar = 1;
            KiSoundEvent stop = {.direct = 1, .source = 0x88006fa4, .value = 3};
            assert(ki_endurance_suppress_sound(&endurance, &session, &game, true, &stop));
            assert(!ki_endurance_suppress_sound(&endurance, &session, &game, false, &stop));
            assert(ki_endurance_step(&endurance, &session, &game, true));
            assert(!ki_endurance_suppress_sound(&endurance, &session, &game, true, &stop));
            assert(endurance.corpse.group == original_resting_pose.group);
            assert(endurance.corpse.frame == original_resting_pose.frame);
            assert(!game.combat.vitals[1].danger && !game.combat.vitals[1].danger_ticks);
            unsigned character = session.characters[1];
            seen |= 1u << character;
            uint32_t rng = original.rng_state, count = original.experimental_count;
            KiArcadeAiBout next = {.human_character = KI_CHARACTER_JAGO,
                                   .cpu_character = character,
                                   .stage = home_arena,
                                   .difficulty = game.cpu_ai_globals.difficulty};
            assert(ki_arcade_ai_endurance(&original, &game, &next, read_hud, NULL));
            assert(original.rng_state == rng && original.experimental_count == count);
            assert(original.config.effective_level == 50 &&
                   game.cpu_ai_globals.difficulty.effective_level == 50);
            assert(character != KI_CHARACTER_SPINAL && character != KI_CHARACTER_FULGORE &&
                   character != KI_CHARACTER_EYEDOL);
            assert(game.combat.vitals[0].life_q8 == 0x2345 &&
                   game.combat.vitals[0].second_bar == 1);
            assert(game.combat.vitals[0].score == 12345 &&
                   game.hud.players[0].display_q8 == 0x2345);
            assert(game.combat.vitals[1].life_q8 == 0x7800 && !game.combat.vitals[1].second_bar);
            assert(!ki_endurance_music_low(&game));
            unsigned life = game.combat.vitals[0].life_q8;
            game.combat.vitals[0].life_q8 = 0x2000;
            assert(ki_endurance_music_low(&game));
            game.combat.vitals[0].second_bar = 0;
            assert(!ki_endurance_music_low(&game));
            game.combat.vitals[0].second_bar = 1;
            game.combat.vitals[0].life_q8 = life;
            assert(session.bout == home_bout && session.arena == home_arena);
            assert(endurance.corpse.character == home_character);
            assert(game.simulation.tick == before.simulation.tick);
            assert(!memcmp(&game.projected_scene6, &before.projected_scene6,
                           sizeof game.projected_scene6));
            assert(game.simulation.fighters[1].animation == KI_ANIM_JUMP);
            assert(game.simulation.fighters[0].screen_x < 160
                       ? game.simulation.fighters[1].screen_x > 319
                       : game.simulation.fighters[1].screen_x < 0);
            assert(!game.combat.finishing.result_owner && !game.combat.finish_committed);
            assert(!ki_endurance_step(&endurance, &session, &game, true));
            if (seed == 1) {
                snapshot(0);
            }
            int32_t corpse_x = endurance.corpse.x, corpse_z = endurance.corpse.z;
            unsigned output[2], zero[2] = {0};
            assert(ki_session_step(&session, &game, zero, zero, false, false, output));
            assert(session.phase == KI_SESSION_FIGHT);
            KiGame entry = game;
            bool entrance_landed = false;
            for (unsigned tick = 0; tick < 180; ++tick) {
                KiTickInput input = {.tick = game.simulation.tick, .held = {0, 0}};
                assert(ki_game_step(&game, bank, &input));
                assert(!game.combat.players[0].error && !game.combat.players[1].error);
                if (!game.simulation.fighters[1].airborne) {
                    entrance_landed = true;
                }
                KiEffect corpse = ki_endurance_corpse(&endurance, &game);
                assert(corpse.x == corpse_x && corpse.z == corpse_z);
                if (seed == 1 && (tick == 9 || tick == 29 || tick == 89)) {
                    snapshot(tick + 1);
                }
            }
            assert(entrance_landed);
            game = entry;
            for (unsigned tick = 0; tick < 180; ++tick) {
                KiTickInput input = {.tick = game.simulation.tick};
                assert(ki_arcade_ai_step(&original, &game, bank, &input, NULL, NULL));
                assert(!original.stopped && !game.combat.players[0].error &&
                       !game.combat.players[1].error);
                if (game.combat.vitals[0].defeated || game.combat.vitals[1].defeated) {
                    break;
                }
            }
            game.combat.vitals[0].defeated = 0;
            game.combat.vitals[1].defeated = 1;
            assert(!ki_session_step(&session, &game, zero, zero, false, false, output));
            assert(session.phase == KI_SESSION_RESULT && session.winner == 0);
        }
        assert(seen == ((1u << KI_CHARACTER_SPINAL) - 1u - (1u << KI_CHARACTER_FULGORE)));
        regular_session_load(bank);
        lethal_contact(bank);
        printf("endurance arena=%u: 48 seeded production-defeat/entrance/health/CPU/result cases "
               "passed (all eight eligible fighters)\n",
               home_arena);
    }
    fclose(ai_trace);
    free(bank);
    return 0;
}
