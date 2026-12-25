#pragma once
#include "runtime/session.h"

/* Physical ports stay distinct from the shared logical P1-human Arcade slot. */
typedef struct {
    unsigned human_port;
} KiN64LocalPlayers;

enum {
    KI_N64_LOCAL_NONE,
    KI_N64_LOCAL_ARCADE,
    KI_N64_LOCAL_VERSUS,
    KI_N64_LOCAL_JOIN,
    KI_N64_LOCAL_CONFIRM
};

bool ki_n64_local_join_edge(const KiN64LocalPlayers *, const KiSession *, unsigned connected,
                            unsigned starts);
/* Call once per session tick, before frontend_step. held/pressed are mutable
 * PHYSICAL port words on entry, logical session words on return. Start edges
 * are separate from fighter buttons; caller clears the queued mask after use.
 * confirm is the existing host menu flag. No shared gameplay/AI is changed. */
unsigned ki_n64_local_players_input(KiN64LocalPlayers *, KiSession *, unsigned connected,
                                    unsigned starts, unsigned held[2], unsigned pressed[2],
                                    bool *confirm);
