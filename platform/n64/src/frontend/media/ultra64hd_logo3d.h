#pragma once
#include <surface.h>

/* Real-time Ultra 64 scene redone after a modern HD remake's shot: 225
 * pictures at 30 per second. */
enum { KI_ULTRA64HD_PICTURES = 225 };

void ki_n64_ultra64hd_draw(surface_t *target, unsigned picture);
void ki_n64_ultra64hd_release(void);
