#pragma once
#include "ki2_scenery_props.h"

enum { KI2_SPACESHIP_EFFECTS_BYTES = 16 };

typedef struct {
    Ki2ScenerySpaceship impact;
    uint8_t draw_level, draw_active;
    int8_t draw_shake;
} Ki2SpaceshipEffects;

/* Original01c40 pattern4 is a visual owner. The caller supplies its frame
 * phase separately from native KI1 combat; no simulation fields are changed. */
void ki2_spaceship_effects_camera_tick(Ki2SpaceshipEffects *, uint32_t frame);
void ki2_spaceship_effects_flash_tick(Ki2SpaceshipEffects *);
int ki2_spaceship_effects_codec(Ki2SpaceshipEffects *, uint8_t *out, const uint8_t *in);
