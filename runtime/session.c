/* Advances the session through attract, selection, fights, and post-fight screens. */
#include "session.h"
#include "movie.h"
#include "ending.h"
#include "attract.h"
#include "records_ui.h"
#include "build/generated/records_ui_data.h"
#if __has_include("build/generated/portrait_timing.h")
#include "build/generated/portrait_timing.h"
#else
#define KI_PORTRAIT_TIMING_AVAILABLE 0
#endif
#include "core/stages.h"
#include <math.h>
#include <string.h>

/* Native session flow: selection -> ladder/versus -> match -> result/media.
 * KiGame still owns combat. A phase handler returns true only when the host
 * should advance that match, including neutral ticks during READY and RESULT.
 * Keep input filtering before dispatch and preserve each owner's tick order. */
enum {
    INPUT_LEFT = 1,
    INPUT_RIGHT = 2,
    INPUT_UP = 4,
    INPUT_DOWN = 8,
    INPUT_ATTACKS = 0x3f0,
    INPUT_HORIZONTAL = INPUT_LEFT | INPUT_RIGHT,
    SELECTION_REPEAT_TICKS = 12, /* 46 pixels per portrait at 4 pixels per tick. */
    RESULT_HANDOFF_TICKS = 60,
    PAID_RECORDS_PASSES = 80,
    FULL_LIFE_Q8 = 0x7800
};

/* Original carousel order; native character IDs differ from source cursors.
 * Only the first eight entries are shuffled for the arcade ladder. */
static const unsigned CHARACTER_CAROUSEL[] = {
    KI_CHARACTER_COMBO,  KI_CHARACTER_JAGO,    KI_CHARACTER_THUNDER,   KI_CHARACTER_GLACIUS,
    KI_CHARACTER_ORCHID, KI_CHARACTER_CINDER,  KI_CHARACTER_SABREWULF, KI_CHARACTER_RIPTOR,
    KI_CHARACTER_SPINAL, KI_CHARACTER_FULGORE, KI_CHARACTER_EYEDOL};

/* Phase transitions and the source-derived ladder. */
static void enter_phase(KiSession *session, KiSessionPhase session_phase) {
    if (session_phase == KI_SESSION_LADDER || session_phase == KI_SESSION_SELECT) {
        session->portrait_long = 0;
        session->portrait_press = session->portrait_skip = false;
        session->portrait_held[0] = session->portrait_held[1] = 0;
        session->breaker_ports = 0;
        session->speed_ports = 0;
    }
    session->continue_wait = 0;
    session->phase = session_phase;
    session->phase_ticks = 0;
}

uint32_t ki_session_next_ladder_random(const KiSession *session) {
    /* 259b0: signed lw/64-bit shifts, then low32 store. Explicit sign bit avoids
     * implementation-defined signed shifts; bit32 drops only at the final store. */
    uint32_t shifted = (session->rng >> 1) | (session->rng & 0x80000000u);
    shifted ^= session->rng << 12;
    return shifted ^ (shifted >> 20);
}

static uint32_t ladder_random(KiSession *session) {
    return session->rng = ki_session_next_ladder_random(session);
}

void ki_session_ladder_init(KiSession *session, uint32_t seed) {
    session->ladder_initials[0] = 0;
    unsigned slots[8];
    for (unsigned i = 0; i < 8; ++i) {
        slots[i] = 8;
    }
    session->rng = seed;
    for (unsigned i = 0; i < 8; ++i) {
        unsigned empty_slots_to_skip = (ladder_random(session) & 0xffff) % (8 - i);
        unsigned slot = 0;
        while (slot < 8) {
            if (slots[slot] == 8) {
                if (!empty_slots_to_skip) {
                    break;
                }
                --empty_slots_to_skip;
            }
            ++slot;
        }
        slots[slot] = i;
    }
    for (unsigned i = 0; i < 8; ++i) {
        session->opponents[i] = CHARACTER_CAROUSEL[slots[i]];
    }
    for (unsigned i = 8; i < KI_SESSION_LADDER_BOUTS; ++i) {
        session->opponents[i] = CHARACTER_CAROUSEL[i];
    }
}

unsigned ki_session_arena(unsigned character, unsigned variant) {
    /* Original00490..004f4 CPU-character path and four-byte rows at0e528.
     * Eyedol's bit1 selects14 or20; all ten regular rows are invariant. */
    static const unsigned arenas[] = {
        KI1_STAGE_BOXING_GYM,      KI1_STAGE_INDUSTRIAL_WAREHOUSE, KI1_STAGE_CASTLE_INTERIOR,
        KI1_STAGE_TIGER_SHRINE,    KI1_STAGE_CHICAGO_ROOFTOP,      KI1_STAGE_CANYON,
        KI1_STAGE_MOUNTAIN_TEMPLE, KI1_STAGE_DESERT_ROOFTOP,       KI1_STAGE_ALTAR,
        KI1_STAGE_CASTLE_ROOFTOP,  KI1_STAGE_LAVA_BRIDGE};
    return character == KI_CHARACTER_EYEDOL && (variant & 2) ? KI1_STAGE_COLISEUM
                                                             : arenas[character];
}

/* User-authored Enhanced pools: content/enhanced-stage-assignments.json.
 * Empty bonus-stage assignments are excluded. Original arena IDs remain separate
 * for the reference ladder; keys resolve through the modern stage catalog. */
const char *ki_session_enhanced_arena(unsigned character, uint32_t draw) {
    static const char *const pools[KI_CHARACTER_COUNT][4] = {
        [KI_CHARACTER_COMBO] = {"gym", "ki2-7"},
        [KI_CHARACTER_FULGORE] = {"catwalk", "ki2-15"},
        [KI_CHARACTER_SABREWULF] = {"castle", "ruins", "ki2-0"},
        [KI_CHARACTER_JAGO] = {"temple", "ki2-5"},
        [KI_CHARACTER_ORCHID] = {"street", "stage7", "ki2-4"},
        [KI_CHARACTER_THUNDER] = {"canyon", "ki2-11"},
        [KI_CHARACTER_GLACIUS] = {"glacius", "statue", "ki2-3"},
        [KI_CHARACTER_CINDER] = {"stage8", "ki2-8"},
        [KI_CHARACTER_RIPTOR] = {"factory", "ki2-1"},
        [KI_CHARACTER_SPINAL] = {"skull", "stage6", "ki2-12", "ki2-10"},
        [KI_CHARACTER_EYEDOL] = {"lava", "reactor", "ki2-6"},
    };
    if (character >= KI_CHARACTER_COUNT) {
        return NULL;
    }
    unsigned count = 0;
    while (count < 4 && pools[character][count]) {
        ++count;
    }
    return count ? pools[character][draw % count] : NULL;
}

static uint32_t stage_random(KiSession *session) {
    /* Independent host policy: stage choices never consume the ladder/CPU RNG. */
    uint32_t value = session->stage_rng;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    return session->stage_rng = value;
}

static void ensure_ladder(KiSession *session) {
    unsigned seen = 0;
    for (unsigned i = 0; i < KI_SESSION_LADDER_BOUTS; ++i) {
        unsigned character = session->opponents[i];
        if (character >= KI_SESSION_LADDER_BOUTS || (seen & (1u << character))) {
            ki_session_ladder_init(session, session->rng);
            return;
        }
        seen |= 1u << character;
    }
}

unsigned ki_session_debug_ladder_opponent(const KiSession *session, unsigned bout) {
    if (!session || bout >= KI_SESSION_LADDER_BOUTS) {
        return KI_SESSION_LADDER_BOUTS;
    }
    KiSession preview = *session;
    ensure_ladder(&preview);
    return preview.opponents[bout];
}

bool ki_session_debug_jump_ladder(KiSession *session, unsigned bout) {
    if (!session || session->mode != KI_SESSION_ARCADE || session->fixed_arena ||
        bout >= KI_SESSION_LADDER_BOUTS) {
        return false;
    }
    ensure_ladder(session);
    session->breaker_ports = 0;
    session->speed_ports = 0;
    session->bout = bout;
    session->characters[1] = session->opponents[bout];
    session->confirmed[0] = session->confirmed[1] = 1;
    session->selection_held[0] = session->selection_held[1] = 0;
    session->wake_held[0] = session->wake_held[1] = 0;
    session->coin_edges = session->start_edges = 0;
    session->idle_ticks = 0;
    session->continuing = session->draw_rematch = false;
    session->boss_movie_kind = 0;
    session->attract_volume = 255;
    session->attract_fading = session->attract_records_shortcut = false;
    session->records = NULL;
    session->reset_match = false;
    /* Let the next ordinary host tick initialize arena, full life, palettes,
     * original CPU/difficulty and stage audio through the existing reset path. */
    enter_phase(session, KI_SESSION_MATCH_LOAD);
    session->phase_ticks = KI_SESSION_LOAD_TICKS - 1;
    return true;
}

static void begin_bout(KiSession *session) {
    session->continuing = session->draw_rematch = false;
    session->arena_key = NULL;
    if (session->mode == KI_SESSION_ARCADE) {
        session->characters[1] = session->opponents[session->bout];
        if (!session->fixed_arena) {
            session->arena = ki_session_arena(session->characters[1], ladder_random(session));
            if (session->enhanced) {
                session->arena_key =
                    ki_session_enhanced_arena(session->characters[1], stage_random(session));
            }
        }
    }
    session->fight_ticks = session->clock_ticks = 0;
    session->winner = 2;
    session->records_checked = false;
    session->record_flags = 0;
    session->reset_match = true;
    enter_phase(session, KI_SESSION_READY);
}

static void show_ladder(KiSession *session) {
    session->characters[1] = session->opponents[session->bout];
    session->ladder_scroll = (KI_SESSION_LADDER_BOUTS - session->bout) * 56;
    session->ladder_hold = 30;
    enter_phase(session, KI_SESSION_LADDER);
}

void ki_session_init(KiSession *session, unsigned p1, unsigned p2) {
    memset(session, 0, sizeof(*session));
    session->characters[0] = p1 < KI_CHARACTER_COUNT ? p1 : 0;
    session->characters[1] = p2 < KI_CHARACTER_COUNT ? p2 : 1;
    session->palettes[1] = 1;
    session->winner = 2;
    session->rng = 0x4b494d56;
    session->stage_rng = 0x4b495354;
    enter_phase(session, KI_SESSION_SELECT);
}

void ki_session_init_arcade(KiSession *session, unsigned human) {
    ki_session_init(session, human, KI_CHARACTER_FULGORE);
}

unsigned ki_session_seconds(const KiSession *session) {
    unsigned elapsed = session->clock_ticks / KI_SESSION_SECOND;
    return elapsed < KI_SESSION_TIME ? KI_SESSION_TIME - elapsed : 0;
}

unsigned ki_session_fight_side(const KiSession *session, unsigned slot) {
    return slot < 2 && session->mode == KI_SESSION_ARCADE && !ki_session_attract(session)
               ? slot ^ session->input_player
               : slot;
}

unsigned ki_session_cpu_mask(const KiSession *session) {
    if (ki_session_attract(session)) {
        if ((session->cabinet || session->home_attract) &&
            session->phase == KI_SESSION_ATTRACT_DEMO) {
            return 3;
        }
        return 0; /* Movie/records phases have no active CPU fighters. */
    }
    return session->mode == KI_SESSION_ARCADE ? 1u << ki_session_fight_side(session, 1) : 0;
}

const char *ki_session_phase_name(KiSessionPhase session_phase) {
    static const char *names[] = {[KI_SESSION_TITLE] = "title",
                                  [KI_SESSION_SELECT] = "select",
                                  [KI_SESSION_READY] = "ready",
                                  [KI_SESSION_FIGHT] = "fight",
                                  [KI_SESSION_RESULT] = "result",
                                  [KI_SESSION_CONTINUE] = "continue",
                                  [KI_SESSION_GAME_OVER] = "game-over",
                                  [KI_SESSION_COMPLETE] = "complete",
                                  [KI_SESSION_CONFIRM] = "selection-confirm",
                                  [KI_SESSION_LADDER] = "ladder",
                                  [KI_SESSION_VERSUS_MOVIE] = "versus-movie",
                                  [KI_SESSION_VICTORY_MOVIE] = "victory-movie",
                                  [KI_SESSION_ENDING_MOVIE] = "ending-movie",
                                  [KI_SESSION_MATCH_LOAD] = "match-load",
                                  [KI_SESSION_CREDITS] = "credits",
                                  [KI_SESSION_BOSS_MOVIE] = "boss-movie",
                                  [KI_SESSION_ATTRACT_MOVIE] = "attract-movie",
                                  [KI_SESSION_ATTRACT_DEMO] = "attract-demo",
                                  [KI_SESSION_INITIALS] = "initials",
                                  [KI_SESSION_ATTRACT_RECORDS] = "attract-records",
                                  [KI_SESSION_VERSUS_CONTINUE] = "versus-continue"};
    return (unsigned)session_phase < sizeof(names) / sizeof(*names) ? names[session_phase]
                                                                    : "invalid";
}

void ki_session_set_enhanced(KiSession *session, bool enhanced) {
    session->enhanced = enhanced;
}

/* Every carousel includes Eyedol after Fulgore. */
static unsigned selection_cursor(unsigned character) {
    unsigned count = KI_CHARACTER_COUNT;
    unsigned cursor = 0;
    while (cursor < count && CHARACTER_CAROUSEL[cursor] != character) {
        ++cursor;
    }
    return cursor;
}

static unsigned next_character(unsigned character, int direction) {
    return CHARACTER_CAROUSEL[(selection_cursor(character) + KI_CHARACTER_COUNT + direction) %
                              KI_CHARACTER_COUNT];
}

unsigned ki_session_palette_next(unsigned color, unsigned other, int direction) {
    unsigned next = (color + 6 + direction) % 6;
    if (next == other) {
        next = (next + 6 + direction) % 6;
    }
    return next;
}

static void show_selection(KiSession *session) {
    session->confirmed[0] = session->confirmed[1] = 0;
    session->selection_held[0] = session->selection_held[1] = 0;
    memset(session->spin, 0, sizeof session->spin);
    session->selection_repeat[0] = session->selection_repeat[1] = 0;
    session->welcome_ticks[0] = session->welcome_ticks[1] = 0;
    enter_phase(session, KI_SESSION_SELECT);
}

bool ki_session_can_join(const KiSession *session, unsigned human_port, unsigned starts) {
    if (session->mode != KI_SESSION_ARCADE || !(starts & (1u << ((human_port & 1) ^ 1)))) {
        return false;
    }
    switch (session->phase) {
    case KI_SESSION_SELECT:
    case KI_SESSION_CONFIRM:
    case KI_SESSION_LADDER:
    case KI_SESSION_READY:
    case KI_SESSION_FIGHT:
        return true;
    default:
        return false;
    }
}

void ki_session_join(KiSession *session, unsigned human_port, const unsigned held[2]) {
    /* Preserve an interrupted ladder. Fresh selection has yet to draw one. */
    if (session->phase == KI_SESSION_SELECT && !session->continuing) {
        session->bout = 0;
        memset(session->opponents, 0, sizeof session->opponents);
    }
    if (human_port == 1) {
        unsigned character = session->characters[0], palette = session->palettes[0];
        session->characters[0] = session->characters[1];
        session->characters[1] = character;
        session->palettes[0] = session->palettes[1];
        session->palettes[1] = palette;
    }
    session->mode = KI_SESSION_VERSUS;
    session->fight_ticks = session->clock_ticks = session->idle_ticks = 0;
    session->score[0] = session->score[1] = 0;
    session->winner = 2;
    session->continuing = session->reset_match = false;
    session->wake_held[0] = held[0];
    session->wake_held[1] = held[1];
    show_selection(session);
    /* Original23fd0 gives the challenger's side 120 ticks of WELCOME. */
    session->welcome_ticks[(human_port & 1) ^ 1] = KI_SESSION_WELCOME_TICKS;
}

static void restart_selection(KiSession *session, const unsigned held[2], bool continuing) {
    show_selection(session);
    for (unsigned p = 0; p < 2; ++p) {
        session->wake_held[p] = held[p];
    }
    session->continuing = continuing;
    session->score[0] = session->score[1] = 0;
}

static bool arcade_completed(const KiSession *session) {
    return session->mode == KI_SESSION_ARCADE && session->winner == 0 &&
           session->bout == KI_SESSION_LADDER_BOUTS;
}

static void submit_record(KiSession *session) {
    session->submitted_record_flags = ki_records_submit(session->records, &session->pending_record);
    session->record_flags = 0;
}

static void advance_after_result(KiSession *session) {
    /* 276A8/2779C: the final human win runs boss movies and ending/credits
     * before records input. Keep the qualified record pending across them. */
    bool arcade_win = session->mode == KI_SESSION_ARCADE && session->winner == 0;
    if (arcade_win && session->bout == KI_SESSION_LADDER_BOUTS - 1) {
        ++session->bout;
        if (session->records && session->characters[0] < KI_RECORD_CHARACTERS) {
            const unsigned bit = 1u << session->characters[0];
            if (!(session->records->arcade_clears & bit)) {
                session->records->arcade_clears |= bit;
                session->records->dirty = true;
            }
        }
        enter_phase(session, KI_SESSION_BOSS_MOVIE);
        return;
    }
    /* Original27af0 victory presentation precedes282d8 initials input. */
    if (session->record_flags) {
        session->initial_cursor = session->initial_draw_cursor = 0;
        session->initial_grid_x = session->initial_draw_x = 6;
        session->initial_grid_y = session->initial_draw_y = 3;
        session->initial_blink = session->initial_completion = session->initial_draw_completion =
            session->initial_attacks = 0;
        session->initial_remaining = 900;
        session->initials_armed = false;
        if (ki_session_has_ladder_initials(session)) {
            /* Show the qualification labels without reopening the letter grid. */
            memcpy(session->pending_record.initials, session->ladder_initials, 4);
            session->initial_remaining = 0;
            session->initial_completion = session->initial_draw_completion = 90;
        } else {
            memcpy(session->pending_record.initials, "   ", 4);
        }
        enter_phase(session, KI_SESSION_INITIALS);
        return;
    }
    if (arcade_completed(session)) {
        session->idle_ticks = 0;
        enter_phase(session, KI_SESSION_TITLE);
        return;
    }
    if (session->mode == KI_SESSION_VERSUS) {
        if (session->winner < 2) {
            enter_phase(session, KI_SESSION_VERSUS_CONTINUE);
        } else {
            show_selection(session);
        }
    } else if (session->winner == 0) {
        if (++session->bout < KI_SESSION_LADDER_BOUTS) {
            show_ladder(session);
        } else {
            enter_phase(session, KI_SESSION_BOSS_MOVIE);
        }
    } else {
        enter_phase(session, KI_SESSION_CONTINUE);
    }
}

static unsigned remaining_life_q8(const KiVitalState *vital) {
    return vital->life_q8 + (vital->second_bar ? 0 : FULL_LIFE_Q8);
}

void ki_session_activity(KiSession *session) {
    session->idle_ticks = 0;
}

void ki_session_start_attract(KiSession *session) {
    session->continuing = false;
    for (unsigned player = 0; player < 2; ++player) {
        session->attract_saved_characters[player] = session->characters[player];
        session->attract_saved_palettes[player] = session->palettes[player];
    }
    session->idle_ticks = 0;
    session->attract_cycle = 0;
    session->attract_demos = session->attract_resume_tick = 0;
    session->attract_volume = 255;
    session->attract_volume_ticks = 0;
    session->attract_fading = false;
    session->attract_records_shortcut = false;
    session->attract_records_from_title = false;
    enter_phase(session, session->home_attract && !session->attract_media_available
                             ? KI_SESSION_ATTRACT_RECORDS
                             : KI_SESSION_ATTRACT_MOVIE);
}

static void restore_attract_players(KiSession *session, const unsigned held[2]) {
    session->attract_records_shortcut = false;
    session->attract_records_from_title = false;
    for (unsigned player = 0; player < 2; ++player) {
        session->characters[player] = session->attract_saved_characters[player];
        session->palettes[player] = session->attract_saved_palettes[player];
        session->wake_held[player] =
            held[session->cabinet ? player ^ session->input_player : player];
    }
    session->idle_ticks = 0;
}

static void exit_attract(KiSession *session, const unsigned held[2]) {
    restore_attract_players(session, held);
    show_selection(session);
    session->reset_match = true;
}

void ki_session_cabinet_input(KiSession *session, unsigned coins, unsigned starts) {
    session->coin_edges |= coins & 3;
    session->start_edges |= starts & 3;
}

/* Selection and the pre-fight presentation sequence. */
/* 2455c..24614: Up held on a Start edge. Draw from the low byte and retry
 * the previous pick up to ten draws. The port includes Eyedol in the pool. */
static void start_spin(KiSession *session, unsigned player) {
    static const uint8_t duration[] = {77, 80, 85, 88, 90, 97, 100, 105, 110, 113, 115};
    unsigned side = ki_session_fight_side(session, player);
    unsigned target = 0;
    for (unsigned i = 0; i < 10; ++i) {
        target = (ladder_random(session) & 255) % KI_CHARACTER_COUNT;
        if (CHARACTER_CAROUSEL[target] + 1 != session->previous_pick[side]) {
            break;
        }
    }
    unsigned start = selection_cursor(session->characters[player]);
    unsigned distance = (start + KI_CHARACTER_COUNT - target) % KI_CHARACTER_COUNT;
    session->spin[player] = (KiSelectionSpin){
        .start = start, .steps = 2 * KI_CHARACTER_COUNT + distance, .duration = duration[distance]};
    session->selection_repeat[player] = 0;
}

/* Integrate the arcade's 24a48 cosine speed curve over two turns plus
 * the remaining portraits, so the eleven-slot carousel lands exactly. */
static void step_spin(KiSession *session, unsigned player) {
    KiSelectionSpin *spin = &session->spin[player];
    float t = (float)++spin->elapsed / spin->duration;
    const float turn = 6.2831853f;
    float progress = t - (2.0f / 3.0f) * sinf(turn * t) / turn;
    int pixels = (int)(progress * spin->steps * 46 + 0.5f);
    unsigned steps = (pixels + 23) / 46;
    spin->offset = (int)steps * 46 - pixels;
    unsigned cursor =
        (spin->start + KI_CHARACTER_COUNT - steps % KI_CHARACTER_COUNT) % KI_CHARACTER_COUNT;
    session->characters[player] = CHARACTER_CAROUSEL[cursor];
    if (spin->elapsed == spin->duration) {
        spin->duration = 0;
        session->confirmed[player] = 1;
    }
}

static void step_selection(KiSession *session, const unsigned held[2], const unsigned pressed[2],
                           unsigned starts, bool confirm) {
    for (unsigned player = 0; player < (session->mode == KI_SESSION_VERSUS ? 2u : 1u); ++player) {
        unsigned previous = session->selection_held[player];
        unsigned released = previous & ~held[player];
        session->selection_held[player] = held[player];
        if (session->confirmed[player]) {
            session->selection_repeat[player] = 0;
            continue;
        }
        bool start = (starts & (1u << player)) != 0;
        if (!session->spin[player].duration && start && (held[player] & INPUT_UP)) {
            start_spin(session, player);
        }
        if (session->spin[player].duration) {
            step_spin(session, player);
            continue;
        }
        unsigned horizontal = held[player] & INPUT_HORIZONTAL;
        unsigned move = pressed[player] & INPUT_HORIZONTAL;
        unsigned *repeat = &session->selection_repeat[player];
        /* Only a fresh press arms repeat, including when a picker assigns
         * the same controller to the next slot. */
        if (horizontal != (previous & INPUT_HORIZONTAL)) {
            *repeat = 0;
        }
        if (*repeat) {
            --*repeat;
            if (!*repeat && !move) {
                move = horizontal;
            }
        }
        if (move == INPUT_LEFT || move == INPUT_RIGHT) {
            session->characters[player] =
                next_character(session->characters[player], move == INPUT_LEFT ? -1 : 1);
            *repeat = move == horizontal ? SELECTION_REPEAT_TICKS : 0;
        }
        if (released & (INPUT_DOWN | INPUT_UP)) {
            /* Only a second human reserves a color. Keep the CPU distinct for
             * mirror matches and for a challenger joining during selection. */
            const bool solo = session->mode == KI_SESSION_ARCADE;
            const unsigned other = solo ? 6 : session->palettes[1 - player];
            const int direction = (released & INPUT_DOWN) ? 1 : -1;
            session->palettes[player] =
                ki_session_palette_next(session->palettes[player], other, direction);
            if (solo) {
                session->palettes[1] = session->palettes[0] == 1 ? 0 : 1;
            }
        }
        if (confirm || start || (pressed[player] & INPUT_ATTACKS)) {
            session->confirmed[player] = 1;
        }
    }
    if (session->mode == KI_SESSION_ARCADE && session->confirmed[0]) {
        session->confirmed[1] = 1;
    }
    if (session->confirmed[0] && session->confirmed[1]) {
        for (unsigned p = 0; p < (session->mode == KI_SESSION_VERSUS ? 2u : 1u); ++p) {
            session->previous_pick[ki_session_fight_side(session, p)] = session->characters[p] + 1;
        }
        if (!session->continuing) {
            session->score[0] = session->score[1] = 0;
        }
        if (session->mode == KI_SESSION_ARCADE && !session->continuing) {
            session->bout = 0;
            ki_session_ladder_init(session, session->rng);
        }
        enter_phase(session, KI_SESSION_CONFIRM);
    }
}

/* Mirroring adds two cycles to the decoder and removes two on
 * return from the name draw. The combined duration is symmetric. */
static const uint64_t *portrait_timing(const KiSession *s) {
#if KI_PORTRAIT_TIMING_AVAILABLE
    unsigned a = s->characters[0], b = s->characters[1];
    if (a < KI_CHARACTER_COUNT && b < KI_CHARACTER_COUNT) {
        unsigned lo = a < b ? a : b, hi = a < b ? b : a;
        return ki_portrait_timing[hi * (hi + 1) / 2 + lo];
    }
#else
    (void)s;
#endif
    return NULL;
}

static unsigned portrait_span(const KiSession *s, unsigned i) {
    const uint64_t *timing = portrait_timing(s);
    return 2 + ((s->portrait_long >> i) & 1) +
           (s->portrait_long && timing && ((timing[1] >> i) & 1));
}

static void step_ladder(KiSession *session, bool skip, bool arcade_clock) {
    /* Original selection loop2b3cc..2b3ec exits straight to2b6b8 on
     * button confirmation, bypassing both the column and versus decoders.
     * Use fresh presses so the character-lock button cannot skip by holding. */
    if (skip) {
        enter_phase(session, KI_SESSION_MATCH_LOAD);
        return;
    }
    ++session->phase_ticks;
    /* Update on simulation ticks, never draw calls: sparse/headless and window
     * execution must have the same flow. Original media/load hold remains open. */
    if (session->ladder_scroll > 0) {
        session->ladder_scroll -= 4;
    } else if (--session->ladder_hold == 0) {
        enter_phase(session, KI_SESSION_VERSUS_MOVIE);
        /* Arcade hosts sample options after decoding both portraits.
         * Bit 63 marks a timed pair with no extended frames. */
        const uint64_t *timing = portrait_timing(session);
        if (session->mode == KI_SESSION_ARCADE && arcade_clock && timing) {
            session->portrait_long = timing[0] ? timing[0] : UINT64_C(1) << 63;
        } else if (session->mode == KI_SESSION_ARCADE && !session->bout && !session->input_player &&
                   session->characters[0] == KI_CHARACTER_COMBO &&
                   session->characters[1] == KI_CHARACTER_SABREWULF) {
            session->portrait_long = UINT64_C(7) << (KI_PORTRAIT_FRAMES - 3);
        }
    }
}

unsigned ki_session_portrait_frame(const KiSession *s, unsigned *remaining) {
    unsigned tick = s->phase_ticks;
    for (unsigned i = 0; i < KI_PORTRAIT_FRAMES; ++i) {
        unsigned span = portrait_span(s, i);
        if (tick < span) {
            *remaining = span - tick - 1;
            return i;
        }
        tick -= span;
    }
    *remaining = 0;
    return KI_PORTRAIT_FRAMES - 1;
}

/* Media and overlays use a two-tick frame index. Keep their caches on
 * the same decoded picture as the option sampler on extended intervals. */
unsigned ki_session_portrait_tick(const KiSession *session) {
    unsigned remaining;
    return session->portrait_long ? 2 * ki_session_portrait_frame(session, &remaining)
                                  : session->phase_ticks;
}

unsigned ki_session_portrait_logo(const KiSession *s) {
    if (s->phase == KI_SESSION_MATCH_LOAD) {
        return 41;
    }
    unsigned pair = ki_session_portrait_tick(s) / 2;
    if (s->portrait_long) {
        return ki_portrait_logo(pair);
    }
    return pair >= 20 ? 41 : 2 * (pair + 1);
}

/* The logo and the one-shot command at 25098 share a countdown.
 * A skip latched on the preceding poll exits before the next draw. */
bool ki_session_portrait_logo_start(const KiSession *s) {
    return s->phase == KI_SESSION_VERSUS_MOVIE && s->portrait_long && !s->portrait_skip &&
           s->phase_ticks == portrait_span(s, 0) + portrait_span(s, 1) + portrait_span(s, 2) +
                                 portrait_span(s, 3);
}

bool ki_session_portrait_poll(const KiSession *session, unsigned frame, unsigned remaining) {
    const uint64_t *timing = portrait_timing(session);
    unsigned early = timing && frame < KI_PORTRAIT_FRAMES ? (timing[2] >> frame) & 1 : 0;
    return remaining == early;
}

static void portrait_inputs(KiSession *session, const unsigned held[2], unsigned starts) {
    for (unsigned p = 0; p < 2; ++p) {
        if ((starts & (1u << p)) && held[p] == INPUT_DOWN) {
            session->breaker_ports |= 1u << p;
        } else if (!(starts & (1u << p)) && held[p] == (INPUT_RIGHT | 0x70)) {
            session->speed_ports |= 1u << p;
        }
    }
}

static void step_clocked_portrait(KiSession *session, const unsigned held[2], unsigned starts) {
    unsigned remaining;
    unsigned frame = ki_session_portrait_frame(session, &remaining);
    ++session->phase_ticks;
    if (session->portrait_skip) {
        /* 24FFC waits for one more video before leaving at 2B6B8. */
        enter_phase(session, KI_SESSION_MATCH_LOAD);
        return;
    }
    if (remaining + 1 == portrait_span(session, frame)) {
        /* 24EA0 tests the prior press before the two decodes.
         * Even a skip performs one last option poll. */
        session->portrait_press &= !((held[0] | held[1]) & 15);
    }
    /* On a few frames the overlay crosses a video edge after the
     * input read. Keep that extra display tick without polling twice. */
    if (!ki_session_portrait_poll(session, frame, remaining)) {
        return;
    }
    portrait_inputs(session, held, starts);
    session->portrait_skip = session->portrait_press;
    session->portrait_press = false;
    for (unsigned p = 0; p < 2; ++p) {
        unsigned buttons = (held[p] & INPUT_ATTACKS) | (((starts >> p) & 1) << 10);
        session->portrait_press |= (buttons & ~session->portrait_held[p]) != 0;
        session->portrait_held[p] = buttons;
    }
    /* 29E04 sets the exit latch when either clip is exhausted. */
    if (frame + 1 == ki_movie_versus_frames(session->characters[0]) ||
        frame + 1 == ki_movie_versus_frames(session->characters[1])) {
        enter_phase(session, KI_SESSION_MATCH_LOAD);
    }
}

static void step_versus_movie(KiSession *session) {
    /* Original29e04 owns one clip per side; the right decoder mirrors it.
     * Both complete before the ordinary match reset. Native cadence is two
     * game ticks/frame; retain final portraits while the fight loader runs. */
    unsigned left_frames = ki_movie_versus_frames(session->characters[0]);
    unsigned right_frames = ki_movie_versus_frames(session->characters[1]);
    if (++session->phase_ticks >= 2 * (left_frames > right_frames ? left_frames : right_frames)) {
        enter_phase(session, KI_SESSION_MATCH_LOAD);
    }
}

/* Fight clocks, outcome selection and delayed result ownership. */
static void advance_fight_clock(KiSession *session, const KiGame *game) {
    ++session->fight_ticks;
    if (!game->combat.freeze_ticks && !game->combat.round_ticks && !game->combat.finish_committed) {
        ++session->clock_ticks;
    }
}

/* BF04–BFB8: compare total life first, then the CPU slot or human scores.
 * A human tie with a full active bar uses both alternate poses. */
unsigned ki_session_timeout_winner(const KiGame *game, unsigned mode) {
    const KiVitalState *p1 = &game->combat.vitals[0], *p2 = &game->combat.vitals[1];
    unsigned life1 = remaining_life_q8(p1), life2 = remaining_life_q8(p2);
    if (life1 != life2) {
        return life1 < life2;
    }
    if (mode == KI_SESSION_ARCADE) {
        return game->combat.cpu_mask != 1;
    }
    if (p1->score != p2->score) {
        return (int32_t)p1->score < (int32_t)p2->score;
    }
    return p2->life_q8 == FULL_LIFE_Q8 ? 2 : 0;
}

/* Original C2D4 draws from clock zero, even while a move delays the result.
 * Result clock bit 4 starts flashing the banner when the poses take over. */
bool ki_session_timeout_banner_visible(const KiSession *session, const KiGame *game) {
    return !game->match_clock && !(game->combat.finishing.result_ticks & 16) &&
           (game->combat.result_mode != KI_RESULT_ORDINARY ||
            (session &&
             (session->phase == KI_SESSION_FIGHT || session->phase == KI_SESSION_RESULT)));
}

/* Winner value 2 denotes a draw. Defeat takes precedence over timeout. */
static unsigned fight_winner(const KiSession *session, const KiGame *game) {
    if (game->combat.vitals[0].defeated) {
        return game->combat.vitals[1].defeated ? 2 : 1;
    }
    if (game->combat.vitals[1].defeated) {
        return 0;
    }
    if (game->combat.finishing.result_owner) {
        return (game->combat.finishing.result_owner & 1) ^ 1;
    }
    return ki_session_timeout_winner(game, session->mode);
}

static bool timeout_actor_busy(const KiGame *game) {
    return ki_game_visual(game, 0).group || ki_game_visual(game, 1).group;
}

static bool step_fight(KiSession *session, const KiGame *game, const unsigned held[2],
                       unsigned output[2], bool arcade_clock) {
    const bool defeated = game->combat.vitals[0].defeated || game->combat.vitals[1].defeated;
    const bool result_claimed = game->combat.finishing.result_owner != 0;
    const uint8_t *finish = &game->cpu_ai_state.reserved[8];
    /* 02208–0225c: an in-flight move can still enter an Ultra and reopen
     * the clock. Wait for both actor groups and the finishing word to clear. */
    const bool timed_out = arcade_clock ? !game->match_clock && !timeout_actor_busy(game) &&
                                              !(finish[0] | finish[1] | finish[2] | finish[3])
                                        : !ki_session_seconds(session);
    /* Scripted finishers can publish a result without ordinary defeat. */
    if (defeated || result_claimed || timed_out) {
        session->winner = ki_session_fight_side(session, fight_winner(session, game));
        session->timed_out = !defeated && !result_claimed;
        session->draw_rematch = false;
        session->ultimate_voice_ticks = 0;
        enter_phase(session, KI_SESSION_RESULT);
        return false;
    }
    advance_fight_clock(session, game);
    unsigned side = ki_session_fight_side(session, 0);
    output[side] = held[0];
    output[side ^ 1] = session->mode == KI_SESSION_ARCADE ? 0 : held[1];
    return true;
}

bool ki_session_result_updates_pending(const KiGame *game) {
    /* Original02374..02394 runs the result clock to60 before0702c banks
     * final scores. Neutral controls let existing pose/bonus/audio owners finish;
     * an attack/Enter must not skip their pending updates. */
    if (!game->combat.finishing.result_owner) {
        return game->combat.vitals[0].defeated || game->combat.vitals[1].defeated;
    }
    return game->combat.finishing.delay ||
           game->combat.finishing.result_ticks > RESULT_HANDOFF_TICKS;
}

static void finish_result(KiSession *session, const KiGame *game) {
    /* Original263a8 exports the completed arcade bout for records, then clears
     * the scores before the next bout. step_result has already kept the record. */
    /* MAME: the versus winner's score also starts the next bout at zero. */
    session->score[0] = session->score[1] = 0;
    /* Original27af0 reads display86230, not result_mode89f20. Only a
     * winning human plays the clip;276a8/2779c routes the final boss to endings. */
    if (game->combat.finishing.display && session->winner < 2 &&
        (session->characters[session->winner] != KI_CHARACTER_EYEDOL ||
         session->eyedol_victory_available) &&
        ki_movie_victory_frames(session->characters[session->winner]) &&
        (session->mode == KI_SESSION_VERSUS ||
         (session->winner == 0 && session->bout + 1 < KI_SESSION_LADDER_BOUTS))) {
        enter_phase(session, KI_SESSION_VICTORY_MOVIE);
    } else {
        advance_after_result(session);
    }
}

static void set_ladder_player(KiSession *session, unsigned player) {
    if (player != session->input_player) {
        session->ladder_initials[0] = 0;
        session->input_player = player;
    }
}

static void step_versus_continue(KiSession *session, const unsigned held[2], unsigned starts) {
    unsigned loser = session->winner ^ 1;
    if (starts & (1u << loser)) {
        show_selection(session);
        session->wake_held[0] = held[0];
        session->wake_held[1] = held[1];
        session->continuing = true;
        /* Unlike the arcade, the winner may also choose a new fighter. */
        return;
    }
    /* Use the cabinet's digit cadence and let the losing side speed it up. */
    session->phase_ticks += (held[loser] & INPUT_ATTACKS) ? 5 : 1;
    if (session->phase_ticks >= KI_SESSION_CABINET_CONTINUE_TICKS) {
        unsigned winner = session->winner;
        set_ladder_player(session, winner);
        session->characters[0] = session->characters[winner];
        session->palettes[0] = session->palettes[winner];
        session->palettes[1] = session->palettes[loser];
        session->score[0] = session->score[1] = 0;
        session->mode = KI_SESSION_ARCADE;
        session->winner = 0;
        ensure_ladder(session);
        show_ladder(session);
    }
}

static bool step_result(KiSession *session, const KiGame *game, bool confirm) {
    session->boss_movie_kind = game->combat.boss_death_kind;
    ++session->phase_ticks;
    bool versus = session->mode == KI_SESSION_VERSUS;
    if (versus && session->winner == 2 && confirm) {
        session->draw_rematch = true;
    }
    /* Command 5524 starts on the preceding combat tick at timer 88. Allow
     * 347 DCS frames plus two buffer frames at 240 samples/frame, 31250 Hz.
     * Only the session clock continues once combat reaches the handoff. */
    const KiAnnouncerState *announcer = &game->combat.announcer;
    for (unsigned side = 0; side < 2; ++side) {
        if (announcer->count[side] >= 100 && announcer->timer[side] == 88) {
            session->ultimate_voice_ticks = 159;
        }
    }
    if (session->ultimate_voice_ticks) {
        --session->ultimate_voice_ticks;
    }
    if (ki_session_result_updates_pending(game)) {
        return true;
    }
    if (session->ultimate_voice_ticks) {
        return false;
    }
    if (session->draw_rematch) {
        session->score[0] = session->score[1] = 0;
        begin_bout(session);
        return true;
    }
    if (!(session->winner == 0 || (versus && session->winner == 1) || confirm ||
          session->phase_ticks >= 3 * KI_SESSION_SECOND)) {
        return false;
    }
    /* MAME: a versus winner qualifies for records and enters initials too. */
    const unsigned record_player = versus ? session->winner : 0;
    if (session->records && record_player < 2 && !session->records_checked) {
        session->records_checked = true;
        unsigned side = ki_session_fight_side(session, record_player);
        /* Fight ticks stop when the result is claimed, before the result animation. */
        unsigned centiseconds = 0;
        if (session->winner == record_player && game->combat.result_mode == KI_RESULT_ORDINARY &&
            session->fight_ticks <= UINT16_MAX * KI_SESSION_SECOND / 100u) {
            centiseconds = session->fight_ticks * 100 / KI_SESSION_SECOND;
        }
        /* 7040 skips both +E7 loads on fast bouts. 263F4..26414
         * still forward the combo amounts alongside the zero hits. */
        bool fast = session->mode == KI_SESSION_ARCADE && session->speed_ports == 3;
        session->pending_record =
            (KiRecord){.score = game->combat.vitals[side].score,
                       .amount = game->combat.announcer.best_combo_amount[side],
                       .hits = fast ? 0 : game->combat.commands[side].best_combo,
                       .character = session->characters[record_player],
                       .initials = "   ",
                       .centiseconds = centiseconds};
        session->record_flags = ki_records_qualifies(session->records, &session->pending_record);
    }
    finish_result(session, game);
    if (session->phase == KI_SESSION_CONTINUE && session->cabinet &&
        !session->cabinet_freeplay) {
        /* The paid records load reaches 278EC six video edges after
         * 7040. One edge enters this phase and the next four finish
         * loading. 2789C then gives 28450 eighty display passes. */
        session->continue_wait = 4 + PAID_RECORDS_PASSES;
    }
    return false;
}

/* Source21ab0: direction press edges, accumulated attack chord committed on
 * complete release, blank preview on DEL/END, and30-tick completion. */
static bool step_initials(KiSession *session, const unsigned held[2], const unsigned pressed[2]) {
    ++session->phase_ticks;
    session->initial_draw_cursor = session->initial_cursor;
    session->initial_draw_completion = session->initial_completion;
    session->initial_blink = (session->initial_blink + 1) & 31;
    if (session->initial_remaining) {
        --session->initial_remaining;
    }
    if (session->initial_completion) {
        session->initial_grid_x = 6;
        session->initial_grid_y = 3;
        if (--session->initial_completion == 1) {
            submit_record(session);
            if (session->mode == KI_SESSION_ARCADE && session->submitted_record_flags) {
                memcpy(session->ladder_initials, session->pending_record.initials, 4);
            }
            advance_after_result(session);
        }
        return false;
    }
    /* The versus winner enters the initials with their own controller. */
    const unsigned who =
        session->mode == KI_SESSION_VERSUS && session->winner < 2 ? session->winner : 0;
    unsigned buttons = pressed[who], attacks = (held[who] & INPUT_ATTACKS) >> 4;
    if (buttons & INPUT_LEFT) {
        session->initial_grid_x = (session->initial_grid_x + 6) % 7;
    }
    if (buttons & INPUT_RIGHT) {
        session->initial_grid_x = (session->initial_grid_x + 1) % 7;
    }
    if (buttons & INPUT_UP) {
        session->initial_grid_y = (session->initial_grid_y + 3) % 4;
    }
    if (buttons & INPUT_DOWN) {
        session->initial_grid_y = (session->initial_grid_y + 1) % 4;
    }
    session->initial_draw_x = session->initial_grid_x;
    session->initial_draw_y = session->initial_grid_y;
    bool accept = false;
    if (!session->initials_armed) {
        if (!attacks) {
            session->initials_armed = true;
        }
    } else if (attacks) {
        session->initial_attacks |= attacks;
    } else if (session->initial_attacks) {
        for (unsigned i = 0; i < sizeof ki_record_chords / sizeof *ki_record_chords; ++i) {
            if (ki_record_chords[i].mask == session->initial_attacks) {
                session->initial_grid_x = ki_record_chords[i].x;
                session->initial_grid_y = ki_record_chords[i].y;
                break;
            }
        }
        session->initial_attacks = 0;
        accept = true;
    }
    unsigned glyph = ki_record_grid[session->initial_grid_y * 7 + session->initial_grid_x];
    session->pending_record.initials[session->initial_cursor] =
        glyph < 36 ? (char)('A' + glyph - 10) : ' ';
    if (accept && glyph == 36 && session->initial_cursor) {
        --session->initial_cursor;
    }
    if (accept && glyph < 36) {
        ++session->initial_cursor;
    }
    if (!session->initial_remaining || (accept && (glyph == 37 || session->initial_cursor == 3))) {
        for (unsigned i = session->initial_cursor + 1; i < 3; ++i) {
            session->pending_record.initials[i] = ' ';
        }
        session->initial_completion = 30;
        session->initial_blink = 19;
    }
    return false;
}

static bool step_victory_movie(KiSession *session, const unsigned pressed[2], bool menu_confirm) {
    if (menu_confirm || (pressed[session->winner] & INPUT_ATTACKS) ||
        ++session->phase_ticks >=
            KI_MOVIE_VICTORY_FRAME_TICKS *
                ki_movie_victory_frames(session->characters[session->winner])) {
        advance_after_result(session);
    }
    return false;
}

/* Attract owns raw wake input; ordinary menus receive only filtered input. */
static bool step_attract(KiSession *session, const KiGame *game, const unsigned held[2],
                         const unsigned pressed[2], bool input_activity, bool confirm,
                         unsigned output[2]) {
    if (session->home_attract && confirm) {
        restore_attract_players(session, held);
        enter_phase(session, KI_SESSION_TITLE);
        return false;
    }
    if (input_activity && !session->cabinet && !session->home_attract) {
        exit_attract(session, held);
        return false;
    }
    if (session->phase == KI_SESSION_ATTRACT_MOVIE ||
        session->phase == KI_SESSION_ATTRACT_RECORDS) {
        bool records_page = session->phase == KI_SESSION_ATTRACT_RECORDS;
        /* Original2aebc ORs both physical Up edges into26cf8. The CPU-demo
         * owner23750 masks directions out instead. No credit is consumed. */
        if (session->cabinet && !records_page && session->records &&
            ((pressed[0] | pressed[1]) & INPUT_UP)) {
            session->attract_resume_tick = session->phase_ticks + 1;
            session->attract_records_shortcut = true;
            enter_phase(session, KI_SESSION_ATTRACT_RECORDS);
            return false;
        }
        bool arcade_schedule = session->cabinet || session->home_attract;
        unsigned duration =
            records_page      ? (arcade_schedule ? KI_RECORD_ATTRACT_TICKS : 12 * KI_SESSION_SECOND)
            : arcade_schedule ? ki_attract_arcade_ticks(session->attract_cycle)
                              : ki_attract_media_ticks(session->attract_cycle);
        bool records_demo =
            session->home_attract && !session->attract_media_available && records_page;
        if ((arcade_schedule && !records_page) || records_demo) {
            unsigned next = session->phase_ticks + 1;
            if ((records_demo && next == duration) ||
                (!records_page &&
                 (next == ki_attract_arcade_demo_tick(session->attract_cycle, 0) ||
                  next == ki_attract_arcade_demo_tick(session->attract_cycle, 1)))) {
                /* Source2ba30/40dd4 selection-ID pairs,00490 home stages. */
                static const unsigned pairs[5][3] = {{3, 0, KI1_STAGE_TIGER_SHRINE},
                                                     {9, 5, KI1_STAGE_CASTLE_ROOFTOP},
                                                     {6, 1, KI1_STAGE_MOUNTAIN_TEMPLE},
                                                     {7, 2, KI1_STAGE_DESERT_ROOFTOP},
                                                     {4, 8, KI1_STAGE_CHICAGO_ROOFTOP}};
                const unsigned *pair = pairs[session->attract_demos++ % 5];
                session->attract_resume_tick = next;
                if (next == ki_attract_arcade_demo_tick(session->attract_cycle, 0)) {
                    session->attract_fading = true;
                }
                session->characters[0] = pair[0];
                session->characters[1] = pair[1];
                session->arena = pair[2];
                session->palettes[0] = 0;
                session->palettes[1] = 1;
                session->fight_ticks = session->clock_ticks = 0;
                session->reset_match = true;
                enter_phase(session, KI_SESSION_ATTRACT_DEMO);
                return true;
            }
        }
        bool leave_records = session->cabinet && records_page && session->phase_ticks >= 60 &&
                             (pressed[0] | pressed[1]); /* Original26fb4..27008. */
        if (++session->phase_ticks >= duration || leave_records) {
            if (records_page && session->attract_records_shortcut) {
                bool title = session->attract_records_from_title;
                session->attract_records_shortcut = false;
                session->attract_records_from_title = false;
                enter_phase(session, title ? KI_SESSION_TITLE : KI_SESSION_ATTRACT_MOVIE);
                session->phase_ticks = session->attract_resume_tick;
                return false;
            }
            if (!records_page && session->records) {
                enter_phase(session, KI_SESSION_ATTRACT_RECORDS);
                return false;
            }
            ++session->attract_cycle;
            enter_phase(session, KI_SESSION_ATTRACT_MOVIE);
            return false;
        }
        return false;
    }
    if (session->cabinet || session->home_attract) {
        /* Original2ba58 publishes1200;2373c decrements one per frontend
         * owner update. Native READY/caller cadence remains modeled. */
        if (++session->phase_ticks >= 1200 || game->combat.vitals[0].defeated ||
            game->combat.vitals[1].defeated) {
            if (session->home_attract && !session->attract_media_available) {
                enter_phase(session, KI_SESSION_ATTRACT_RECORDS);
            } else {
                enter_phase(session, KI_SESSION_ATTRACT_MOVIE);
                session->phase_ticks = session->attract_resume_tick;
            }
            return false;
        }
        if (session->phase_ticks >= KI_SESSION_READY_TICKS) {
            advance_fight_clock(session, game);
        }
        return true; /* Both CPU inputs are owned by the recovered host engine. */
    }
    if (++session->phase_ticks >= KI_SESSION_READY_TICKS + KI_SESSION_ATTRACT_DEMO_TICKS ||
        game->combat.vitals[0].defeated || game->combat.vitals[1].defeated) {
        ++session->attract_cycle;
        enter_phase(session, KI_SESSION_ATTRACT_MOVIE);
        return false;
    }
    if (session->phase_ticks >= KI_SESSION_READY_TICKS) {
        advance_fight_clock(session, game);
        output[0] = 0;
        output[1] = 0;
    }
    return true;
}

/* Input preparation and cancellation run before the ordinary phase dispatch. */
static void filter_wake_input(KiSession *session, const unsigned held[2], const unsigned pressed[2],
                              unsigned filtered_held[2], unsigned filtered_pressed[2]) {
    /* Consume the waking press through its release, including color-release input. */
    for (unsigned player = 0; player < 2; ++player) {
        session->wake_held[player] &= held[player];
        filtered_held[player] = held[player] & ~session->wake_held[player];
        filtered_pressed[player] = pressed[player] & ~session->wake_held[player];
    }
}

static bool start_attract_if_idle(KiSession *session, bool input_activity) {
    if (session->phase == KI_SESSION_SELECT || session->phase == KI_SESSION_TITLE) {
        if (input_activity || (session->phase == KI_SESSION_SELECT &&
                               (session->confirmed[0] || session->confirmed[1]))) {
            session->idle_ticks = 0;
        } else if (++session->idle_ticks >= KI_SESSION_ATTRACT_IDLE_TICKS) {
            ki_session_start_attract(session);
            return true;
        }
    } else {
        session->idle_ticks = 0;
    }
    return false;
}

static void handle_back(KiSession *session) {
    switch (session->phase) {
    case KI_SESSION_CONTINUE:
        enter_phase(session, KI_SESSION_GAME_OVER);
        break;
    case KI_SESSION_VERSUS_CONTINUE:
        session->continuing = false;
        show_selection(session);
        break;
    case KI_SESSION_FIGHT:
    case KI_SESSION_READY:
    case KI_SESSION_RESULT:
    case KI_SESSION_CONFIRM:
    case KI_SESSION_LADDER:
    case KI_SESSION_VERSUS_MOVIE:
    case KI_SESSION_VICTORY_MOVIE:
    case KI_SESSION_ENDING_MOVIE:
    case KI_SESSION_MATCH_LOAD:
    case KI_SESSION_BOSS_MOVIE:
        show_selection(session);
        break;
    default:
        enter_phase(session, KI_SESSION_TITLE);
        break;
    }
}

/* The cabinet's coins, credits and Start: Start buys a game from attract, the
 * title, Game Over or Continue, and a coin during attract opens the paid
 * title. True when the tick is consumed. */
static bool step_cabinet(KiSession *session, const unsigned held[2], const unsigned pressed[2],
                         unsigned starts, bool *confirm) {
    if (session->cabinet_freeplay) {
        session->coin_edges = 0;
    }
    bool attract_coin = ki_session_attract(session) && session->coin_edges;
    /* Source2ae34 owns the fade. CPU-demo237xx and records26cf8 never
     * call2bfe0, so existing soundtrack voices keep their current gain. */
    if (session->phase == KI_SESSION_ATTRACT_MOVIE && session->attract_fading &&
        session->attract_volume && (++session->attract_volume_ticks & 3) == 0) {
        --session->attract_volume;
    }
    for (unsigned p = 0; p < 2; ++p) {
        if (session->coin_edges & (1u << p)) {
            if (session->credits < 99) {
                ++session->credits;
            }
            ++session->cabinet_coin_serial;
            /* 28680 restores the digit to nine on a credit change
             * but leaves the subsecond accumulator at F554 intact. */
            if (session->phase == KI_SESSION_CONTINUE && session->phase_ticks >= 154) {
                session->phase_ticks = 64 + (session->phase_ticks - 64) % 90;
            }
        }
    }
    bool open_title =
        session->cabinet_title_menu && ki_session_attract(session) && (starts || *confirm);
    unsigned price = ki_session_credit_price(session);
    bool start = (starts || *confirm) && (session->cabinet_freeplay || session->credits >= price);
    session->coin_edges = session->start_edges = 0;
    if (session->phase == KI_SESSION_CONTINUE && session->continue_wait) {
        /* 28444 skips the remaining records passes on Start. It
         * cannot spend the credits until a later Continue poll. */
        bool skip = (starts & (1u << session->input_player)) || *confirm;
        if (session->continue_wait <= PAID_RECORDS_PASSES && skip) {
            session->continue_wait = 0;
        } else {
            --session->continue_wait;
        }
        return true;
    }
    if (open_title) {
        restore_attract_players(session, held);
        enter_phase(session, KI_SESSION_TITLE);
        return true;
    }
    if (start &&
        (ki_session_attract(session) || session->phase == KI_SESSION_TITLE ||
         session->phase == KI_SESSION_GAME_OVER || session->phase == KI_SESSION_CONTINUE)) {
        bool retry = session->phase == KI_SESSION_CONTINUE;
        session->mode = KI_SESSION_ARCADE;
        if (starts) {
            set_ladder_player(session, (starts & 1) ? 0 : 1);
        }
        if (!session->cabinet_freeplay) {
            session->credits -= price;
        }
        if (ki_session_attract(session)) {
            exit_attract(session, held);
        } else {
            unsigned entry_held[2] = {held[session->input_player], held[session->input_player ^ 1]};
            restart_selection(session, entry_held, retry);
        }
        session->continuing = retry;
        session->score[0] = session->score[1] = 0;
        return true; /* Consume Start; a fresh attack selects the fighter. */
    }
    if (session->phase == KI_SESSION_TITLE) {
        if (!session->cabinet_freeplay && !session->credits && !session->cabinet_title_menu &&
            !arcade_completed(session)) {
            ki_session_start_attract(session);
        } else if (session->phase_ticks >= 60 && session->records &&
                   ((pressed[0] | pressed[1]) & INPUT_UP)) {
            /* Original2b050: the credited title has the same Up browser. */
            session->attract_resume_tick = session->phase_ticks + 1;
            session->attract_records_shortcut = true;
            session->attract_records_from_title = true;
            enter_phase(session, KI_SESSION_ATTRACT_RECORDS);
        } else {
            ++session->phase_ticks;
        }
        return true;
    }
    /* Original2af0c/237xx/270b4 leave media, CPU demo or records on coin
     * and reach2af34's paid title. Credit remains until a fresh Start. */
    if (attract_coin) {
        bool title = session->attract_records_from_title;
        unsigned resume = session->attract_resume_tick;
        restore_attract_players(session, held);
        enter_phase(session, KI_SESSION_TITLE);
        if (title) {
            session->phase_ticks = resume;
        }
        return true;
    }
    if (session->mode == KI_SESSION_ARCADE) {
        if (session->phase == KI_SESSION_LADDER) {
            *confirm |= starts != 0;
        }
    } else if (session->phase != KI_SESSION_SELECT &&
               session->phase != KI_SESSION_VERSUS_CONTINUE) {
        *confirm |= starts != 0;
    }
    return false;
}

/* Continue counts down faster with an attack held. */
static bool step_continue(KiSession *session, const unsigned held[2], bool confirm,
                          bool menu_confirm) {
    const unsigned elapsed = ((held[0] | held[1]) & INPUT_ATTACKS) ? 5 : 1;
    if (session->cabinet) {
        /* Original28748: one digit per90 updates; attack accelerates5x.
         * Initial accumulator -64 gives the first digit154 updates. */
        /* 28760 discards overshoot when a held attack crosses 90. */
        unsigned left = session->phase_ticks < 154 ? 154 - session->phase_ticks
                                                   : 90 - (session->phase_ticks - 154) % 90;
        session->phase_ticks += elapsed < left ? elapsed : left;
        if (session->phase_ticks >= KI_SESSION_CABINET_CONTINUE_TICKS) {
            enter_phase(session, KI_SESSION_GAME_OVER);
        }
        return false;
    }
    if (session->home_attract && menu_confirm) {
        restart_selection(session, held, true);
    } else if (confirm && !session->home_attract) {
        begin_bout(session);
        return true;
    } else if ((session->phase_ticks += elapsed) >= (session->home_attract
                                                         ? KI_SESSION_CABINET_CONTINUE_TICKS
                                                         : 10 * KI_SESSION_SECOND)) {
        enter_phase(session, KI_SESSION_GAME_OVER);
    }
    return false;
}

/* Game Over: home attract restarts on a menu confirm, otherwise it times out to attract or the
 * title. */
static void step_game_over(KiSession *session, const unsigned held[2], bool confirm,
                           bool menu_confirm) {
    if (session->home_attract && menu_confirm) {
        restart_selection(session, held, false);
    } else if ((confirm && !session->home_attract) ||
               ++session->phase_ticks >= 3 * KI_SESSION_SECOND) {
        if (session->cabinet || session->home_attract) {
            ki_session_start_attract(session);
        } else {
            enter_phase(session, KI_SESSION_TITLE);
        }
    }
}

/* The boss and ending movies play through after a completed Arcade run. */
static void step_ending_movies(KiSession *session, const unsigned pressed[2], bool menu_confirm) {
    const bool skip = !arcade_completed(session) && (menu_confirm || (pressed[0] & INPUT_ATTACKS));
    switch (session->phase) {
    case KI_SESSION_ENDING_MOVIE:
        /* Original2bdf4 follows the ending with credits. */
        if (skip || ++session->phase_ticks >= ki_ending_ticks(session->characters[0])) {
            enter_phase(session, KI_SESSION_CREDITS);
        }
        break;
    case KI_SESSION_BOSS_MOVIE:
        if (skip || ++session->phase_ticks >= ki_boss_ticks(session->boss_movie_kind)) {
            enter_phase(session, ki_ending_ticks(session->characters[0]) ? KI_SESSION_ENDING_MOVIE
                                                                         : KI_SESSION_CREDITS);
        }
        break;
    default:
        break;
    }
}

static void step_credits(KiSession *session, bool skip) {
    if (!skip && ++session->phase_ticks < KI_CREDITS_TICKS) {
        return;
    }
    if (arcade_completed(session)) {
        if (skip && session->record_flags && !ki_session_has_ladder_initials(session)) {
            submit_record(session);
        }
        advance_after_result(session);
    } else {
        session->idle_ticks = 0;
        enter_phase(session, KI_SESSION_TITLE);
    }
}

/* One tick of the phase outside attract and initials. True when the game ticks. */
static bool step_phase(KiSession *session, const KiGame *game, const unsigned held[2],
                       const unsigned pressed[2], unsigned starts, bool confirm, bool menu_confirm,
                       unsigned output[2], bool arcade_clock) {
    switch (session->phase) {
    case KI_SESSION_ATTRACT_MOVIE:
    case KI_SESSION_ATTRACT_DEMO:
    case KI_SESSION_ATTRACT_RECORDS:
    case KI_SESSION_INITIALS:
    case KI_SESSION_CREDITS:
        return false; /* Attract dispatch runs before menu confirmation/back. */
    case KI_SESSION_TITLE:
        if (session->home_attract ? menu_confirm : confirm) {
            show_selection(session);
        } else if (session->home_attract) {
            ++session->phase_ticks;
        }
        break;
    case KI_SESSION_SELECT:
        for (unsigned side = 0; side < 2; ++side) {
            session->welcome_ticks[side] -= session->welcome_ticks[side] > 0;
        }
        step_selection(session, held, pressed, starts, confirm);
        break;
    case KI_SESSION_CONFIRM:
        if (++session->phase_ticks >= KI_SESSION_CONFIRM_TICKS) {
            if (session->mode == KI_SESSION_ARCADE) {
                show_ladder(session);
            } else {
                enter_phase(session, KI_SESSION_VERSUS_MOVIE);
            }
        }
        break;
    case KI_SESSION_LADDER:
        step_ladder(session, confirm, arcade_clock);
        break;
    case KI_SESSION_VERSUS_MOVIE:
        /* 25E54 checks each port independently during the portraits.
         * Down + Start and Right + three punches are exact matches. The two
         * confirmations can come on different movie frames. At most 47
         * frames per port means the arcade counter cannot wrap here. */
        if (session->mode == KI_SESSION_ARCADE && session->portrait_long) {
            step_clocked_portrait(session, held, starts);
            break;
        }
        if (session->mode == KI_SESSION_ARCADE && !(session->phase_ticks & 1)) {
            portrait_inputs(session, held, starts);
        }
        step_versus_movie(session);
        break;
    case KI_SESSION_MATCH_LOAD:
        /* Natural retained TJ source:2b6b8/Fight On→007e4 arena music is12
         * video frames. Native bounded handoff; disk-dependent loads remain fidelity. */
        if (++session->phase_ticks >= KI_SESSION_LOAD_TICKS) {
            begin_bout(session);
            return true;
        }
        break;
    case KI_SESSION_READY:
        session->timeout_wait_ticks = 0;
        /* 091C records human input even during READY. The arcade actor
         * gate at 02930 suppresses working controls until 6228 < 32. */
        if ((arcade_clock && session->mode == KI_SESSION_ARCADE && game->combat.cpu_mask) ||
            ki_session_eyedol_cpu_active(session)) {
            output[ki_session_fight_side(session, 0)] = held[0];
        }
        if (++session->phase_ticks >= KI_SESSION_READY_TICKS) {
            enter_phase(session, KI_SESSION_FIGHT);
        }
        return true;
    case KI_SESSION_FIGHT:
        return step_fight(session, game, held, output, arcade_clock);
    case KI_SESSION_RESULT:
        return step_result(session, game, confirm);
    case KI_SESSION_VICTORY_MOVIE:
        return step_victory_movie(session, pressed, menu_confirm);
    case KI_SESSION_ENDING_MOVIE:
    case KI_SESSION_BOSS_MOVIE:
        step_ending_movies(session, pressed, menu_confirm);
        break;
    case KI_SESSION_VERSUS_CONTINUE:
        step_versus_continue(session, held, starts);
        break;
    case KI_SESSION_CONTINUE:
        return step_continue(session, held, confirm, menu_confirm);
    case KI_SESSION_GAME_OVER:
        step_game_over(session, held, confirm, menu_confirm);
        break;
    case KI_SESSION_COMPLETE:
        enter_phase(session, KI_SESSION_TITLE);
        break;
    }
    return false;
}

static bool session_step(KiSession *session, const KiGame *game, const unsigned held[2],
                         const unsigned pressed[2], bool confirm, bool back, unsigned output[2],
                         bool arcade_clock) {
    ++session->ticks;
    session->reset_match = false;
    session->timed_out = false;
    session->submitted_record_flags = 0;
    output[0] = output[1] = 0;

    unsigned starts = session->start_edges;
    if (session->cabinet) {
        if (step_cabinet(session, held, pressed, starts, &confirm)) {
            return false;
        }
    } else {
        session->coin_edges = session->start_edges = 0;
    }
    /* A held Start during the portraits participates in the two
     * combinations, without issuing any further cabinet Start edges. */
    if (session->phase == KI_SESSION_VERSUS_MOVIE) {
        starts |= session->portrait_starts;
    }
    unsigned cabinet_held[2], cabinet_pressed[2];
    if (session->cabinet && session->mode == KI_SESSION_ARCADE && session->input_player) {
        for (unsigned p = 0; p < 2; ++p) {
            cabinet_held[p] = held[p ^ 1];
            cabinet_pressed[p] = pressed[p ^ 1];
        }
        starts = ((starts & 1) << 1) | ((starts & 2) >> 1);
        held = cabinet_held;
        pressed = cabinet_pressed;
    }

    /* Raw input wakes attract and resets idle time, even while a wake press is
     * masked from selection. Filtering still updates its release latch first. */
    bool input_activity = held[0] || held[1] || pressed[0] || pressed[1] || confirm || back;
    unsigned filtered_held[2], filtered_pressed[2];
    filter_wake_input(session, held, pressed, filtered_held, filtered_pressed);
    if (ki_session_attract(session)) {
        return step_attract(session, game, held, pressed, input_activity, confirm, output);
    }
    held = filtered_held;
    pressed = filtered_pressed;
    if (session->phase == KI_SESSION_INITIALS) {
        return step_initials(session, held, pressed);
    }
    if (session->phase == KI_SESSION_CREDITS) {
        step_credits(session, pressed[0] || pressed[1] || confirm || back || starts);
        return false;
    }
    if (start_attract_if_idle(session,
                              input_activity || (session->phase == KI_SESSION_SELECT && starts))) {
        return false;
    }

    /* Selection locks each slot independently. Post-fight movies accept only
     * their winning human's buttons or the explicit host menu confirmation. */
    bool menu_confirm = confirm;
    bool button_confirm = !!((pressed[0] | pressed[1]) & INPUT_ATTACKS);
    if (session->phase != KI_SESSION_SELECT) {
        confirm |= button_confirm;
    }
    const bool ending = arcade_completed(session) && (session->phase == KI_SESSION_BOSS_MOVIE ||
                                                      session->phase == KI_SESSION_ENDING_MOVIE);
    if (back && !ending) {
        if (session->cabinet && session->mode == KI_SESSION_ARCADE) {
            if (session->phase == KI_SESSION_CONTINUE) {
                enter_phase(session, KI_SESSION_GAME_OVER);
            } else {
                ki_session_start_attract(session);
            }
            return false;
        }
        handle_back(session);
        return false;
    }
    return step_phase(session, game, held, pressed, starts, confirm, menu_confirm, output,
                      arcade_clock);
}

bool ki_session_step(KiSession *session, const KiGame *game, const unsigned held[2],
                     const unsigned pressed[2], bool confirm, bool back, unsigned output[2]) {
    return session_step(session, game, held, pressed, confirm, back, output, false);
}

bool ki_session_step_arcade_clock(KiSession *session, KiGame *game, const unsigned held[2],
                                  const unsigned pressed[2], bool confirm, bool back,
                                  unsigned output[2]) {
    bool was_fighting = session->phase == KI_SESSION_FIGHT;
    bool advance = session_step(session, game, held, pressed, confirm, back, output, true);
    if (advance && was_fighting && session->phase == KI_SESSION_FIGHT && !game->match_clock &&
        timeout_actor_busy(game) && ++session->timeout_wait_ticks == 180) {
        /* 02260–02288: a stalled group loses its script after 180 updates. */
        game->combat.players[0].script = game->combat.players[1].script = 0;
        game->animation[0].script_active = game->animation[1].script_active = 0;
    }
    return advance;
}
