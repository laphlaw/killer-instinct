#pragma once
#include "runtime/ai_clock/bout.h"
#include "platform/n64/src/diagnostics/session/session_hooks.h"
#undef KI_SESSION_ARCADE_OPENING
#define KI_SESSION_ARCADE_OPENING 0
static void castle_start(KiN64ArenaRenderer *, bool *);
static bool castle_update(KiTickInput *);
#undef KI_SESSION_START
#define KI_SESSION_START(stage, loaded, usb_log) castle_start(stage, loaded)
#undef KI_SESSION_CPU_RUN
#define KI_SESSION_CPU_RUN(step, record) ((void)(step), castle_update(record))
#undef KI_SESSION_TICK_INPUT
#define KI_SESSION_TICK_INPUT(record, stop)                                                        \
    {                                                                                              \
        if ((record)->tick >= 818) {                                                               \
            stop;                                                                                  \
        }                                                                                          \
        castle_input(record);                                                                      \
    }
static void castle_input(KiTickInput *);
