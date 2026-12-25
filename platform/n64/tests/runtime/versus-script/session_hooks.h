#pragma once
/* Ladder, versus clips and Options reset without a controller. */
#include "platform/n64/src/diagnostics/session/session_hooks.h"
#include <libdragon.h>

static void versus_script(joypad_buttons_t held[2], joypad_buttons_t edge[2], unsigned *connected,
                          unsigned frame, unsigned tick);
#undef KI_SESSION_CONTROLLERS
#define KI_SESSION_CONTROLLERS(held, edge, connected_mask, frame, tick)                            \
    versus_script(held, edge, connected_mask, frame, tick)
