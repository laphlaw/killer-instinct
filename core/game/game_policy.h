#pragma once

/* What a renderer lets the game tick skip. The N64 game uses
 * platform/n64/src/policy/game/core/game/game_policy.h instead. */

/* The renderer projects the stage's static points itself. */
#define KI_COMPACT_CASTLE_ROOFTOP 0
#define KI_COMPACT_DESERT_ROOFTOP 0
#define KI_COMPACT_CHICAGO_ROOFTOP 0

/* KI_PROJECT_CHICAGO_FALL projects the points that the fall scene draws. */
#define KI_COMPACT_CHICAGO_FALL 0
#define KI_PROJECT_CHICAGO_FALL(scene, motion) ((void)0)

/* Context a crash report may keep of the tick. */
#define KI_GAME_CRASH_TICK(g, s, in, raw14) ((void)0)
