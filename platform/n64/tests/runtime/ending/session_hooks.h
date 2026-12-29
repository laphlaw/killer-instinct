#pragma once
#include "platform/n64/src/diagnostics/session/session_hooks.h"

#undef KI_SESSION_ARCADE_OPENING
#define KI_SESSION_ARCADE_OPENING 0
#undef KI_SESSION_START
#define KI_SESSION_START(stage, loaded, usb) ending_start()
/* Keep the CPU boss flag for the knockout, but supply neutral inputs instead of AI. */
#undef KI_SESSION_CPU_ENABLED
#define KI_SESSION_CPU_ENABLED(mask) false
#undef KI_SESSION_TICK_INPUT
#define KI_SESSION_TICK_INPUT(record, stop) ending_input(record)
#undef KI_SESSION_BETWEEN_BOUTS
#define KI_SESSION_BETWEEN_BOUTS(stage, loaded, count, clocks, restart) ending_observe(loop)

static void ending_start(void);
static void ending_input(KiTickInput *input);
