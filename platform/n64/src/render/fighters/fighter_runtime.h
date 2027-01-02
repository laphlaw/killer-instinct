#pragma once
#include "core/render/fighters.h"
#include "platform/n64/src/io/fighter_bank.h"

const KiN64FighterBank *ki_n64_fighter_bank(bool glow);

void ki_fighters_prepare_early(KiSurface *frame, const KiGame *game);
void ki_fighters_prepare_draw(KiSurface *frame, const KiSimulation *simulation);
void ki_n64_body_cache_set(bool enabled);
uint32_t ki_n64_fighter_glow_overlay(void);

enum { KI_N64_FROST_OFF, KI_N64_FROST_FILTERED, KI_N64_FROST_ORIGINAL };

extern unsigned ki_n64_glacius_frost;
extern bool ki_n64_sabrewulf_bats;
void ki_n64_glow_mode(unsigned enabled);
void ki_n64_glow_stats(unsigned out[5]);
void ki_n64_fighters_tint_native(KiSurface *frame, const KiFinishingState *f, unsigned danger);
bool ki_n64_danger_tint_queue(const uint16_t *source, uint16_t *destination, unsigned level);
void ki_n64_effect_tint_release(void);
bool ki_n64_flash_convert_allowed(const uint16_t *source, const uint16_t *destination,
                                  unsigned level);
void ki_n64_flash_convert(const uint16_t *source, uint16_t *destination, unsigned level);
/* Single synchronous battle step. Never retain scratch through a phase
 * change. NULL means unavailable or oversized. Release only on success. */
void *ki_n64_fighter_clock_acquire(unsigned bytes);
void ki_n64_fighter_clock_release(void);
/* Only valid during the clock lease, until another body lookup. */
const uint8_t *ki_n64_fighter_clock_frame(unsigned player, unsigned character, unsigned group,
                                          unsigned frame, unsigned *bytes);
void ki_n64_fighter_selection_acquire(uint16_t *backdrops[4]);
void ki_n64_fighter_selection_release(void);
