/* Sound requests the game hands to the platform, and the announcer state
 * that decides which announcer and music cues play. */

#pragma once
#include <stdint.h>

/* One sound request, sent in arcade actor order. Selector zero is silent.
 * The platform picks among random variants and plays the sound; doing so
 * must not touch the game RNG or game state. character is the game's own
 * character ID, not the arcade's. */
typedef struct {
    uint32_t tick, source;
    uint16_t value;
    uint8_t character, side, direct, suppression;
} KiSoundEvent;

typedef void (*KiSoundSink)(void *, const KiSoundEvent *);

/* The arcade's HUD queue at 0x7B60..63 and the byte at 0x622B that mutes
 * high-numbered commands. */
typedef struct {
    uint8_t timer[2], count[2], suppression, danger_dialog;
    uint16_t ultra_mode; /* arcade 0x9F12: 1 active, 2 completed, 0 reset. */
    /* Bits 0/1 remember each player's low-life notice (actor +0xDB), per
     * bar; bit 2 means the stage cue at 0x8509 has played; bit 3 latches the
     * Ultra ending cue. */
    uint8_t music_flags;
    uint32_t bonus[2];             /* arcade 0x7B70/74: result amount. */
    uint32_t best_combo_amount[2]; /* arcade 0x6218/621C, updated with +0xE7. */
} KiAnnouncerState;
