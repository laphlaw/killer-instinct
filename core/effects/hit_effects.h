/* A process-wide effect pool with its data bank, for callers without a KiGame,
 * and the drawing of shadows, fighters, effect actors and particles into a
 * frame. */

#ifndef KI_HIT_EFFECTS_H
#define KI_HIT_EFFECTS_H
#include <ki_platform.h>
#include "core/simulation/simulation.h"
#include "effects.h"
extern unsigned ki_hit_effects_bytes, ki_hit_effects_load_us, ki_hit_effects_draw_us;
extern unsigned ki_hit_effects_active, ki_hit_effects_peak, ki_hit_effects_errors;
void ki_hit_effects_init(void);
void ki_hit_effects_reset(void);
void ki_hit_effects_spawn(const KiSimulation *, unsigned attacker, unsigned victim,
                          const uint8_t response[32], bool blocked);
void ki_hit_effects_begin_tick(const KiSimulation *);
void ki_hit_effects_tick(KiSimulation *);
void ki_hit_effects_project(const KiSimulation *);
void ki_hit_effects_order(unsigned actor, unsigned onebased_position);
/* Shadows, ordered original fighter bodies and transient effects together. */
void ki_hit_effects_draw(KiSurface *, const KiSimulation *);
#endif

const uint8_t *ki_hit_effects_bank(void);
void ki_hit_effects_draw_state(KiSurface *, const KiSimulation *, const KiEffectsState *);
