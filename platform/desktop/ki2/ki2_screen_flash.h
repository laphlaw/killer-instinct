#pragma once
#include <stdint.h>
/* Original0269c/026a8 framebuffer operation with threshold29. Amount/mode
 * are the two original7a64/7a65 bytes; all76800 BGR555 words are retained.
 * Trigger publication, countdown and ordered background/scene calls are
 * separate owners, including the caller's zero-level bypass. No source stage8 threshold32 profile
 * is implied. */
int ki2_screen_flash(uint16_t pixels[76800], unsigned amount, unsigned mode);
/* Original14704..14720 preserves the high byte and decrements nonzero low. */
uint16_t ki2_screen_flash_advance(uint16_t trigger);
