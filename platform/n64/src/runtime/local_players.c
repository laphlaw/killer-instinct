#include "local_players.h"
#include <string.h>

bool ki_n64_local_join_edge(const KiN64LocalPlayers *l, const KiSession *s, unsigned connected,
                            unsigned starts) {
    return s && l && (connected & 3) == 3 && ki_session_can_join(s, l->human_port, starts);
}

unsigned ki_n64_local_players_input(KiN64LocalPlayers *l, KiSession *s, unsigned connected,
                                    unsigned starts, unsigned held[2], unsigned pressed[2],
                                    bool *confirm) {
    unsigned event = KI_N64_LOCAL_NONE;
    connected &= 3;
    unsigned raw_starts = starts & 3;
    starts = raw_starts & connected;
    /* A disconnected port cannot navigate or confirm through stale state. */
    for (unsigned p = 0; p < 2; ++p) {
        if (!(connected & (1u << p))) {
            held[p] = pressed[p] = 0;
        }
    }
    if (raw_starts) {
        *confirm = false;
    }
    if (starts && (s->phase == KI_SESSION_TITLE || ki_session_attract(s))) {
        s->mode = KI_SESSION_ARCADE;
        s->bout = 0;
        s->continuing = false;
        memset(s->opponents, 0, sizeof s->opponents);
        s->input_player = l->human_port = (starts & 1) ? 0 : 1;
        event = KI_N64_LOCAL_ARCADE;
        *confirm = true; /* Existing shared title/attract transition consumes entry. */
    } else if (ki_n64_local_join_edge(l, s, connected, starts)) {
        ki_session_join(s, l->human_port, held);
        pressed[0] = pressed[1] = 0;
        return KI_N64_LOCAL_JOIN;
    }
    if (s->phase == KI_SESSION_VERSUS_CONTINUE) {
        ki_session_cabinet_input(s, 0, starts);
        return event;
    }
    if (s->mode == KI_SESSION_ARCADE && l->human_port == 1) {
        unsigned t = held[0];
        held[0] = held[1];
        held[1] = t;
        t = pressed[0];
        pressed[0] = pressed[1];
        pressed[1] = t;
        starts = ((starts & 1) << 1) | ((starts & 2) >> 1);
    }
    if (event) {
        for (unsigned p = 0; p < 2; ++p) {
            s->wake_held[p] = held[p];
        }
        return event;
    }
    if (ki_session_can_join(s, l->human_port, 3)) {
        /* Until the other player joins, only the active port can operate Arcade. */
        held[1] = pressed[1] = 0;
    }
    if (starts && s->phase == KI_SESSION_SELECT) {
        /* Shared bool confirm locks BOTH versus slots: translate fresh Start to the
         * matching ordinary attack edge instead, retaining independent selection. */
        for (unsigned p = 0; p < 2; ++p) {
            if (starts & (1u << p)) {
                pressed[p] |= 16;
            }
        }
        return KI_N64_LOCAL_CONFIRM;
    }
    if (starts) {
        *confirm = true; /* Existing menu and solo continue semantics. */
    }
    return event;
}
