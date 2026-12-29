#pragma once
#include "platform/n64/src/diagnostics/session/session_hooks.h"
#include <libdragon.h>

static void ladder_controls(joypad_buttons_t held[2], joypad_buttons_t edge[2],
                            unsigned *connected);
static void ladder_shorten_fight(void);

#undef KI_SESSION_CONTROLLERS
#define KI_SESSION_CONTROLLERS(held, edge, connected, frame, tick)                                 \
    ladder_controls(held, edge, connected)
#undef KI_SESSION_TICK_DONE
#define KI_SESSION_TICK_DONE(advance, record, stop) ladder_shorten_fight()
