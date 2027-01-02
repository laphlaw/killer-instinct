#pragma once
#include "../bout-clock-pace/session_hooks.h"
#undef KI_SESSION_START
#define KI_SESSION_START(stage, loaded, usb_log) castle_start(stage, loaded, false, false)
#undef KI_SESSION_CPU_RUN
#define KI_SESSION_CPU_RUN(step, record) ((void)castle_update, step(record))
