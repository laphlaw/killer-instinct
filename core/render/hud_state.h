/* The values the HUD draws (life bars, timer, scores, offsets), kept as game
 * state so the HUD can be drawn without reading combat directly. */

#pragma once
#include <stdint.h>

enum { KI_HUD_OFFSET_STEP = 2, KI_HUD_OFFSET_MAX = 12 };

/* Original b7f0 clamps the signed score for the six-digit fight display. */
static inline unsigned ki_hud_display_score(uint32_t score) {
    if (score & UINT32_C(0x80000000)) {
        return 0;
    }
    return score > 999999 ? 999999 : score;
}

typedef struct {
    uint8_t character;
    uint16_t life_q8, display_q8;  /* original actor+0x54/+0x56, full bar0x7800 */
    uint8_t second_bar, flash_tip; /* actor+0x8f/+0xbb */
    uint8_t danger_tip;            /* original actor+0xe4 >=20, suppressed in finish state */
    uint32_t score;
} KiHudPlayer;

typedef struct {
    KiHudPlayer players[2];
    uint32_t tick;
    uint16_t timer;
    uint8_t timer_fraction, timer_visible;
} KiHudState;
