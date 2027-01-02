#pragma once
#ifdef KI_CANYON_COLD_CONFIRM
#define KI_CABINET_CLOCK 1
#include "runtime/ai_clock/selection_title_ui.h"
#include "runtime/ai_clock/selection_clock.h"
#endif
#include "runtime/ai_clock/bout.h"
#include "platform/n64/src/diagnostics/session/session_hooks.h"
/* Either the input edges or the direct selection phase drive Canyon. */
#if defined(KI_CANYON_SELECTION) || defined(KI_CANYON_COLD_CONFIRM)
#ifndef KI_CANYON_TICKS
#define KI_CANYON_TICKS 175
#endif
enum { BOUT_TICKS = KI_CANYON_TICKS, BOUT_CANYON = 1 };
#else
enum { BOUT_TICKS = 818, BOUT_CANYON = 0 };
#endif
#undef KI_SESSION_ARCADE_OPENING
#define KI_SESSION_ARCADE_OPENING 0
static void castle_start(KiN64ArenaRenderer *, bool *, bool clocked, bool trace);
static bool castle_update(KiTickInput *, bool trace);
#undef KI_SESSION_START
#define KI_SESSION_START(stage, loaded, usb_log) castle_start(stage, loaded, true, true)
#undef KI_SESSION_CPU_RUN
#define KI_SESSION_CPU_RUN(step, record) ((void)(step), castle_update(record, true))
#undef KI_SESSION_TICK_INPUT
#define KI_SESSION_TICK_INPUT(record, stop)                                                        \
    {                                                                                              \
        if ((record)->tick >= BOUT_TICKS) {                                                        \
            stop;                                                                                  \
        }                                                                                          \
        castle_input(record);                                                                      \
    }
static void castle_input(KiTickInput *);
