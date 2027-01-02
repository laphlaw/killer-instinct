#pragma once
#include "../bout-clock/session_hooks.h"
#undef KI_SESSION_START
#define KI_SESSION_START(stage, loaded, usb_log) castle_start(stage, loaded, true, false)
#undef KI_SESSION_CPU_RUN
#define KI_SESSION_CPU_RUN(step, record) ((void)(step), castle_update(record, false))
#undef KI_SESSION_TELEMETRY
#define KI_SESSION_TELEMETRY(due) ((void)(due), false)
static void castle_present(unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned);
#undef KI_SESSION_FRAME_SHOWN
#define KI_SESSION_FRAME_SHOWN(vi, cpu, prepare, acquire, draw, sprites, hud, scroll)              \
    castle_present(vi, cpu, prepare, acquire, draw, sprites, hud)
