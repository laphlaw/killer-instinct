#pragma once
#include <stdint.h>
#include <surface.h>

/* Real-time tiny3d recreation of attract scene 85 (the Killer Instinct
 * logo). Callers pass the 0-based source picture (two ticks each), as the
 * movie path would show. */
enum { KI_LOGO_PICTURES = 146 };

void ki_n64_kilogo_draw(surface_t *target, unsigned picture);
void ki_n64_kilogo_release(void);
