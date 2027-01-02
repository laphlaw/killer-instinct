#include "runtime/session.h"
#include "runtime/movie.h"
#include "runtime/ending.h"
#include "runtime/attract.h"
#include "core/stages.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Native session branch tests; synthetic outcomes here are not arcade evidence. */
static KiGame game;
static KiSession session;
static unsigned output[2], held[2], pressed[2];

static bool step(bool confirm, bool back) {
    return ki_session_step(&session, &game, held, pressed, confirm, back, output);
}

static void clear(void) {
    memset(&game, 0, sizeof(game));
    memset(held, 0, sizeof(held));
    memset(pressed, 0, sizeof(pressed));
    ki_session_init(&session, 0, 1);
}

static void movie(void) {
    assert(session.phase == KI_SESSION_VERSUS_MOVIE && !session.reset_match);
    unsigned a = ki_movie_versus_frames(session.characters[0]),
             b = ki_movie_versus_frames(session.characters[1]);
    unsigned ticks = 2 * (a > b ? a : b);
    for (unsigned i = 0; i < ticks; ++i) {
        assert(!step(false, false));
        assert(output[0] == 0 && output[1] == 0);
        if (i + 1 < ticks) {
            assert(session.phase == KI_SESSION_VERSUS_MOVIE && !session.reset_match);
        }
    }
    assert(session.phase == KI_SESSION_MATCH_LOAD && !session.reset_match);
    for (unsigned i = 0; i < KI_SESSION_LOAD_TICKS; ++i) {
        assert(step(false, false) == (i + 1 == KI_SESSION_LOAD_TICKS));
        assert(output[0] == 0 && output[1] == 0);
    }
    assert(session.phase == KI_SESSION_READY && session.reset_match);
}

static void ladder(void) {
    assert(session.phase == KI_SESSION_LADDER && !session.reset_match);
    unsigned count = (KI_SESSION_LADDER_BOUTS - session.bout) * 14;
    assert(session.ladder_scroll == (int)count * 4 && session.ladder_hold == 30);
    for (unsigned i = 0; i < count; ++i) {
        assert(!step(false, false));
        assert(session.phase == KI_SESSION_LADDER && !session.reset_match);
        assert(session.ladder_scroll == (int)(count - i - 1) * 4);
        assert(output[0] == 0 && output[1] == 0);
    }
    for (unsigned i = 0; i < 30; ++i) {
        assert(!step(false, false));
    }
    movie();
}

static void ready(void) {
    if (session.phase == KI_SESSION_CONFIRM) {
        for (unsigned i = 0; i < KI_SESSION_CONFIRM_TICKS; ++i) {
            assert(!step(false, false));
        }
    }
    if (session.phase == KI_SESSION_LADDER) {
        ladder();
    }
    if (session.phase == KI_SESSION_VERSUS_MOVIE) {
        movie();
    }
    assert(session.phase == KI_SESSION_READY);
    for (unsigned i = 0; i < KI_SESSION_READY_TICKS; ++i) {
        assert(step(false, false));
    }
    assert(session.phase == KI_SESSION_FIGHT);
}

/* Synthetic defeat already at the source result-handoff boundary; other cases
 * explicitly exercise clocks before that boundary. No original replay claim. */
static void defeat(unsigned player) {
    game.combat.vitals[player].defeated = 1;
    game.combat.finishing.result_owner = player + 8;
    game.combat.finishing.result_ticks = 60;
}

static void start(void) {
    assert(session.phase == KI_SESSION_SELECT);
    assert(!step(true, false));
    assert(session.phase == KI_SESSION_CONFIRM);
    ready();
}

static bool normal_external_step(bool confirm, bool back) {
    KiGame before = game;
    bool advance = step(confirm, back);
    assert(!memcmp(&before, &game, sizeof game));
    assert(!session.fixed_arena && session.mode == KI_SESSION_ARCADE);
    return advance;
}

static void play_arcade_ending_with_input(KiSessionPhase phase, unsigned ticks) {
    assert(session.phase == phase);
    pressed[0] = pressed[1] = 0x3f0;
    for (unsigned i = 0; i < ticks; ++i) {
        assert(!normal_external_step(true, true) && !session.reset_match);
        if (i + 1 < ticks) {
            assert(session.phase == phase && session.phase_ticks == i + 1);
        }
    }
    pressed[0] = pressed[1] = 0;
    assert(session.phase != phase);
}

static void play_arcade_credits(void) {
    assert(session.phase == KI_SESSION_CREDITS);
    for (unsigned i = 1; i < KI_CREDITS_TICKS; ++i) {
        assert(!normal_external_step(false, false) && !session.reset_match);
        assert(session.phase == KI_SESSION_CREDITS && session.phase_ticks == i);
    }
    assert(!normal_external_step(false, false) && !session.reset_match);
    assert(session.phase == KI_SESSION_TITLE);
}

static void credits_skip(void) {
    for (unsigned input = 0; input < 5; ++input) {
        clear();
        session.phase = KI_SESSION_CREDITS;
        session.bout = KI_SESSION_LADDER_BOUTS;
        session.winner = 0;
        held[0] = held[1] = 1023;
        assert(!step(false, false) && session.phase == KI_SESSION_CREDITS);
        pressed[0] = input == 0 ? 16 : 0;
        pressed[1] = input == 1 ? 4 : 0;
        if (input == 4) {
            session.cabinet = true;
            session.credits = 1;
            ki_session_cabinet_input(&session, 0, 2);
        }
        assert(!step(input == 2, input == 3) && !session.reset_match);
        assert(session.phase == KI_SESSION_TITLE && session.phase_ticks == 0);
        assert(session.credits == (input == 4 ? 1 : 0));
    }
}

static void normal_external_start(unsigned human) {
    clear();
    ki_session_init_arcade(&session, human);
    assert(session.phase == KI_SESSION_SELECT && session.mode == KI_SESSION_ARCADE &&
           session.characters[0] == human && !session.fixed_arena && !session.records &&
           !session.reset_match);
}

static void normal_external_arcade(void) {
    /* Host-native route fixtures, not earned victories or original timing. */
    for (unsigned human = 0; human < KI_REGULAR_CHARACTER_COUNT; ++human) {
        normal_external_start(human);
        assert(!normal_external_step(false, true) && session.phase == KI_SESSION_TITLE);
        pressed[0] = 4;
        assert(!normal_external_step(false, false) && session.mode == KI_SESSION_ARCADE);
        pressed[0] = 8;
        assert(!normal_external_step(false, false) && session.mode == KI_SESSION_ARCADE);
        pressed[0] = 0;
        assert(!normal_external_step(true, false) && session.phase == KI_SESSION_SELECT);
    }
    normal_external_start(KI_CHARACTER_ORCHID);
    pressed[0] = 2;
    assert(!normal_external_step(false, false) && session.characters[0] == KI_CHARACTER_CINDER);
    pressed[0] = 0;
    assert(!normal_external_step(true, false) && session.phase == KI_SESSION_CONFIRM);
    unsigned shuffled[KI_SESSION_LADDER_BOUTS];
    memcpy(shuffled, session.opponents, sizeof shuffled);
    unsigned seen = 0;
    for (unsigned i = 0; i < 8; ++i) {
        assert(shuffled[i] < KI_REGULAR_CHARACTER_COUNT);
        seen |= 1u << shuffled[i];
    }
    assert(seen == ((1u << KI_REGULAR_CHARACTER_COUNT) - 1u) - (1u << KI_CHARACTER_SPINAL) -
                       (1u << KI_CHARACTER_FULGORE));
    assert(shuffled[8] == KI_CHARACTER_SPINAL && shuffled[9] == KI_CHARACTER_FULGORE &&
           shuffled[10] == KI_CHARACTER_EYEDOL);
    ready();
    assert(session.phase == KI_SESSION_FIGHT);
    /* SourceCPU equality selects P2; ordinary fixedEye/Versus draw assertions
     * above remain unchanged. Include equivalent totals with differing bars. */
    for (unsigned kind = 0; kind < 3; ++kind) {
        session.clock_ticks = 99 * KI_SESSION_SECOND;
        game.combat.vitals[0].life_q8 = kind == 1 ? 0 : 100;
        game.combat.vitals[1].life_q8 = kind == 1 ? 0x7800 : 100;
        game.combat.vitals[0].second_bar = kind == 1 ? 0 : kind == 2;
        game.combat.vitals[1].second_bar = kind == 1 ? 1 : kind == 2;
        assert(!normal_external_step(false, false) && session.phase == KI_SESSION_RESULT &&
               session.winner == 1);
        assert(!normal_external_step(true, false) && session.phase == KI_SESSION_CONTINUE);
        unsigned opponent = session.characters[1], rng = session.rng;
        assert(normal_external_step(true, false) && session.phase == KI_SESSION_READY &&
               session.reset_match && session.bout == 0 && session.characters[1] == opponent &&
               session.rng != rng && session.arena == ki_session_arena(opponent, session.rng));
        memset(&game, 0, sizeof game);
        ready();
    }
    /* Every normal ladder arena and progression position is retained, including
     * mirrors and finalEyedol's original14/20 variant; no fixed14 substitution. */
    for (unsigned bout = 0; bout < KI_SESSION_LADDER_BOUTS; ++bout) {
        assert(session.bout == bout && session.phase == KI_SESSION_FIGHT &&
               session.characters[0] == KI_CHARACTER_CINDER &&
               session.characters[1] == shuffled[bout] &&
               session.arena == ki_session_arena(shuffled[bout], session.rng));
        held[0] = 0x224;
        held[1] = 1023;
        assert(normal_external_step(false, false) && output[0] == 0x224 && !output[1]);
        held[0] = held[1] = 0;
        session.clock_ticks = 99 * KI_SESSION_SECOND;
        game.combat.vitals[0].life_q8 = 1;
        game.combat.vitals[1].life_q8 = 0x7800;
        defeat(1);
        assert(!normal_external_step(false, false) && session.phase == KI_SESSION_RESULT &&
               session.winner == 0); /* Defeat beats losing timeout totals. */
        assert(!normal_external_step(false, false) && session.bout == bout + 1 &&
               session.phase == (bout + 1 < KI_SESSION_LADDER_BOUTS ? KI_SESSION_LADDER
                                                                    : KI_SESSION_BOSS_MOVIE));
        if (bout + 1 < KI_SESSION_LADDER_BOUTS) {
            uint32_t before = session.rng;
            uint32_t draw = ki_session_next_ladder_random(&session);
            unsigned preview = ki_session_arena(session.characters[1], draw);
            assert(session.rng == before);
            memset(&game, 0, sizeof game);
            ready();
            assert(session.rng == draw && session.arena == preview);
        }
    }
    play_arcade_ending_with_input(KI_SESSION_BOSS_MOVIE, ki_boss_ticks(session.boss_movie_kind));
    play_arcade_ending_with_input(KI_SESSION_ENDING_MOVIE, ki_ending_ticks(session.characters[0]));
    play_arcade_credits();
    assert(session.phase == KI_SESSION_TITLE);
    /* Both defeated remains native draw; timeout policy never overrides deaths. */
    normal_external_start(KI_CHARACTER_COMBO);
    session.phase = KI_SESSION_FIGHT;
    session.clock_ticks = 99 * KI_SESSION_SECOND;
    defeat(0);
    game.combat.vitals[1].defeated = 1;
    assert(!normal_external_step(false, false) && session.winner == 2);
    /* CPU feedback follows the first result owner even on a session draw. */
    assert(ki_session_result_a1(&session, &game.combat) == 2);
    game.combat.finishing.result_owner = 9;
    assert(ki_session_result_a1(&session, &game.combat) == 1);
    game.combat.result_mode = KI_RESULT_TIMEOUT_DRAW;
    assert(ki_session_result_a1(&session, &game.combat) == 0);
    /* Media-only attract preserves original wake filtering, selection, palettes,
     * records cycle and external ownership; never starts customCPU actors. */
    for (unsigned with_records = 0; with_records < 2; ++with_records) {
        normal_external_start(KI_CHARACTER_JAGO);
        static KiRecords records;
        if (with_records) {
            session.records = &records;
        }
        unsigned human = session.characters[0], cpu = session.characters[1],
                 palette = session.palettes[0], rng = session.rng;
        session.idle_ticks = KI_SESSION_ATTRACT_IDLE_TICKS - 1;
        assert(!normal_external_step(false, false) && session.phase == KI_SESSION_ATTRACT_MOVIE &&
               ki_session_cpu_mask(&session) == 0 && !session.reset_match);
        for (unsigned cycle = 0; cycle < 3; ++cycle) {
            assert(session.phase == KI_SESSION_ATTRACT_MOVIE && session.attract_cycle == cycle);
            session.phase_ticks = ki_attract_media_ticks(cycle) - 1;
            assert(!normal_external_step(false, false) && !session.reset_match &&
                   ki_session_cpu_mask(&session) == 0);
            if (with_records) {
                assert(session.phase == KI_SESSION_ATTRACT_RECORDS);
                /* The media-only page lasts 12 seconds. The cabinet has its
                 * own schedule. Check every tick up to the transition. */
                for (unsigned tick = 0; tick < 12 * KI_SESSION_SECOND; ++tick) {
                    assert(session.phase == KI_SESSION_ATTRACT_RECORDS &&
                           session.phase_ticks == tick && session.attract_cycle == cycle);
                    assert(!normal_external_step(false, false));
                }
            }
            assert(session.phase == KI_SESSION_ATTRACT_MOVIE &&
                   session.attract_cycle == cycle + 1 && session.characters[0] == human &&
                   session.characters[1] == cpu && session.rng == rng);
        }
        held[0] = pressed[0] = 4;
        assert(!normal_external_step(false, false) && session.phase == KI_SESSION_SELECT &&
               session.reset_match && !session.confirmed[0] && session.palettes[0] == palette);
        assert(!normal_external_step(false, false) && !session.confirmed[0] &&
               session.palettes[0] == palette); /* Wake held masked. */
        held[0] = pressed[0] = 0;
        assert(!normal_external_step(false, false) &&
               session.palettes[0] == palette); /* Release cannot change color. */
        pressed[0] = 16;
        assert(!normal_external_step(false, false) && session.phase == KI_SESSION_CONFIRM);
        pressed[0] = 0;
    }
    ki_session_init(&session, 0, 1);
    assert(!session.fixed_arena);
    puts("SESSION_EXTERNAL_ARCADE_PASS selection_all10 ladder11 real_arenas sourceCPU_timeout_ties "
         "legacy_draws death_priority retry_variants no_customCPU media_only_attract wake_filter "
         "title_arcade_lock");
}

static void ladder_skip(void) {
    /* Every attack on either port skips scrolling and the settled hold; directions
     * and a held selection-confirm button do not. Keep the ordinary load/reset. */
    for (unsigned port = 0; port < 2; ++port) {
        for (unsigned bit = 4; bit < 10; ++bit) {
            for (unsigned settled = 0; settled < 2; ++settled) {
                clear();
                step(true, false);
                for (unsigned i = 0; i < KI_SESSION_CONFIRM_TICKS; ++i) {
                    step(false, false);
                }
                if (settled) {
                    session.ladder_scroll = 0;
                    session.ladder_hold = 15;
                }
                unsigned opponent = session.characters[1], rng = session.rng;
                KiGame before = game;
                held[port] = 1u << bit;
                assert(!step(false, false) && session.phase == KI_SESSION_LADDER);
                pressed[port] = 1u << bit;
                assert(!step(false, false) && session.phase == KI_SESSION_MATCH_LOAD &&
                       !session.reset_match);
                assert(!output[0] && !output[1] && !memcmp(&before, &game, sizeof game));
                assert(session.bout == 0 && session.characters[1] == opponent &&
                       session.rng == rng);
                held[port] = pressed[port] = 0;
                for (unsigned i = 0; i < KI_SESSION_LOAD_TICKS; ++i) {
                    assert(step(false, false) == (i + 1 == KI_SESSION_LOAD_TICKS));
                }
                assert(session.phase == KI_SESSION_READY && session.reset_match && !output[0] &&
                       !output[1]);
            }
        }
    }
    clear();
    session.phase = KI_SESSION_LADDER;
    session.ladder_scroll = 616;
    session.ladder_hold = 30;
    pressed[0] = 15;
    assert(!step(false, false) && session.phase == KI_SESSION_LADDER);
    pressed[0] = 0;
    assert(!step(true, false) && session.phase == KI_SESSION_MATCH_LOAD);
    for (unsigned port = 0; port < 2; ++port) {
        clear();
        session.cabinet = true;
        session.phase = KI_SESSION_LADDER;
        session.credits = 2;
        ki_session_cabinet_input(&session, 0, 1u << port);
        assert(!step(false, false) && session.phase == KI_SESSION_MATCH_LOAD &&
               session.credits == 2 && !session.start_edges);
    }
    puts("LADDER_SKIP_PASS attacks=6 ports=2 scroll_and_hold fresh_edges directions_ignored "
         "load_reset_once");
}

static void debug_ladder_jump(void) {
    clear();
    ki_session_init_arcade(&session, KI_CHARACTER_JAGO);
    KiSession before = session;
    unsigned preview[KI_SESSION_LADDER_BOUTS], seen = 0;
    for (unsigned i = 0; i < KI_SESSION_LADDER_BOUTS; ++i) {
        preview[i] = ki_session_debug_ladder_opponent(&session, i);
        assert(preview[i] < KI_SESSION_LADDER_BOUTS && !(seen & (1u << preview[i])));
        seen |= 1u << preview[i];
    }
    assert(!memcmp(&session, &before, sizeof session));
    assert(!ki_session_debug_jump_ladder(&session, KI_SESSION_LADDER_BOUTS));
    assert(!memcmp(&session, &before, sizeof session));
    assert(ki_session_debug_ladder_opponent(&session, 99) == KI_SESSION_LADDER_BOUTS);
    session.mode = KI_SESSION_VERSUS;
    before = session;
    assert(!ki_session_debug_jump_ladder(&session, 0) &&
           !memcmp(&session, &before, sizeof session));
    session.mode = KI_SESSION_ARCADE;
    session.fixed_arena = true;
    before = session;
    assert(!ki_session_debug_jump_ladder(&session, 0) &&
           !memcmp(&session, &before, sizeof session));
    const KiSessionPhase phases[] = {KI_SESSION_TITLE, KI_SESSION_SELECT, KI_SESSION_FIGHT,
                                     KI_SESSION_CONTINUE};
    for (unsigned phase = 0; phase < 4; ++phase) {
        for (unsigned bout = 0; bout < KI_SESSION_LADDER_BOUTS; ++bout) {
            clear();
            ki_session_init_arcade(&session, KI_CHARACTER_JAGO);
            session.phase = phases[phase];
            session.cabinet = true;
            session.credits = 7;
            session.cabinet_coin_serial = 9;
            session.input_player = 1;
            session.palettes[0] = 4;
            session.score[0] = 1200;
            session.records = (KiRecords *)1;
            session.coin_edges = session.start_edges = 3;
            session.continuing = session.draw_rematch = session.attract_fading = true;
            session.attract_volume = 0;
            session.clock_ticks = session.fight_ticks = 999;
            KiGame game_before = game;
            assert(ki_session_debug_jump_ladder(&session, bout));
            assert(session.phase == KI_SESSION_MATCH_LOAD && !session.reset_match &&
                   session.bout == bout);
            assert(session.characters[1] == preview[bout] &&
                   !memcmp(session.opponents, preview, sizeof preview));
            uint32_t rng = session.rng;
            assert(step(false, false) && session.phase == KI_SESSION_READY && session.reset_match);
            assert(session.bout == bout && session.characters[1] == preview[bout]);
            assert(session.arena == ki_session_arena(preview[bout], 0) ||
                   (preview[bout] == KI_CHARACTER_EYEDOL && session.arena == KI1_STAGE_COLISEUM));
            assert(!session.clock_ticks && !session.fight_ticks && session.winner == 2 &&
                   session.rng != rng);
            assert(session.characters[0] == KI_CHARACTER_JAGO && session.palettes[0] == 4 &&
                   session.score[0] == 1200);
            assert(session.credits == 7 && session.cabinet_coin_serial == 9 &&
                   session.input_player == 1);
            assert(!session.records);
            assert(!session.continuing && !session.draw_rematch && !session.attract_fading &&
                   session.attract_volume == 255);
            assert(!memcmp(&game, &game_before, sizeof game));
            held[0] = 1023;
            held[1] = 0x224;
            for (unsigned tick = 0; tick < KI_SESSION_READY_TICKS; ++tick) {
                const bool eyedol_active =
                    preview[bout] == KI_CHARACTER_EYEDOL && tick >= KI_SESSION_READY_TICKS - 32;
                assert(ki_session_eyedol_cpu_active(&session) == eyedol_active);
                assert(ki_session_cpu_active(&session, tick) == (tick >= 80));
                assert(step(false, false) && output[0] == 0 &&
                       output[1] == (eyedol_active ? held[1] : 0));
            }
            held[0] = held[1] = 0;
            assert(session.phase == KI_SESSION_FIGHT);
            assert(ki_session_cpu_active(&session, KI_SESSION_READY_TICKS));
            assert(ki_session_eyedol_cpu_active(&session) ==
                   (preview[bout] == KI_CHARACTER_EYEDOL));
        }
    }
    session.phase = KI_SESSION_ATTRACT_DEMO;
    for (unsigned tick = 0; tick < 1200; ++tick) {
        assert(ki_session_cpu_active(&session, tick) == (tick >= 80));
    }
    session.phase = KI_SESSION_RESULT;
    assert(!ki_session_cpu_active(&session, 1200));
    session.mode = KI_SESSION_VERSUS;
    session.phase = KI_SESSION_FIGHT;
    assert(ki_session_cpu_active(&session, 0));
    puts("DEBUG_LADDER 44 entries: preview unchanged, all11 bouts/4 phases, ordinary READY reset, "
         "mode/credit/palette preservation passed");
}

static void selection_repeat(void) {
    clear();
    session.mode = KI_SESSION_VERSUS;
    held[0] = pressed[0] = 1;
    assert(!step(false, false));
    assert(session.characters[0] == KI_CHARACTER_EYEDOL); /* Left of Combo wraps to Eyedol. */
    pressed[0] = 0;
    for (unsigned tick = 0; tick < 11; ++tick) {
        assert(!step(false, false));
        assert(session.characters[0] == KI_CHARACTER_EYEDOL);
    }

    held[1] = pressed[1] = 2;
    assert(!step(false, false));
    assert(session.characters[0] == KI_CHARACTER_FULGORE);
    assert(session.characters[1] == KI_CHARACTER_EYEDOL);
    pressed[1] = 0;
    for (unsigned tick = 0; tick < 12; ++tick) {
        assert(!step(false, false));
    }
    assert(session.characters[0] == KI_CHARACTER_SPINAL);
    assert(session.characters[1] == KI_CHARACTER_COMBO);

    held[0] = 0;
    pressed[1] = 16;
    assert(!step(false, false));
    pressed[1] = 0;
    for (unsigned tick = 0; tick < 24; ++tick) {
        assert(!step(false, false));
    }
    assert(session.characters[0] == KI_CHARACTER_SPINAL);
    assert(session.confirmed[1] && session.characters[1] == KI_CHARACTER_COMBO);

    held[0] = pressed[0] = 2;
    assert(!step(false, false));
    assert(session.characters[0] == KI_CHARACTER_FULGORE);
    puts("SELECTION_REPEAT_PASS both_directions both_slots wrap release reversal locked_slot");
}

static void enhanced_selection(void) {
    /* Eyedol is in every roster; the Enhanced flag only picks stage pools. */
    for (unsigned enhanced = 0; enhanced < 2; ++enhanced) {
        clear();
        session.mode = KI_SESSION_VERSUS;
        ki_session_set_enhanced(&session, enhanced);
        unsigned seen[2] = {0, 0};
        for (unsigned i = 0; i < 11u; ++i) {
            for (unsigned p = 0; p < 2; ++p) {
                seen[p] |= 1u << session.characters[p];
                pressed[p] = 2;
            }
            assert(!step(false, false));
        }
        assert(seen[0] == 2047u && seen[1] == seen[0]);
        assert(session.characters[0] == 0 && session.characters[1] == 1);
    }
    clear();
    pressed[0] = 1;
    assert(!step(false, false));
    assert(session.characters[0] == KI_CHARACTER_EYEDOL);
    pressed[0] = 0;
    assert(!step(true, false));
    ready();
    assert(session.characters[0] == KI_CHARACTER_EYEDOL);
    ki_session_set_enhanced(&session, false);
    assert(session.characters[0] == KI_CHARACTER_EYEDOL);
    session.phase = KI_SESSION_SELECT;
    session.confirmed[0] = 1;
    ki_session_set_enhanced(&session, false);
    assert(session.characters[0] == KI_CHARACTER_EYEDOL && session.confirmed[0]);
    /* A remembered Eyedol pick starts the next selection on Eyedol. */
    ki_session_init(&session, KI_CHARACTER_EYEDOL, KI_CHARACTER_EYEDOL);
    assert(session.characters[0] == KI_CHARACTER_EYEDOL &&
           session.characters[1] == KI_CHARACTER_EYEDOL);
    /* A legacy movie bank skips the victory movie and still plays Eyedol's ending. */
    clear();
    ki_session_set_enhanced(&session, true);
    session.characters[0] = KI_CHARACTER_EYEDOL;
    session.phase = KI_SESSION_RESULT;
    session.winner = 0;
    session.phase_ticks = 59;
    game.combat.finishing.display = 1;
    defeat(1);
    assert(!step(true, false));
    assert(session.phase != KI_SESSION_VICTORY_MOVIE);
    session.phase = KI_SESSION_BOSS_MOVIE;
    assert(!step(true, false));
    assert(session.phase == KI_SESSION_ENDING_MOVIE);
    assert(ki_ending_ticks(KI_CHARACTER_EYEDOL) == 1943);
    assert(!step(true, false) && session.phase == KI_SESSION_CREDITS);

    for (unsigned player = 0; player < 2; ++player) {
        clear();
        session.mode = KI_SESSION_VERSUS;
        session.eyedol_victory_available = true;
        session.characters[player] = KI_CHARACTER_EYEDOL;
        start();
        defeat(1 - player);
        game.combat.finishing.display = 3; /* Supreme Victory */
        step(false, false);
        assert(!step(true, false) && session.phase == KI_SESSION_VICTORY_MOVIE &&
               session.winner == player);
        for (unsigned tick = 0; tick < 55 * KI_MOVIE_VICTORY_FRAME_TICKS; ++tick) {
            assert(session.phase == KI_SESSION_VICTORY_MOVIE);
            assert(!step(false, false));
        }
        assert(session.phase == KI_SESSION_VERSUS_CONTINUE);
    }
    puts("ENHANCED_SELECTION_PASS original11 enhanced11 both_slots wrap lock fight preset_switch "
         "init_keeps_eyedol eyedol_ending");
}

static void cabinet_challenge(void) {
    for (unsigned owner = 0; owner < 2; ++owner) {
        unsigned challenger = owner ^ 1;
        clear();
        session.cabinet = true;
        session.input_player = owner;
        start();
        assert(ki_session_cpu_mask(&session) == (1u << challenger));
        session.bout = 4;
        unsigned opponent = session.opponents[session.bout], fighter = session.characters[0];
        assert(!ki_session_can_join(&session, owner, 1u << owner));
        assert(ki_session_can_join(&session, owner, 1u << challenger));
        held[challenger] = pressed[challenger] = 16;
        ki_session_join(&session, owner, held);
        assert(session.cabinet && !session.credits && session.bout == 4 &&
               session.opponents[4] == opponent);
        assert(session.characters[owner] == fighter && ki_session_cpu_mask(&session) == 0);
        assert(session.welcome_ticks[challenger] == KI_SESSION_WELCOME_TICKS &&
               !session.welcome_ticks[owner]);
        assert(!step(false, false) && session.phase == KI_SESSION_SELECT &&
               !session.confirmed[challenger]);
        assert(session.welcome_ticks[challenger] == KI_SESSION_WELCOME_TICKS - 1);
        held[challenger] = pressed[challenger] = 0;
        assert(!step(false, false) && !session.confirmed[challenger]);
        ki_session_cabinet_input(&session, 0, 1u << challenger);
        assert(!step(false, false) && session.phase == KI_SESSION_SELECT);
        assert(session.confirmed[challenger] && !session.confirmed[owner]);
        ki_session_cabinet_input(&session, 0, 1u << owner);
        assert(!step(false, false) && session.phase == KI_SESSION_CONFIRM);
        ready();
        assert(ki_session_cpu_mask(&session) == 0);
        defeat(owner);
        game.combat.finishing.display = 1;
        assert(!step(false, false) && session.winner == challenger &&
               session.phase == KI_SESSION_RESULT);
        assert(!step(false, false) && session.phase == KI_SESSION_VICTORY_MOVIE);
        ki_session_cabinet_input(&session, 0, 1u << challenger);
        assert(!step(false, false) && session.phase == KI_SESSION_VERSUS_CONTINUE);
        session.phase_ticks = KI_SESSION_CABINET_CONTINUE_TICKS - 1;
        assert(!step(false, false) && session.phase == KI_SESSION_LADDER &&
               session.mode == KI_SESSION_ARCADE);
        assert(session.cabinet && session.input_player == challenger && session.bout == 4 &&
               session.characters[1] == opponent);
        ready();
        assert(ki_session_cpu_mask(&session) == (1u << owner));
        assert(ki_session_fight_side(&session, 0) == challenger &&
               ki_session_fight_side(&session, 1) == owner);
    }
    puts("CABINET_CHALLENGE passed both ports, credit-free join, independent Start, winner "
         "ownership and ladder resume");
}

static void cabinet_price(void) {
    clear();
    session.cabinet = session.cabinet_two_credits = true;
    session.phase = KI_SESSION_TITLE;
    ki_session_cabinet_input(&session, 1, 1);
    assert(!step(false, false) && session.phase == KI_SESSION_TITLE && session.credits == 1);
    ki_session_cabinet_input(&session, 2, 1);
    assert(!step(false, false) && session.phase == KI_SESSION_SELECT && !session.credits);
    session.bout = 3;
    session.phase = KI_SESSION_CONTINUE;
    ki_session_cabinet_input(&session, 0, 1);
    assert(!step(false, false) && session.phase == KI_SESSION_CONTINUE);
    ki_session_cabinet_input(&session, 1, 1);
    assert(!step(false, false) && session.phase == KI_SESSION_CONTINUE && session.credits == 1);
    ki_session_cabinet_input(&session, 3, 1);
    assert(!step(false, false) && session.phase == KI_SESSION_SELECT && session.credits == 1);
    assert(session.continuing && session.bout == 3);
}

static void cabinet_records_wait(void) {
    for (unsigned skip = 0; skip < 2; ++skip) {
        clear();
        start();
        session.cabinet = session.cabinet_two_credits = true;
        defeat(0);
        assert(!step(false, false) && session.phase == KI_SESSION_RESULT);
        assert(!step(true, false) && session.phase == KI_SESSION_CONTINUE);
        assert(session.continue_wait == 84);
        ki_session_cabinet_input(&session, 3, 1);
        assert(!step(false, false) && session.credits == 2 && session.continue_wait == 83);
        for (unsigned i = 1; i < (skip ? 67u : 84u); ++i) {
            if (skip && i == 66) {
                ki_session_cabinet_input(&session, 0, 1);
            }
            assert(!step(false, false) && session.phase == KI_SESSION_CONTINUE);
            assert(session.credits == 2 && !session.phase_ticks);
        }
        assert(!session.continue_wait);
        session.phase_ticks = 152;
        held[0] = 16;
        assert(!step(false, false) && session.phase_ticks == 154);
        held[0] = 0;
        session.phase_ticks = 174;
        ki_session_cabinet_input(&session, 1, 0);
        assert(!step(false, false) && session.phase_ticks == 85 && session.credits == 3);
        ki_session_cabinet_input(&session, 0, 1);
        assert(!step(false, false) && session.phase == KI_SESSION_SELECT && session.continuing);
        assert(session.credits == 1);
    }
}

static void cabinet_title_menu(void) {
    clear();
    session.cabinet = true;
    ki_session_start_attract(&session);
    ki_session_cabinet_input(&session, 0, 1);
    assert(!step(false, false) && session.phase == KI_SESSION_ATTRACT_MOVIE);

    session.cabinet_title_menu = true;
    ki_session_cabinet_input(&session, 0, 1);
    assert(!step(false, false) && session.phase == KI_SESSION_TITLE && !session.credits);
    ki_session_cabinet_input(&session, 0, 1);
    assert(!step(false, false) && session.phase == KI_SESSION_TITLE && !session.credits);
    ki_session_cabinet_input(&session, 1, 0);
    assert(!step(false, false) && session.phase == KI_SESSION_TITLE && session.credits == 1);
    ki_session_cabinet_input(&session, 0, 2);
    assert(!step(false, false) && session.phase == KI_SESSION_SELECT && !session.credits &&
           session.input_player == 1);
}

static void arcade_clock_timeout(void) {
    clear();
    session.mode = KI_SESSION_VERSUS;
    session.phase = KI_SESSION_FIGHT;
    session.clock_ticks = 99 * KI_SESSION_SECOND;
    game.combat.vitals[0].life_q8 = game.combat.vitals[1].life_q8 = 0x7800;
    game.match_clock = 0x00010246;
    ki_game_arcade_clock_update_hud(&game);
    assert(game.hud.timer == 12 && game.hud.timer_fraction == 70);
    assert(ki_session_step_arcade_clock(&session, &game, held, pressed, false, false, output));
    assert(!ki_session_timeout_banner_visible(&session, &game));

    game.match_clock = 0;
    ki_game_arcade_clock_update_hud(&game);
    assert(game.hud.timer == 0 && game.hud.timer_fraction == 0);
    game.simulation.fighters[0].action_visual = true;
    game.simulation.fighters[0].action_group = 23;
    assert(ki_session_step_arcade_clock(&session, &game, held, pressed, false, false, output));
    assert(session.phase == KI_SESSION_FIGHT && session.timeout_wait_ticks == 1);
    assert(ki_session_timeout_banner_visible(&session, &game));
    assert(!ki_session_timeout_banner_visible(NULL, &game));

    game.match_clock = 1; /* The pending Ultra can reopen the clock. */
    game.simulation.fighters[0].action_visual = false;
    assert(ki_session_step_arcade_clock(&session, &game, held, pressed, false, false, output));
    game.match_clock = 0;
    game.cpu_ai_state.reserved[10] = 1;
    assert(ki_session_step_arcade_clock(&session, &game, held, pressed, false, false, output));
    assert(session.timeout_wait_ticks == 1);

    game.cpu_ai_state.reserved[10] = 0;
    game.animation[1].group = 1;
    game.animation[1].script_active = 1;
    game.combat.players[1].script = 0x88061abc;
    session.timeout_wait_ticks = 178;
    assert(ki_session_step_arcade_clock(&session, &game, held, pressed, false, false, output));
    assert(game.combat.players[1].script && game.animation[1].script_active);
    assert(ki_session_step_arcade_clock(&session, &game, held, pressed, false, false, output));
    assert(!game.combat.players[1].script && !game.animation[1].script_active);

    game.animation[1].group = 0;
    game.combat.players[1].group = 42; /* Retained VM group after returning to idle. */
    assert(!ki_session_step_arcade_clock(&session, &game, held, pressed, false, false, output));
    assert(session.phase == KI_SESSION_RESULT && session.timed_out && session.winner == 2);
    game.combat.result_mode = KI_RESULT_TIMEOUT_DRAW;
    game.combat.finishing.result_ticks = 240;
    assert(!ki_session_timeout_banner_visible(&session, &game));
    game.combat.finishing.result_ticks = 239;
    assert(ki_session_timeout_banner_visible(&session, &game));
    assert(ki_session_timeout_banner_visible(NULL, &game)); /* Practice drives its own clock. */
    game.combat.finishing.result_ticks = 223;
    assert(!ki_session_timeout_banner_visible(&session, &game));
}

static void cabinet_freeplay(void) {
    clear();
    session.cabinet = true;
    session.cabinet_title_menu = true;
    session.cabinet_freeplay = true;
    ki_session_start_attract(&session);
    ki_session_cabinet_input(&session, 3, 0);
    assert(!step(false, false) && ki_session_attract(&session));
    assert(!session.credits && !session.cabinet_coin_serial);

    ki_session_cabinet_input(&session, 0, 1);
    assert(!step(false, false) && session.phase == KI_SESSION_TITLE);
    ki_session_cabinet_input(&session, 0, 2);
    assert(!step(false, false) && session.phase == KI_SESSION_SELECT);
    assert(!session.credits && session.input_player == 1);
    assert(ki_session_fight_side(&session, 0) == 1 && ki_session_cpu_mask(&session) == 1);

    pressed[1] = 16;
    assert(!step(false, false) && session.phase == KI_SESSION_CONFIRM);
    pressed[1] = 0;
    ready();
    held[0] = 16;
    held[1] = 32;
    assert(step(false, false) && output[0] == 0 && output[1] == 32);
    held[0] = held[1] = 0;

    game.combat.cpu_mask = 1;
    assert(ki_session_timeout_winner(&game, KI_SESSION_ARCADE) == 0);
    defeat(0);
    assert(!step(false, false) && session.phase == KI_SESSION_RESULT && session.winner == 0);
    assert(!step(true, false) && session.phase == KI_SESSION_LADDER && session.bout == 1);

    session.phase = KI_SESSION_CONTINUE;
    session.bout = 4;
    ki_session_cabinet_input(&session, 0, 2);
    assert(!step(false, false) && session.phase == KI_SESSION_SELECT);
    assert(session.continuing && session.bout == 4 && !session.credits);

    session.phase = KI_SESSION_GAME_OVER;
    ki_session_cabinet_input(&session, 0, 1);
    assert(!step(false, false) && session.phase == KI_SESSION_SELECT);
    assert(!session.continuing && !session.credits && session.input_player == 0);
}

static void qualification_notice(unsigned flags, const char *expected) {
    assert(!step(true, false) && session.phase == KI_SESSION_INITIALS);
    assert(session.record_flags == flags && ki_session_has_ladder_initials(&session));
    assert(!strcmp(session.pending_record.initials, expected));
    for (unsigned i = 0; i < 90 && session.phase == KI_SESSION_INITIALS; ++i) {
        assert(!session.initials_armed && !session.initial_remaining);
        assert(!step(false, false));
    }
    assert(session.phase == KI_SESSION_CONTINUE && session.submitted_record_flags == flags);
}

static void speed_records(void) {
    for (unsigned ports = 0; ports < 4; ++ports) {
        KiRecords records;
        clear();
        ki_records_init(&records);
        session.records = &records;
        start();
        session.speed_ports = ports;
        defeat(0);
        game.combat.vitals[0].score = 60000;
        game.combat.commands[0].best_combo = 12;
        game.combat.announcer.best_combo_amount[0] = 1234;
        assert(!step(false, false) && session.phase == KI_SESSION_RESULT);
        assert(!step(true, false));
        assert(session.record_flags & KI_RECORD_SCORE);
        assert(session.pending_record.score == 60000 && session.pending_record.amount == 1234);
        assert(session.pending_record.hits == (ports == 3 ? 0 : 12));
        assert(!!(session.record_flags & KI_RECORD_COMBO) == (ports != 3));
        assert(game.combat.commands[0].best_combo == 12);
    }
}

static void ladder_records(bool blank) {
    const char *expected = blank ? "   " : "ABC";
    KiRecords records;
    clear();
    ki_records_init(&records);
    session.records = &records;
    session.home_attract = true;
    start();

    defeat(1);
    game.combat.vitals[0].score = 60000;
    assert(!step(false, false) && session.phase == KI_SESSION_RESULT);
    assert(!step(false, false) && session.phase == KI_SESSION_INITIALS);
    assert(!step(false, false) && session.initials_armed);
    /* A single button accepts END. Attack chords enter ABC. */
    for (unsigned i = 0; i < (blank ? 1 : 3); ++i) {
        unsigned mask = blank ? 1 : (9u << i);
        held[0] = pressed[0] = mask << 4;
        assert(!step(false, false));
        held[0] = pressed[0] = 0;
        assert(!step(false, false));
    }
    for (unsigned i = 0; i < 29; ++i) {
        assert(!step(false, false));
    }
    assert(session.phase == KI_SESSION_LADDER && !strcmp(records.scores[0].initials, expected));

    memset(&game, 0, sizeof game);
    ready();
    defeat(0);
    game.combat.commands[0].best_combo = 12;
    assert(!step(false, false) && session.phase == KI_SESSION_RESULT);
    qualification_notice(KI_RECORD_COMBO, expected);
    assert(!strcmp(records.combos[session.characters[0]][0].initials, expected));
    assert(!step(true, false) && session.phase == KI_SESSION_SELECT && session.continuing);

    memset(&game, 0, sizeof game);
    start();
    defeat(0);
    game.combat.vitals[0].score = 70000;
    assert(!step(false, false) && session.phase == KI_SESSION_RESULT);
    qualification_notice(KI_RECORD_SCORE, expected);
    assert(records.scores[0].score == 70000 && !strcmp(records.scores[0].initials, expected));

    session.phase_ticks = KI_SESSION_CABINET_CONTINUE_TICKS - 1;
    assert(!step(false, false) && session.phase == KI_SESSION_GAME_OVER);
    assert(!step(true, false) && session.phase == KI_SESSION_SELECT && !session.continuing);
    memset(&game, 0, sizeof game);
    start();
    defeat(1);
    game.combat.vitals[0].score = 80000;
    assert(!step(false, false) && session.phase == KI_SESSION_RESULT);
    assert(!step(false, false) && session.phase == KI_SESSION_INITIALS);
    assert(!strcmp(session.pending_record.initials, "   "));
    printf("LADDER_RECORDS_PASS score combo continue fresh_ladder blank=%d\n", blank);
}

/* MAME: a versus winner qualifies for records and enters the initials with
 * their own controller. The loser's buttons do not type. */
static void versus_records(void) {
    static KiRecords records;
    for (unsigned winner = 0; winner < 2; ++winner) {
        const unsigned loser = winner ^ 1;
        clear();
        ki_records_init(&records);
        session.records = &records;
        session.mode = KI_SESSION_VERSUS;
        start();
        defeat(loser);
        game.combat.vitals[winner].score = 9999999;
        game.combat.vitals[loser].score = 9999998;
        assert(!step(false, false) && session.phase == KI_SESSION_RESULT);
        for (unsigned i = 0; i < 10 * KI_SESSION_SECOND && session.phase == KI_SESSION_RESULT;
             ++i) {
            step(false, false);
        }
        assert(session.phase == KI_SESSION_INITIALS && session.record_flags);
        assert(session.pending_record.score == 9999999 &&
               session.pending_record.character == session.characters[winner]);
        assert(!step(false, false) && session.initials_armed);
        /* Attack chord 9 picks A. */
        held[loser] = pressed[loser] = 9 << 4;
        assert(!step(false, false));
        held[loser] = pressed[loser] = 0;
        assert(!step(false, false) && session.initial_cursor == 0);
        held[winner] = pressed[winner] = 9 << 4;
        assert(!step(false, false));
        held[winner] = pressed[winner] = 0;
        assert(!step(false, false) && session.initial_cursor == 1 &&
               session.pending_record.initials[0] == 'A');
        assert(session.score[0] == 0 && session.score[1] == 0);
    }
    puts("VERSUS_RECORDS_PASS winner_initials both_sides loser_ignored scores_reset");
}

static void solo_colors(void) {
    clear();
    for (unsigned reverse = 0; reverse < 2; ++reverse) {
        for (unsigned i = 1; i <= 6; ++i) {
            held[0] = reverse ? 4 : 8;
            step(false, false);
            held[0] = 0;
            step(false, false);
            assert(session.palettes[0] == (reverse ? 6 - i : i % 6));
            assert(session.palettes[0] != session.palettes[1]);
        }
    }
    held[0] = 8;
    step(false, false);
    held[0] = 0;
    step(false, false);
    ki_session_join(&session, 0, held);
    assert(session.mode == KI_SESSION_VERSUS);
    assert(session.palettes[0] == 1 && session.palettes[1] == 0);
}

int main(void) {
    solo_colors();
    speed_records();
    ladder_records(false);
    ladder_records(true);
    versus_records();
    credits_skip();
    arcade_clock_timeout();
    cabinet_title_menu();
    cabinet_price();
    cabinet_records_wait();
    cabinet_freeplay();
    cabinet_challenge();
    selection_repeat();
    enhanced_selection();
    debug_ladder_jump();
    ladder_skip();
    ki_session_init(&session, KI_CHARACTER_EYEDOL, KI_CHARACTER_EYEDOL);
    assert(session.characters[0] == KI_CHARACTER_EYEDOL &&
           session.characters[1] == KI_CHARACTER_EYEDOL);
    ki_session_init(&session, KI_CHARACTER_COUNT, KI_CHARACTER_COUNT + 1);
    assert(session.characters[0] == 0 && session.characters[1] == 1);
    clear();
    session.mode = KI_SESSION_VERSUS;
    assert(session.palettes[0] == 0 && session.palettes[1] == 1);
    held[0] = 8;
    pressed[0] = 8;
    step(false, false);
    assert(session.palettes[0] == 0); /* release, not press */
    pressed[0] = 0;
    for (unsigned i = 0; i < 10; ++i) {
        step(false, false);
    }
    assert(session.palettes[0] == 0);
    held[0] = 0;
    step(false, false);
    assert(session.palettes[0] == 2); /* skip other player's1 */
    for (unsigned want = 3; want <= 6; ++want) {
        held[0] = 8;
        step(false, false);
        held[0] = 0;
        step(false, false);
        assert(session.palettes[0] == want % 6);
    }
    held[0] = 4;
    step(false, false);
    held[0] = 0;
    step(false, false);
    assert(session.palettes[0] == 5); /* reverse wrap */
    pressed[0] = 16;
    step(false, false);
    assert(session.phase == KI_SESSION_SELECT && session.confirmed[0] && !session.confirmed[1]);
    unsigned locked_character = session.characters[0];
    pressed[0] = 2;
    held[0] = 8;
    step(false, false);
    held[0] = 0;
    step(false, false);
    assert(session.characters[0] == locked_character &&
           session.palettes[0] == 5); /* locked choice remains */
    pressed[0] = 0;
    pressed[1] = 2;
    step(false, false);
    assert(session.characters[1] == KI_CHARACTER_EYEDOL); /* other player still chooses */
    step(false, false);
    assert(session.characters[1] == KI_CHARACTER_COMBO); /* Eyedol, then the wrap */
    pressed[1] = 16;
    assert(!step(false, false));
    assert(session.phase == KI_SESSION_CONFIRM);
    pressed[1] = 0;
    assert(!step(false, true));
    assert(session.phase == KI_SESSION_SELECT && !session.confirmed[0] && !session.confirmed[1]);
    assert(!step(true, false));
    assert(session.phase == KI_SESSION_CONFIRM); /* Enter locks both */
    ready();
    assert(session.characters[0] == 0 &&
           session.characters[1] == 0); /* same fighter, distinct colors */
    clear();
    assert(session.phase == KI_SESSION_SELECT);
    step(false, true);
    assert(session.phase == KI_SESSION_TITLE);
    pressed[0] = 4;
    step(false, false);
    session.mode = KI_SESSION_VERSUS;
    pressed[0] = 0;
    assert(ki_session_cpu_mask(&session) == 0);
    step(true, false);
    pressed[0] = 1;
    pressed[1] = 2;
    step(false, false);
    /* Both carousels pass Eyedol at the wrap. */
    assert(session.characters[0] == KI_CHARACTER_EYEDOL &&
           session.characters[1] == KI_CHARACTER_EYEDOL);
    pressed[0] = pressed[1] = 0;
    step(true, false);
    ready();
    held[0] = 16;
    held[1] = 512;
    assert(step(false, false));
    assert(output[0] == 16 && output[1] == 512);
    assert(ki_session_seconds(&session) == 99);
    session.clock_ticks = 58;
    step(false, false);
    assert(ki_session_seconds(&session) == 98);
    game.combat.freeze_ticks = 1;
    unsigned clock = session.clock_ticks;
    step(false, false);
    assert(session.clock_ticks == clock);
    game.combat.freeze_ticks = 0;
    game.combat.round_ticks = 110;
    step(false, false);
    assert(session.clock_ticks == clock);
    game.combat.round_ticks = 0;
    session.clock_ticks = 99 * KI_SESSION_SECOND;
    game.combat.vitals[0].life_q8 = game.combat.vitals[1].life_q8 = 0x7800;
    step(false, false);
    assert(session.phase == KI_SESSION_RESULT && session.winner == 2 && session.timed_out);
    assert(step(true, false) && session.reset_match);
    ready();
    step(false, true);
    assert(session.phase == KI_SESSION_SELECT);
    clear();
    step(true, false);
    for (unsigned i = 0; i < KI_SESSION_CONFIRM_TICKS; ++i) {
        step(false, false);
    }
    assert(session.phase == KI_SESSION_LADDER);
    assert(!step(false, true) && session.phase == KI_SESSION_SELECT && !session.reset_match);
    clear();
    session.mode = KI_SESSION_VERSUS;
    step(true, false);
    for (unsigned i = 0; i < KI_SESSION_CONFIRM_TICKS; ++i) {
        step(false, false);
    }
    assert(session.phase == KI_SESSION_VERSUS_MOVIE);
    assert(!step(false, true) && session.phase == KI_SESSION_SELECT && !session.reset_match);
    clear();
    start();
    held[0] = held[1] = 1023;
    pressed[0] = pressed[1] = 16;
    defeat(1);
    game.combat.finishing.result_owner = 9;
    game.combat.finishing.result_ticks = 240;
    game.combat.vitals[0].score = 1000;
    assert(!step(false, false) && session.phase == KI_SESSION_RESULT);
    for (unsigned ticks = 240; ticks > 60; --ticks) {
        game.combat.finishing.result_ticks = ticks;
        assert(step(true, false) && session.phase == KI_SESSION_RESULT && !session.reset_match);
        assert(output[0] == 0 && output[1] == 0 && session.bout == 0 && session.score[0] == 0);
    }
    game.combat.finishing.result_ticks = 60;
    game.combat.vitals[0].score = 101000;
    assert(!step(false, false) && session.phase == KI_SESSION_LADDER && !session.reset_match &&
           session.bout == 1 && session.score[0] == 0 && session.score[1] == 0);
    assert(game.combat.vitals[0].score == 101000);
    game.combat.finishing.result_owner = 0;
    game.combat.vitals[1].defeated = 0;
    held[0] = held[1] = pressed[0] = pressed[1] = 0;
    ready();
    defeat(0);
    step(false, false);
    step(true, false);
    assert(session.phase == KI_SESSION_CONTINUE && session.score[0] == 0);
    assert(step(true, false) && session.reset_match && session.score[0] == 0);
    step(false, true);
    assert(session.phase == KI_SESSION_SELECT);
    session.score[0] = 123456;
    step(true, false);
    assert(session.phase == KI_SESSION_CONFIRM && session.score[0] == 0);
    clear();
    session.mode = KI_SESSION_VERSUS;
    start();
    defeat(1);
    game.combat.vitals[0].score = 9000;
    step(false, false);
    /* MAME: the versus winner's score does not carry into the next bout. */
    assert(!step(false, false) && session.phase == KI_SESSION_VERSUS_CONTINUE &&
           !session.reset_match && session.score[0] == 0 && session.score[1] == 0);
    clear();
    start();
    defeat(1);
    game.combat.finishing.result_owner = 9;
    game.combat.finishing.result_ticks = 60;
    game.combat.finishing.delay = 1;
    step(false, false);
    assert(step(true, false) && session.phase == KI_SESSION_RESULT &&
           !session.reset_match); /* delayed finisher remains pending */
    clear();
    start();
    defeat(1);
    game.combat.finishing.result_owner = 0;
    step(false, false);
    for (unsigned i = 0; i < 4 * KI_SESSION_SECOND; ++i) {
        assert(step(true, false) && session.phase == KI_SESSION_RESULT && !session.reset_match);
        assert(output[0] == 0 && output[1] == 0);
    }
    game.combat.finishing.result_owner = 9;
    game.combat.finishing.result_ticks = 61;
    assert(step(true, false) && session.phase == KI_SESSION_RESULT && !session.reset_match);
    game.combat.finishing.result_ticks = 60;
    assert(!step(true, false) && session.phase == KI_SESSION_LADDER && !session.reset_match);
    /* Screen Punch publishes the result owner while the victim is still in its
     * foreground reaction. The handoff must work without a defeated flag. */
    clear();
    start();
    assert(session.characters[0] == KI_CHARACTER_COMBO);
    session.characters[1] = KI_CHARACTER_GLACIUS;
    game.combat.finishing.result_owner = 9;
    game.combat.finishing.result_ticks = 194;
    game.combat.finishing.delay = 29;
    game.combat.finishing.display = 1;
    assert(!step(false, false) && session.phase == KI_SESSION_RESULT && session.winner == 0 &&
           !session.timed_out);
    assert(step(true, false) && session.phase == KI_SESSION_RESULT && session.bout == 0);
    assert(output[0] == 0 && output[1] == 0);
    game.combat.finishing.delay = 0;
    game.combat.finishing.result_ticks = 61;
    assert(step(false, false) && session.phase == KI_SESSION_RESULT && session.bout == 0);
    game.combat.finishing.result_ticks = 60;
    assert(!step(false, false) && session.phase == KI_SESSION_VICTORY_MOVIE && session.bout == 0);
    assert(!step(true, false) && session.phase == KI_SESSION_LADDER && session.bout == 1);
    assert(!game.combat.vitals[1].defeated);
    /* Ultimate starts at timer 88. Even with confirm held, the victory cue
     * must wait for all 347 DCS frames plus two frames of decoder latency. */
    for (unsigned side = 0; side < 2; ++side) {
        clear();
        start();
        session.mode = KI_SESSION_VERSUS;
        game.combat.finishing.result_owner = 9 - side;
        game.combat.finishing.display = 1;
        game.combat.finishing.result_ticks = 123;
        assert(!step(false, false) && session.phase == KI_SESSION_RESULT);
        game.combat.announcer.count[side] = 103;
        unsigned elapsed = 0;
        while (session.phase == KI_SESSION_RESULT) {
            game.combat.announcer.timer[side] = game.combat.finishing.result_ticks - 35;
            bool advance = step(true, false);
            assert(advance == (game.combat.finishing.result_ticks > 60));
            if (advance) {
                --game.combat.finishing.result_ticks;
            }
            assert(++elapsed <= 160);
        }
        assert(session.phase == KI_SESSION_VICTORY_MOVIE && session.winner == side);
        assert(elapsed * 31250 >= 349 * 240 * KI_ARCADE_HZ);
    }
    /* An early Start cannot bypass scoring or spend a continue before the
     * countdown appears. On the countdown, only the losing port can reselect. */
    for (unsigned player = 0; player < 2; ++player) {
        const unsigned loser = player ^ 1;
        clear();
        session.mode = KI_SESSION_VERSUS;
        start();
        defeat(loser);
        game.combat.finishing.display = 1;
        game.combat.vitals[player].score = 12345;
        game.combat.finishing.result_ticks = 240;
        assert(!step(false, false) && session.phase == KI_SESSION_RESULT);
        ki_session_cabinet_input(&session, 0, 1u << loser);
        assert(step(true, false) && session.phase == KI_SESSION_RESULT && !session.reset_match);
        for (unsigned ticks = 239; ticks > 60; --ticks) {
            game.combat.finishing.result_ticks = ticks;
            assert(step(false, false) && session.phase == KI_SESSION_RESULT &&
                   !session.reset_match);
            assert(output[0] == 0 && output[1] == 0);
        }
        game.combat.finishing.result_ticks = 60;
        assert(!step(false, false) && session.phase == KI_SESSION_VICTORY_MOVIE &&
               !session.reset_match);
        assert(!step(true, false) && session.phase == KI_SESSION_VERSUS_CONTINUE &&
               !session.reset_match);
        ki_session_cabinet_input(&session, 0, 1u << player);
        assert(!step(true, false) && session.phase == KI_SESSION_VERSUS_CONTINUE &&
               session.phase_ticks == 1);
        unsigned fighter = session.characters[player], palette = session.palettes[player];
        ki_session_cabinet_input(&session, 0, 1u << loser);
        held[loser] = pressed[loser] = 16;
        /* The winner chooses again too: neither side starts locked. */
        assert(!step(false, false) && session.phase == KI_SESSION_SELECT &&
               !session.confirmed[player] && !session.confirmed[loser]);
        assert(!step(false, false) && session.phase == KI_SESSION_SELECT &&
               !session.confirmed[loser]);
        held[loser] = pressed[loser] = 0;
        assert(!step(false, false) && session.phase == KI_SESSION_SELECT);
        pressed[loser] = 16;
        assert(!step(false, false) && session.phase == KI_SESSION_SELECT &&
               session.confirmed[loser] && !session.confirmed[player]);
        pressed[loser] = 0;
        assert(!step(false, false) && session.phase == KI_SESSION_SELECT);
        pressed[player] = 16;
        assert(!step(false, false) && session.phase == KI_SESSION_CONFIRM);
        pressed[player] = 0;
        assert(session.characters[player] == fighter && session.palettes[player] == palette);
        assert(!session.score[player] && !session.score[loser]);
        ready();
        assert(ki_session_cpu_mask(&session) == 0 && session.mode == KI_SESSION_VERSUS);
    }
    /* Source27af0 branches: both human winner slots, display gate, CPU exclusion,
     * final-boss ending branch. Synthetic contexts, not natural match acceptance. */
    for (unsigned player = 0; player < 2; ++player) {
        clear();
        session.mode = KI_SESSION_VERSUS;
        start();
        defeat(1 - player);
        game.combat.finishing.display = 1;
        step(false, false);
        assert(!step(true, false) && session.phase == KI_SESSION_VICTORY_MOVIE &&
               session.winner == player && !session.reset_match);
        unsigned game_tick = game.simulation.tick,
                 duration = KI_MOVIE_VICTORY_FRAME_TICKS *
                            ki_movie_victory_frames(session.characters[player]);
        held[0] = held[1] = 1023;
        pressed[0] = pressed[1] = 0;
        for (unsigned i = 0; i < duration; ++i) {
            assert(!step(false, false));
            assert(output[0] == 0 && output[1] == 0);
            assert(game.simulation.tick == game_tick);
        }
        assert(session.phase == KI_SESSION_VERSUS_CONTINUE && !session.reset_match);
        unsigned fighter = session.characters[player], palette = session.palettes[player];
        held[0] = held[1] = 0;
        ki_session_ladder_init(&session, 0x1827u);
        session.bout = 4;
        unsigned opponent = session.opponents[4], rng = session.rng;
        session.phase_ticks = KI_SESSION_CABINET_CONTINUE_TICKS - 2;
        assert(!step(false, false) && session.phase == KI_SESSION_VERSUS_CONTINUE);
        assert(!step(false, false) && session.phase == KI_SESSION_LADDER &&
               session.mode == KI_SESSION_ARCADE);
        assert(session.input_player == player && session.characters[0] == fighter &&
               session.palettes[0] == palette);
        assert(session.characters[1] == opponent && session.rng == rng && session.bout == 4 &&
               !session.reset_match);
        ready();
        assert(ki_session_cpu_mask(&session) == (1u << (player ^ 1)) &&
               session.characters[1] == opponent);
    }
    clear();
    start();
    defeat(1);
    game.combat.finishing.display = 3;
    game.combat.vitals[0].score = 12345;
    step(false, false);
    assert(!step(true, false) && session.phase == KI_SESSION_VICTORY_MOVIE && session.bout == 0 &&
           session.score[0] == 0 && game.combat.vitals[0].score == 12345);
    pressed[1] = 16;
    assert(!step(false, false) && session.phase == KI_SESSION_VICTORY_MOVIE &&
           session.bout == 0); /* Losing slot cannot skip. */
    pressed[0] = 16;
    pressed[1] = 0;
    assert(!step(false, false) && session.phase == KI_SESSION_LADDER && session.bout == 1 &&
           !session.reset_match && session.score[0] == 0); /* Winner skips once, advances once. */
    clear();
    session.mode = KI_SESSION_VERSUS;
    start();
    defeat(0);
    game.combat.finishing.display = 3;
    step(false, false);
    for (unsigned i = 0; i < 3 * KI_SESSION_SECOND; ++i) {
        step(false, false);
    }
    assert(session.phase == KI_SESSION_VICTORY_MOVIE);
    assert(!step(true, false) && session.phase == KI_SESSION_VERSUS_CONTINUE &&
           !session.reset_match);
    assert(!step(false, true) && session.phase == KI_SESSION_SELECT && !session.reset_match);
    clear();
    start();
    defeat(1);
    game.combat.finishing.display = 3;
    step(false, false);
    step(true, false);
    assert(session.phase == KI_SESSION_VICTORY_MOVIE);
    assert(!step(false, true) && session.phase == KI_SESSION_SELECT && !session.reset_match);
    clear();
    start();
    defeat(0);
    game.combat.finishing.display = 3;
    step(false, false);
    step(true, false);
    assert(session.phase == KI_SESSION_CONTINUE);
    clear();
    start();
    session.bout = KI_SESSION_LADDER_BOUTS - 1;
    defeat(1);
    game.combat.finishing.display = 3;
    step(false, false);
    step(true, false);
    assert(session.phase == KI_SESSION_BOSS_MOVIE && session.bout == KI_SESSION_LADDER_BOUTS);
    for (unsigned i = 0; i < ki_boss_ticks(session.boss_movie_kind); ++i) {
        assert(!step(false, false));
    }
    assert(session.phase == KI_SESSION_ENDING_MOVIE);
    for (unsigned i = 0; i < ki_ending_ticks(session.characters[0]); ++i) {
        assert(!step(false, false));
    }
    assert(session.phase == KI_SESSION_CREDITS && session.bout == KI_SESSION_LADDER_BOUTS);
    for (unsigned i = 0; i < KI_CREDITS_TICKS; ++i) {
        assert(!step(false, false));
    }
    assert(session.phase == KI_SESSION_TITLE);
    /* Both source-selected boss lists, neutral clocks and skip ownership. */
    for (unsigned scene = 32; scene < 38; ++scene) {
        const KiEndingSceneInfo *clip = ki_ending_source_scene(scene);
        assert(clip && clip->cadence == 4);
    }
    for (unsigned kind = 0; kind < 2; ++kind) {
        clear();
        session.phase = KI_SESSION_RESULT;
        session.mode = KI_SESSION_ARCADE;
        session.bout = 10;
        session.winner = 0;
        game.combat.boss_death_kind = kind;
        game.combat.finishing.result_owner = 9;
        game.combat.finishing.result_ticks = 60;
        assert(!step(false, false) && session.phase == KI_SESSION_BOSS_MOVIE &&
               session.boss_movie_kind == kind);
        pressed[1] = 16;
        assert(!step(false, false) && session.phase == KI_SESSION_BOSS_MOVIE);
        pressed[1] = 0;
        for (unsigned i = 1; i < ki_boss_ticks(kind); ++i) {
            assert(!step(false, false));
            assert(output[0] == 0 && output[1] == 0);
        }
        assert(session.phase == KI_SESSION_ENDING_MOVIE && game.simulation.tick == 0);
        clear();
        session.phase = KI_SESSION_BOSS_MOVIE;
        session.boss_movie_kind = kind;
        pressed[0] = 16;
        assert(!step(false, false) && session.phase == KI_SESSION_ENDING_MOVIE &&
               !session.reset_match);
    }
    /* All character timelines, neutral freeze, both slot input ownership and cancel. */
    for (unsigned ch = 0; ch < 10; ++ch) {
        clear();
        session.characters[0] = ch;
        session.phase = KI_SESSION_ENDING_MOVIE;
        session.bout = 11;
        session.winner = 0;
        held[0] = held[1] = 1023;
        unsigned ticks = ki_ending_ticks(ch);
        assert(ticks > 500);
        for (unsigned i = 0; i < ticks; ++i) {
            assert(!step(false, false));
            assert(!session.reset_match && output[0] == 0 && output[1] == 0 && session.bout == 11);
            assert(session.phase == (i + 1 < ticks ? KI_SESSION_ENDING_MOVIE : KI_SESSION_CREDITS));
        }
        assert(game.simulation.tick == 0);
        play_arcade_credits();
        assert(session.phase == KI_SESSION_TITLE);
    }
    clear();
    session.phase = KI_SESSION_ENDING_MOVIE;
    pressed[1] = 16;
    assert(!step(false, false) && session.phase == KI_SESSION_ENDING_MOVIE);
    pressed[1] = 0;
    pressed[0] = 16;
    assert(!step(false, false) && session.phase == KI_SESSION_CREDITS && !session.reset_match);
    pressed[0] = 0;
    assert(!step(false, false) && session.phase == KI_SESSION_CREDITS);
    pressed[0] = 16;
    assert(!step(false, false) && session.phase == KI_SESSION_TITLE && !session.reset_match);
    clear();
    session.phase = KI_SESSION_ENDING_MOVIE;
    assert(!step(false, true) && session.phase == KI_SESSION_SELECT && !session.reset_match);
    clear();
    const unsigned order[] = {0, 3, 5, 6, 4, 7, 2, 8, 9, 1, KI_CHARACTER_EYEDOL};
    for (unsigned i = 1; i <= 11; ++i) {
        pressed[0] = 2;
        step(false, false);
        assert(session.characters[0] == order[i % 11]);
    }
    pressed[0] = 0;
    start();
    defeat(1);
    step(false, false);
    assert(session.phase == KI_SESSION_RESULT && session.winner == 0);
    assert(ki_session_cpu_mask(&session) == 2);
    assert(!step(true, false) && session.phase == KI_SESSION_LADDER && session.bout == 1 &&
           session.characters[1] == session.opponents[1] && !session.reset_match);
    for (unsigned bout = 1; bout < KI_SESSION_LADDER_BOUTS - 1; ++bout) {
        game.combat.vitals[1].defeated = 0;
        ready();
        defeat(1);
        step(false, false);
        step(true, false);
    }
    assert(session.phase == KI_SESSION_LADDER && session.bout == KI_SESSION_LADDER_BOUTS - 1);
    assert(session.characters[1] == KI_CHARACTER_EYEDOL && !session.reset_match);
    game.combat.vitals[1].defeated = 0;
    ready();
    defeat(0);
    step(false, false);
    assert(session.phase == KI_SESSION_RESULT && session.winner == 1);
    step(true, false);
    assert(session.phase == KI_SESSION_CONTINUE);
    assert(step(true, false) && session.reset_match &&
           session.bout == KI_SESSION_LADDER_BOUTS - 1 &&
           session.characters[1] == KI_CHARACTER_EYEDOL);
    game.combat.vitals[0].defeated = 0;
    ready();
    defeat(1);
    step(false, false);
    assert(session.phase == KI_SESSION_RESULT && session.winner == 0);
    step(true, false);
    assert(session.phase == KI_SESSION_BOSS_MOVIE);
    play_arcade_ending_with_input(KI_SESSION_BOSS_MOVIE, ki_boss_ticks(session.boss_movie_kind));
    play_arcade_ending_with_input(KI_SESSION_ENDING_MOVIE, ki_ending_ticks(session.characters[0]));
    play_arcade_credits();
    assert(session.phase == KI_SESSION_TITLE);
    clear();
    session.cabinet = true;
    session.phase = KI_SESSION_CREDITS;
    session.bout = KI_SESSION_LADDER_BOUTS;
    session.winner = 0;
    session.phase_ticks = KI_CREDITS_TICKS - 1;
    assert(!step(false, false) && session.phase == KI_SESSION_TITLE && session.phase_ticks == 0);
    for (unsigned i = 0; i < 60; ++i) {
        assert(!step(false, false) && session.phase == KI_SESSION_TITLE);
    }
    assert(!session.credits && session.phase_ticks == 60);
    ki_session_cabinet_input(&session, 1, 1);
    assert(!step(false, false) && session.phase == KI_SESSION_SELECT && !session.credits);
    pressed[0] = 16;
    assert(!step(false, false) && session.phase == KI_SESSION_CONFIRM && session.bout == 0);
    clear();
    start();
    defeat(0);
    step(false, false);
    step(true, false);
    assert(session.phase == KI_SESSION_CONTINUE);
    assert(step(true, false) && session.reset_match && session.bout == 0);
    game.combat.vitals[0].defeated = 0;
    ready();
    defeat(0);
    step(false, false);
    step(true, false);
    for (unsigned i = 0; i < 10 * KI_SESSION_SECOND; ++i) {
        step(false, false);
    }
    assert(session.phase == KI_SESSION_GAME_OVER);
    for (unsigned i = 0; i < 3 * KI_SESSION_SECOND; ++i) {
        step(false, false);
    }
    assert(session.phase == KI_SESSION_TITLE);
    clear();
    start();
    session.clock_ticks = 99 * KI_SESSION_SECOND;
    game.combat.vitals[0].life_q8 = 10;
    game.combat.vitals[1].life_q8 = 200;
    game.combat.vitals[1].second_bar = 1;
    step(false, false);
    assert(session.winner == 0); /* two bars beat one */
    for (unsigned score = 0; score <= 100; score += 100) {
        clear();
        session.mode = KI_SESSION_VERSUS;
        session.phase = KI_SESSION_FIGHT;
        session.clock_ticks = 99 * KI_SESSION_SECOND;
        game.combat.vitals[0].life_q8 = game.combat.vitals[1].life_q8 = 100;
        game.combat.vitals[1].score = score;
        assert(!step(false, false) && session.timed_out && session.winner == (score != 0));
    }
    clear();
    start();
    game.simulation.fighters[1].x_q8 = 200 * 256;
    game.simulation.fighters[0].x_q8 = 100 * 256;
    for (unsigned i = 0; i < 700; ++i) {
        assert(step(false, false));
        assert(output[1] < 1024);
        assert(output[0] == 0);
    }
    assert(game.combat.vitals[0].life_q8 == 0); /* CPU never writes actor/health state */
    normal_external_arcade();
    printf("SESSION_RESULT selection release_colors independent_locks confirmation_cancel "
           "same_fighter versus timer freeze bars win progression loss retry expiry restart "
           "result_neutral_clock score_bout_reset score_retry_reset new_game_reset versus_reset "
           "delayed_finisher late_result_owner victory_both_winners display_gate cpu_exclusion "
           "final_boss_branch victory_neutral_duration ending_all10_timelines ending_freeze "
           "held_input_no_skip ending_skip_owner ending_cancel skip_once versus_loser_continue "
           "versus_countdown_expiry cancel cpu_inputs passed characters=%u\n",
           KI_REGULAR_CHARACTER_COUNT);
}
