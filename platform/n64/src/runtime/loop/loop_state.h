#pragma once
/* State of the main loop. The one GameLoop lives on main()'s stack, so it costs no
 * heap, and every frame starts with a fresh GameFrame. */

/* The arcade's game ticks per second, in millionths. */
#define TICK_RATE_UHZ 58981183ULL

/* Turns elapsed CPU ticks into due game ticks, without a fraction to lose. */
typedef struct {
    uint64_t tick_denominator; /* accumulator of one game tick */
    uint64_t catchup_quantum;  /* CPU ticks of one game tick, rounded up */
    uint64_t accumulator;      /* time that is due but has not been simulated */
    uint64_t previous;         /* when accumulator last grew */
    uint64_t last_frame_start;
    bool backlog_guard;
    unsigned backlog_yields;
} LoopClock;

/* Time that is due now, including what passed since the accumulator last grew. */
static uint64_t clock_due(const LoopClock *clock) {
    return clock->accumulator + (get_ticks() - clock->previous) * TICK_RATE_UHZ;
}

/* Presses held until the next game or session tick can use them. */
typedef struct {
    uint8_t attacks[2];
    bool up[2];
    bool resume_blocked[2]; /* ignore an attack held while a menu closed */
    unsigned menu_edges[2], menu_starts;
    bool menu_confirm, menu_back;
} LoopInput;

typedef struct {
    KiN64PracticeCheckpoint checkpoint;
    const char *notice;
    uint64_t notice_until;
    bool started, first_frame, reset_on_z_release;
    unsigned load_gaps;
} LoopPractice;

enum { COMBO_REWIND_SLOTS = 8, COMBO_REWIND_INTERVAL = 60 };

typedef struct {
    KiN64PracticeCheckpoint game;
    KiComboReplay replay;
    unsigned tick;
} LoopComboCheckpoint;

typedef struct {
    KiComboReplay replay;
    KiN64PracticeCheckpoint practice;
    LoopComboCheckpoint rewind[COMBO_REWIND_SLOTS];
    unsigned tick, row, option, step_hold;
    /* The catalog is open over a challenge; its stage stays loaded until the
     * player picks another challenge or goes back to Practice. */
    bool paused, rewound, reset_on_release, browsing;
} LoopCombo;

/* What the front end last put on screen. */
typedef struct {
    OpeningPicture opening;
    unsigned extras_revision;
    OpeningPicture extras_history[2];
    unsigned extras_history_next;
    int ladder_scroll;
    unsigned phase, backdrop;
    bool capture;

    struct {
        uint64_t start;
        unsigned tick, gaps;
    } ending_clock;
} LoopUi;

/* Set by the Z shortcuts, off at boot. */
typedef struct {
    bool profile, boxes;
    unsigned demo;
} LoopDebug;

typedef struct {
    KiN64ArenaRenderer stage;
    bool stage_loaded;
    bool emulator_log;
    bool usb_log; /* log text goes over SummerCart USB, which can wait for a host */
    LoopClock clock;
    LoopInput input;
    KiN64PlayerMenu player_menu;
    LoopPractice practice;
    LoopCombo combo;
    unsigned pause_hud_rows;
    bool pause_redraw;
    LoopUi ui;
    LoopDebug debug;
    unsigned frame_count, last_vi, last_audio_tick, last_sched_frame;
} GameLoop;

typedef struct {
    uint64_t start;
    unsigned interval_us;
    bool paused_at_start;

    joypad_buttons_t held[2], edge[2];
    joypad_buttons_t player_edge; /* both pads, for the player menu */
    unsigned connected_mask, physical_starts;
    bool can_pause, local_join, debug_start;
    KiInput input[2];

    bool pause_update; /* a redraw of the frozen fight under the pause menu */
    bool options_was_open, audio_toggle, debug_eyedol, hash_edge;

    bool handoff_present_pending, skipped_ladder;
    uint64_t early_stage_ticks;
    unsigned early_scroll;

    unsigned render_scroll, shape_count;
    unsigned cpu_us, prepare_us, acquire_us, draw_us, sprite_us, hud_us, overlay_us;
} GameFrame;

static void drop_fight_input(LoopInput *input) {
    input->attacks[0] = input->attacks[1] = 0;
    input->up[0] = input->up[1] = false;
}

static void drop_menu_input(LoopInput *input) {
    input->menu_edges[0] = input->menu_edges[1] = input->menu_starts = 0;
    input->menu_confirm = input->menu_back = false;
}

/* Whether this tick is the last one that is due. Call before its time is taken. */
static bool last_due_tick(const LoopClock *clock) {
    return clock->accumulator - clock->tick_denominator < clock->tick_denominator;
}

/* Start counting now, with no tick due. */
static void restart_clock(LoopClock *clock) {
    ki_io_pause_ticks = 0;
    clock->accumulator = 0;
    clock->previous = clock->last_frame_start = get_ticks();
}

/* Start counting now, with one tick due. */
static void restart_clock_at_tick(LoopClock *clock) {
    ki_io_pause_ticks = 0;
    clock->previous = get_ticks();
    clock->accumulator = clock->tick_denominator;
}
