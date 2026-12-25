#pragma once
/* Report each cinematic pose to the finisher replay driver in main.c. */
#ifndef KI_N64_FINISHER_REPLAYS
#define KI_N64_FINISHER_REPLAYS 0
#endif
#if KI_N64_FINISHER_REPLAYS
#include <stdint.h>
void ki_n64_finisher_replay_pose(unsigned player, unsigned character, unsigned cinematic,
                                 unsigned frame, const uint8_t *pixels, unsigned bytes);
#define KI_FINISHER_REPLAY_POSE(player, character, cinematic, frame, view)                         \
    do {                                                                                           \
        if (cinematic)                                                                             \
            ki_n64_finisher_replay_pose(player, character, (cinematic) - 1, frame, (view).pixels,  \
                                        (view).bytes);                                             \
    } while (0)
#else
#define KI_FINISHER_REPLAY_POSE(player, character, cinematic, frame, view) ((void)0)
#endif
