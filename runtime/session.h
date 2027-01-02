#pragma once
#include "core/game/game.h"
#include "records.h"

/* Native delivery session, separate from KiGame's arcade-reference lab state.
 * UI clocks, CPU policy and global random-seed ownership remain provisional. */
typedef enum {
    KI_SESSION_TITLE,
    KI_SESSION_SELECT,
    KI_SESSION_READY,
    KI_SESSION_FIGHT,
    KI_SESSION_RESULT,
    KI_SESSION_CONTINUE,
    KI_SESSION_GAME_OVER,
    KI_SESSION_COMPLETE,
    KI_SESSION_CONFIRM,
    KI_SESSION_LADDER,
    KI_SESSION_VERSUS_MOVIE,
    KI_SESSION_VICTORY_MOVIE,
    KI_SESSION_ENDING_MOVIE,
    KI_SESSION_MATCH_LOAD,
    KI_SESSION_CREDITS,
    KI_SESSION_BOSS_MOVIE,
    KI_SESSION_ATTRACT_MOVIE,
    KI_SESSION_ATTRACT_DEMO,
    KI_SESSION_INITIALS,
    KI_SESSION_ATTRACT_RECORDS,
    KI_SESSION_VERSUS_CONTINUE
} KiSessionPhase;

enum { KI_SESSION_ARCADE, KI_SESSION_VERSUS };

enum {
    KI_SESSION_SECOND = 59,
    KI_SESSION_TIME = 99,
    KI_SESSION_CONFIRM_TICKS = 28,
    KI_SESSION_WELCOME_TICKS = 120,
    KI_SESSION_LADDER_BOUTS = KI_REGULAR_CHARACTER_COUNT + 1,
    KI_SESSION_LOAD_TICKS = 12,
    KI_SESSION_READY_TICKS = 112,
    KI_SESSION_CPU_START = KI_SESSION_READY_TICKS - 32,
    KI_SESSION_EYEDOL_CPU_START = KI_SESSION_CPU_START,
    KI_SESSION_CABINET_CONTINUE_TICKS = 964,
    KI_SESSION_ATTRACT_IDLE_TICKS = 1770, /*30s at the native59Hz tick policy*/
    KI_SESSION_ATTRACT_DEMO_TICKS = 20 * KI_SESSION_SECOND
};

typedef struct {
    uint8_t start, steps, duration, elapsed;
    int8_t offset; /* Pixels from the nearest portrait while spinning. */
} KiSelectionSpin;

typedef struct {
    KiSessionPhase phase;
    unsigned mode;
    unsigned characters[2], palettes[2];
    unsigned confirmed[2], selection_held[2]; /* Per-slot locks and color release edges. */
    unsigned selection_repeat[2];             /* Ticks until the next held carousel move. */
    KiSelectionSpin spin[2];
    /* Low bits mark Arcade portrait frames spanning at least three
     * videos. Bit 63 identifies a timed pair with only two-tick spans.
     * The shared pair table gives four-tick spans and early polls. */
    uint64_t portrait_long;
    uint16_t portrait_held[2];
    bool portrait_press, portrait_skip;
    uint8_t portrait_starts;   /* Held Start levels in held[] order, separate from credit edges. */
    uint8_t breaker_ports;     /* F459/F45A during the Arcade portraits. */
    uint8_t speed_ports;       /* F45B/F45C nonzero during this Arcade portrait sequence. */
    unsigned previous_pick[2]; /* Last confirmed fighter plus one, by physical side. */
    unsigned bout;             /* Zero-based ladder position. */
    unsigned winner;           /* Player slot 0/1; 2 means no winner/draw. */
    unsigned ticks, phase_ticks, fight_ticks, clock_ticks;
    uint8_t ultimate_voice_ticks; /* Remaining session ticks before channel 3 is free. */
    unsigned score[2];            /* Score carried between bouts in the versus flow. */
    unsigned opponents[KI_SESSION_LADDER_BOUTS], arena; /* Original stage ID, not menu index. */
    const char *arena_key; /* Enhanced automatic bout stage; NULL uses original arena. */
    uint32_t stage_rng;    /* Independent Enhanced stage draws; host seeds live play. */
    uint32_t rng; /* Source259b0 transition; native session seed, not original global RNG. */
    bool reset_match;
    bool enhanced;              /* Arcade bouts draw from the Enhanced stage pools. */
    bool draw_rematch;          /* Remember confirmation while a versus draw settles. */
    bool timed_out;             /* Host starts the core result once on entry. */
    uint8_t timeout_wait_ticks; /* Original 8500 while the clock is zero and actors are busy. */
    unsigned boss_movie_kind;   /* Original623e copied from the completed destruction. */
    int ladder_scroll;          /* Original2a7f4: (11-bout)*56, then2a6b8 subtracts4. */
    unsigned idle_ticks, attract_cycle;
    unsigned attract_saved_characters[2], attract_saved_palettes[2];
    unsigned wake_held[2]; /* Suppress the attract wake press through its release. */
    /* Original2c0f0: selection ticks left on a joining player's WELCOME. */
    unsigned welcome_ticks[2];
    unsigned ladder_hold; /* Native handoff policy until original media owner exists. */
    KiRecords *records;   /* Host-owned local cabinet, separate from gameplay checkpoints. */
    KiRecord pending_record;
    char ladder_initials[4]; /* NUL means unset. Three spaces is a saved blank entry. */
    unsigned record_flags, initial_cursor, initial_draw_cursor;
    unsigned initial_grid_x, initial_grid_y, initial_blink, initial_completion;
    unsigned initial_draw_x, initial_draw_y, initial_draw_completion;
    unsigned initial_remaining, initial_attacks;
    bool records_checked, initials_armed;
    bool fixed_arena;         /* Fixed-match retries retain arena; no stage RNG draw. */
    bool cabinet, continuing; /* Cabinet flow; continue reselects at the same ladder position. */
    uint8_t submitted_record_flags; /* Record categories committed on this step. */
    bool cabinet_two_credits;       /* Price for both Start and Continue. */
    uint8_t continue_wait; /* Paid records display before the first Continue poll. */
    unsigned credits, coin_edges, start_edges, cabinet_coin_serial, input_player;
    unsigned attract_resume_tick, attract_demos;
    unsigned attract_volume, attract_volume_ticks;
    bool attract_fading;
    bool attract_records_shortcut;   /* Up browser returns to the interrupted media. */
    bool attract_records_from_title; /* Paid-title Up returns to that title. */
    bool cabinet_title_menu; /* Interactive host allows opening the paid title before inserting a
                                coin. */
    bool cabinet_freeplay;   /* Cabinet flow without coin input or credit costs. */
    bool home_attract;       /* Free-play cabinet chronology with a separate Start title. */
    bool attract_media_available;
    bool eyedol_victory_available; /* Set by hosts with the optional victory clip. */
} KiSession;

static inline unsigned ki_session_credit_price(const KiSession *session) {
    return session->cabinet_two_credits ? 2 : 1;
}

static inline bool ki_session_has_ladder_initials(const KiSession *session) {
    return session->mode == KI_SESSION_ARCADE && session->ladder_initials[0];
}

void ki_session_init(KiSession *session, unsigned p1, unsigned p2);
void ki_session_set_enhanced(KiSession *session, bool enhanced);
/* Arcade session lifecycle; CPU decisions are always owned by the recovered
 * engine in the host. No custom input policy or alternate CPU state exists. */
void ki_session_init_arcade(KiSession *session, unsigned human);

/* Ordinary arcade boot begins with the original opening/title sequence.
 * Selection initialization remains available to explicit test/versus flows. */
void ki_session_start_attract(KiSession *session);
/* Two physical coin switches share the cabinet credit meter. Input edges are
 * separate from fighter controls. Port-specific Starts also drive versus continue. */
void ki_session_cabinet_input(KiSession *, unsigned coins, unsigned starts);
/* A fresh Start from the other port can interrupt an active Arcade run.
 * The host supplies physical-port controls and handles controller presence. */
bool ki_session_can_join(const KiSession *, unsigned human_port, unsigned starts);
void ki_session_join(KiSession *, unsigned human_port, const unsigned held[2]);
/* Zero remaining means the player samples both ports on this tick. */
bool ki_session_portrait_poll(const KiSession *, unsigned frame, unsigned remaining);
unsigned ki_session_portrait_tick(const KiSession *);
unsigned ki_session_portrait_logo(const KiSession *);
bool ki_session_portrait_logo_start(const KiSession *);
unsigned ki_session_portrait_frame(const KiSession *, unsigned *remaining);
/* Inputs are ordinary ten-bit player controls; pressed contains fresh edges.
 * confirm/back are host menu actions. Output is indexed by the fight sides.
 * True asks the host to step KiGame, including neutral result ticks.
 * reset_match requests a normal full-health reset, never a reference seed. */
bool ki_session_step(KiSession *session, const KiGame *game, const unsigned held[2],
                     const unsigned pressed[2], bool confirm, bool back, unsigned output[2]);
bool ki_session_step_arcade_clock(KiSession *session, KiGame *game, const unsigned held[2],
                                  const unsigned pressed[2], bool confirm, bool back,
                                  unsigned output[2]);
unsigned ki_session_seconds(const KiSession *session);
unsigned ki_session_timeout_winner(const KiGame *game, unsigned mode);
bool ki_session_timeout_banner_visible(const KiSession *session, const KiGame *game);
bool ki_session_result_updates_pending(const KiGame *game);
/* Arcade stores the human first. Convert between session order and fight sides. */
unsigned ki_session_fight_side(const KiSession *, unsigned slot);
unsigned ki_session_cpu_mask(const KiSession *session);
const char *ki_session_phase_name(KiSessionPhase phase);

/* 07074–070A8 maps the recorded physical loser to the one-based winner.
 * 06EB8 preserves the first claim even if both defeat scripts finish. The
 * session can still show a draw. Only timeout mode 2 publishes zero. */
static inline unsigned ki_session_result_a1(const KiSession *session,
                                            const KiCombatRuntime *combat) {
    if (combat->result_mode == KI_RESULT_TIMEOUT_DRAW) {
        return 0;
    }
    if (combat->finishing.result_owner) {
        return 2u - (combat->finishing.result_owner & 1u);
    }
    /* A delayed finisher may still be waiting for its owner byte. */
    return session->winner < 2 ? ki_session_fight_side(session, session->winner) + 1 : 0;
}

/* The Arcade CPU driver publishes the initial countdown cue together
 * with the accepted actor update. Frontends still own the refill cue. */
static inline bool ki_session_cpu_ready(const KiSession *session) {
    return session->phase == KI_SESSION_READY && session->mode == KI_SESSION_ARCADE;
}

/* EC50 admits decisions at round count 32, before the first human input.
 * Count game ticks from reset, including the initial load tick. Demo and
 * Arcade enter READY through different session transitions. */
static inline bool ki_session_cpu_active(const KiSession *session, unsigned tick) {
    if (session->phase == KI_SESSION_ATTRACT_DEMO) {
        return tick >= KI_SESSION_CPU_START;
    }
    /* The caller has already selected a CPU mask, including diagnostic
     * bouts running through the versus frontend. */
    return session->phase == KI_SESSION_FIGHT ||
           (session->mode == KI_SESSION_ARCADE && session->phase == KI_SESSION_READY &&
            tick >= KI_SESSION_CPU_START);
}

/* The separate human input exception uses the pre-step session phase. */
static inline bool ki_session_eyedol_cpu_active(const KiSession *session) {
    return session->mode == KI_SESSION_ARCADE && session->characters[1] == KI_CHARACTER_EYEDOL &&
           (session->phase == KI_SESSION_FIGHT ||
            (session->phase == KI_SESSION_READY &&
             session->phase_ticks >= KI_SESSION_EYEDOL_CPU_START));
}

/* Original25c2c: six colors, skipping the other player; P1 updates first. */
unsigned ki_session_palette_next(unsigned color, unsigned other, int direction);
/* Original25910: eight shuffled carousel slots, then Spinal/Fulgore/Eyedol.
 * Includes the human's mirror; eleven bouts, including the final boss. */
void ki_session_ladder_init(KiSession *session, uint32_t seed);
/* Preview the next arena variant without consuming a draw. */
uint32_t ki_session_next_ladder_random(const KiSession *);
unsigned ki_session_arena(unsigned character, unsigned variant);
/* User-assigned pools, excluding unassigned bonus stages. Does not mutate RNG. */
const char *ki_session_enhanced_arena(unsigned character, uint32_t draw);
/* Explicit host debug entry, not earned ladder progress. Preview is read-only;
 * jump uses the ordinary match-load/bout initializer and disables record entry. */
unsigned ki_session_debug_ladder_opponent(const KiSession *session, unsigned bout);
bool ki_session_debug_jump_ladder(KiSession *session, unsigned bout);

static inline bool ki_session_attract(const KiSession *session) {
    return session->phase == KI_SESSION_ATTRACT_MOVIE ||
           session->phase == KI_SESSION_ATTRACT_DEMO ||
           session->phase == KI_SESSION_ATTRACT_RECORDS;
}

/* Host menu navigation is activity too; it never starts or skips a fight. */
void ki_session_activity(KiSession *session);
