#pragma once
#include "app_options.h"
#include "core/game/game.h"
#include "runtime/session.h"
#include "runtime/arcade_ai.h"
/* Live launches opt in automatically; tests opt in with --diagnostics-dir.
 * These are diagnostic witnesses, not a serialized host-session replay. */
#ifdef __cplusplus
extern "C" {
#endif
void ki_diagnostics_start(int argc, const char **argv);
KiAppPath ki_diagnostics_directory(void);
FILE *ki_diagnostics_ai_log(void);
void ki_diagnostics_maintain(void);
void ki_diagnostics_event(const char *phase, const KiGame *, const KiSession *,
                          const unsigned held[2], const unsigned edges[2], bool start, bool back,
                          const KiArcadeAi *);
void ki_diagnostics_checkpoint(const KiGame *, const KiSession *);
void ki_diagnostics_clean_finish(void);

#ifdef __cplusplus
}
#endif
