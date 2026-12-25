#pragma once
/* Seeded in-engine bouts. See session_driver.h for the implementation. */
#include "platform/n64/src/diagnostics/session/session_hooks.h"

typedef struct {
    unsigned stage, p1, p2, seed, detail;
} ExploreCase;

#include "fight-explorer-cases.h"

typedef struct {
    unsigned *audio_tick, *vi;
    uint64_t *previous, *frame_start, *accumulator;
} KiSessionClocks;

static void explore_start(KiN64ArenaRenderer *, bool *, bool usb_log);
static bool explore_between_bouts(KiN64ArenaRenderer *, bool *, unsigned frame, KiSessionClocks);
static bool explore_tick_input(KiTickInput *);
static bool explore_cpu_stopped(const KiArcadeAi *);
static bool explore_tick_done(bool advance, const KiTickInput *);
static bool explore_skip_frame(void);
static void explore_sound_event(const KiSoundEvent *);

#if EXPLORE_SCANOUT
static void explore_scan_submit(const surface_t *, unsigned);
#undef KI_SESSION_BEFORE_PRESENT
#define KI_SESSION_BEFORE_PRESENT(fb, tick) explore_scan_submit(fb, tick)
#endif

/* The explorer owns bout entry. */
#undef KI_SESSION_ARCADE_OPENING
#define KI_SESSION_ARCADE_OPENING 0
#undef KI_SESSION_START
#define KI_SESSION_START(stage, stage_loaded, usb_log) explore_start(stage, stage_loaded, usb_log)
#undef KI_SESSION_BETWEEN_BOUTS
#define KI_SESSION_BETWEEN_BOUTS(stage, stage_loaded, frame, clocks, restart)                      \
    if (explore_between_bouts(stage, stage_loaded, frame, clocks))                                 \
    restart
#undef KI_SESSION_RAW_INPUT
#define KI_SESSION_RAW_INPUT(read) ((void)(id), (joypad_inputs_t){0})
#undef KI_SESSION_CPU_STEP
#define KI_SESSION_CPU_STEP(ok, cpu, stop)                                                         \
    if (!(ok) && explore_cpu_stopped(cpu))                                                         \
    stop
#undef KI_SESSION_TICK_DONE
#define KI_SESSION_TICK_DONE(advance, record, stop)                                                \
    if (explore_tick_done(advance, record))                                                        \
    stop
#undef KI_SESSION_SOUND
#define KI_SESSION_SOUND(event) explore_sound_event(event)
#undef KI_SESSION_FRAME_READY
#define KI_SESSION_FRAME_READY(skip)                                                               \
    if (explore_skip_frame())                                                                      \
    skip
#undef KI_SESSION_USB_QUIET
#define KI_SESSION_USB_QUIET(quiet) true
/* Measure without the game's periodic log lines. */
#undef KI_SESSION_TELEMETRY
/* Never true, but the condition still counts as used. */
#define KI_SESSION_TELEMETRY(due) (false && (due))

#if EXPLORE_FULL_BOUTS
static bool explore_full_submit(unsigned cpu_us, unsigned draw_us, unsigned sprite_us,
                                unsigned hud_us);
#undef KI_SESSION_PRESSED
#define KI_SESSION_PRESSED(read) ((joypad_buttons_t){0})
#undef KI_SESSION_CAPTURE_FRAME
#define KI_SESSION_CAPTURE_FRAME(cpu, draw, sprites, hud)                                          \
    explore_full_submit(cpu, draw, sprites, hud)
#undef KI_SESSION_LOG_PREFIX
#define KI_SESSION_LOG_PREFIX "KIPA"
#else
static void explore_frame(uint64_t now, unsigned vi, unsigned cpu, unsigned prepare,
                          unsigned acquire, unsigned draw, unsigned sprites, unsigned hud,
                          unsigned scroll);
#undef KI_SESSION_TICK_INPUT
#define KI_SESSION_TICK_INPUT(record, stop)                                                        \
    if (!explore_tick_input(record))                                                               \
    stop
#undef KI_SESSION_FRAME_SHOWN
#if EXPLORE_FRAMES
static void explore_frames_shown(surface_t *fb, unsigned scroll);
#define KI_SESSION_FRAME_SHOWN(vi, cpu, prepare, acquire, draw, sprites, hud, scroll)              \
    explore_frames_shown(fb, scroll)
#else
#define KI_SESSION_FRAME_SHOWN(vi, cpu, prepare, acquire, draw, sprites, hud, scroll)              \
    explore_frame(get_ticks(), vi, cpu, prepare, acquire, draw, sprites, hud, scroll)
#endif
#endif
