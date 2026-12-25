#pragma once
/* Replay packed finishers in an emulator. Compiled into main.c by a build with
 * N64_FINISHER_REPLAYS=<replay directory>. */
#ifndef KI_N64_FINISHER_REPLAYS
#define KI_N64_FINISHER_REPLAYS 0
#endif
#if KI_N64_FINISHER_REPLAYS
#include "platform/n64/tests/runtime/release_finisher_replay.h"
#define KI_FINISHER_REPLAY_ARM(emulator, stage)                                                    \
    do {                                                                                           \
        if (emulator)                                                                              \
            arm_release_finisher_replay(stage);                                                    \
    } while (0)
#else
#define KI_FINISHER_REPLAY_ARM(emulator, stage) ((void)0)
#endif
