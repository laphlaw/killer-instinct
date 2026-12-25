#pragma once
/* Print the settings the game boots with, then again in each arena. */
#include "platform/n64/src/diagnostics/session/session_hooks.h"

typedef struct {
    unsigned *audio_tick, *vi;
    uint64_t *previous, *frame_start, *accumulator;
} KiSessionClocks;

static void startup_boot(bool usb_log);
static bool startup_between_bouts(KiN64ArenaRenderer *, bool *, KiSessionClocks);
static void startup_walk(KiTickInput *);

#undef KI_SESSION_ARCADE_OPENING
#define KI_SESSION_ARCADE_OPENING 0
#undef KI_SESSION_START
#define KI_SESSION_START(stage, stage_loaded, usb_log) startup_boot(usb_log)
#undef KI_SESSION_BETWEEN_BOUTS
#define KI_SESSION_BETWEEN_BOUTS(stage, stage_loaded, frame, clocks, restart)                      \
    if (startup_between_bouts(stage, stage_loaded, clocks))                                        \
    restart
#undef KI_SESSION_RAW_INPUT
#define KI_SESSION_RAW_INPUT(read) ((void)(id), (joypad_inputs_t){0})
#undef KI_SESSION_TICK_INPUT
#define KI_SESSION_TICK_INPUT(record, stop) startup_walk(record)
#undef KI_SESSION_TELEMETRY
/* Never true, but the condition still counts as used. */
#define KI_SESSION_TELEMETRY(due) (false && (due))
