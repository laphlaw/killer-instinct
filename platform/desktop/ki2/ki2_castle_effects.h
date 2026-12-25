#pragma once
#include "ki2_museum_effects.h"
/* Same16-byte explicit clock/controller envelope, distinct original bounds
 * and broken-flag admission. No native fighter movement is changed. */
typedef Ki2MuseumEffects Ki2CastleEffects;

enum { KI2_CASTLE_EFFECTS_BYTES = 16 };

void ki2_castle_effects_reset(Ki2CastleEffects *);
int ki2_castle_effects_codec(Ki2CastleEffects *, uint8_t *out, const uint8_t *in);
