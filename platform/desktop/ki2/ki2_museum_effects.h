#pragma once
#include "ki2_scenery_props.h"

enum { KI2_MUSEUM_EFFECTS_BYTES = 16 };

typedef struct {
    Ki2SceneryDestruction destruction;
    uint8_t draw_level, draw_mode;
} Ki2MuseumEffects;

void ki2_museum_effects_reset(Ki2MuseumEffects *);
/* Capture the post-actor gate's input, then run the separate original14704
 * clock. Called once by stage tick, including actor-freeze ticks, never draw. */
void ki2_museum_effects_tick(Ki2MuseumEffects *);
int ki2_museum_effects_codec(Ki2MuseumEffects *, uint8_t *out, const uint8_t *in);
