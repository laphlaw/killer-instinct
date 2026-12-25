#ifndef KI_APP_TRACE_H
#define KI_APP_TRACE_H
#include "core/game/game.h"
#include "runtime/session.h"
#include <stdio.h>

/* CSV schemas and row writers. Callers retain stream ownership and tick order. */
typedef struct {
    FILE *game, *state, *core_state, *session, *announcer, *scene, *particle, *projectile;
} KiAppTraceFiles;

void ki_app_trace_game_header(FILE *stream);
void ki_app_trace_projectile_header(FILE *stream);
void ki_app_trace_particle_header(FILE *stream);
void ki_app_trace_scene_header(FILE *stream);
void ki_app_trace_session_header(FILE *stream);
void ki_app_trace_announcer_header(FILE *stream);

void ki_app_trace_frame(const KiAppTraceFiles *files, const KiGame *game, const KiSession *session,
                        const KiInput input[2], const unsigned held[2], const unsigned edges[2]);
void ki_app_trace_session(FILE *stream, const KiSession *session, const KiGame *game,
                          const unsigned held[2], bool automatic_stage);
void ki_app_trace_announcer(FILE *stream, const KiGame *game);
#endif
