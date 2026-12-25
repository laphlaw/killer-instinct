/* Fighter sprite loading, caching and drawing, with timing counters for the
 * platform's performance display. */

#pragma once
#include <ki_platform.h>
#include "core/simulation/simulation.h"
#include "core/game/game.h"
void ki_fighters_init(void);
void ki_fighters_reset(void);
void ki_fighters_tick(const KiSimulation *sim);
void ki_fighters_draw(KiSurface *frame, const KiSimulation *sim);
extern unsigned ki_fighters_load_us, ki_fighters_bytes;

unsigned ki_fighter_group(unsigned p);
unsigned ki_fighter_frame(unsigned p);

extern unsigned ki_fighters_prepare_us, ki_fighters_run_bytes;

/* Costs for the most recent rendered frame; cartridge loads include DFS/PI. */
extern unsigned ki_fighters_last_transfer_us, ki_fighters_last_decode_us,
    ki_fighters_last_transfer_bytes;
extern unsigned ki_fighters_cache_misses, ki_fighters_transfer_total_bytes,
    ki_fighters_max_transfer_us;

/* Split pass for original transient-effect depth ordering. */
void ki_fighters_draw_begin(KiSurface *frame, const KiSimulation *sim);
void ki_fighters_draw_player(KiSurface *frame, const KiSimulation *sim, unsigned player);
void ki_fighters_draw_end(KiSurface *frame);

/* Presentation only; never advances the game or its random streams. */
void ki_fighters_present(const KiGame *);
void ki_fighters_tint(KiSurface *, const KiFinishingState *, unsigned danger_dialog);
void ki_fighters_flash(KiSurface *, unsigned);
void ki_fighters_tint_after_actors(KiSurface *, const KiFinishingState *);

static inline void ki_fighters_finish(KiSurface *frame, const KiFinishingState *f) {
    /* 01b0c applies a strong tint to the composed scene before the flash. */
    if (f->tint > 32) {
        ki_fighters_tint_after_actors(frame, f);
    }
    ki_fighters_flash(frame, f->flash_draw);
}

/* The arcade draws tint levels 0–32 before actors and higher levels after. */
static inline unsigned ki_fighter_tint_delta(unsigned level, unsigned mask) {
    unsigned n = level >> 2;
    return (n | (n << 5) | (n << 10)) & mask;
}

void ki_fighters_draw_projectile(KiSurface *, const KiEffect *);
void ki_fighters_draw_resource(KiSurface *, const KiParticle *, const int32_t[3]);

/* The arcade selects the character bank for shots and copied poses by actor
 * +55. A cinematic load can replace a group in that bank. */
static inline unsigned ki_fighter_effect_cinematic(const KiFinishingState *finishing,
                                                   const KiEffect *effect, unsigned group) {
    return finishing && (effect->type == 18 || effect->type == 30) && group < 200
               ? finishing->groups[effect->character][group]
               : 0;
}

static inline const uint16_t *ki_fighter_additive_palette(unsigned character, bool alternate,
                                                          bool cinematic, unsigned override,
                                                          const uint16_t palettes[14][32],
                                                          const uint16_t *player_gradient) {
    /* Spinal's sword scripts select gradients during regular attacks too. */
    if (override && (cinematic || character == KI_CHARACTER_SPINAL)) {
        return palettes[override - 1];
    }
    if (player_gradient) {
        return player_gradient;
    }
    return palettes[alternate || character == KI_CHARACTER_SPINAL ? 7
                    : character == KI_CHARACTER_CINDER            ? 1
                    : character == KI_CHARACTER_ORCHID            ? 6
                    : character == KI_CHARACTER_FULGORE           ? 7
                                                                  : 0];
}

/* 10cbc moves the gradient pointer backwards into a zero-filled prefix. */
static inline const uint16_t *ki_fighter_glow_gradient(const uint16_t *palette, unsigned phase,
                                                       uint16_t faded[32]) {
    unsigned shift = (phase & 0x3e) >> 1;
    if (!shift) {
        return palette;
    }
    for (unsigned i = 0; i < 32; ++i) {
        faded[i] = i < shift ? 0 : palette[i - shift];
    }
    return faded;
}

/* Optional palette and gradient from the platform; NULL goes back to the
 * assets' defaults. Copied here; affects drawing only. */
void ki_fighters_palette(unsigned player, const uint16_t colors[128], const uint16_t gradient[32]);

/* The arcade body palettes (little-endian), for projectiles whose +8C picks a
 * palette. Not copied; must stay valid. */
void ki_fighters_source_palettes(const uint8_t *, unsigned count);
