#pragma once
#include "runtime/session.h"

/* Enhanced-only native PoC. The corpse is presentation state, outside the
 * two combat actors and canonical arcade checkpoints. */
typedef struct {
    bool active;
    uint32_t rng;
    KiEffect corpse;
} KiEndurance;

bool ki_endurance_first_opponent(const KiEndurance *, const KiSession *, const KiGame *,
                                 bool enhanced);
bool ki_endurance_music_low(const KiGame *);
bool ki_endurance_suppress_sound(const KiEndurance *, const KiSession *, const KiGame *, bool,
                                 const KiSoundEvent *);
/* Call immediately after combat and before session outcome selection. Returns true exactly on
 * replacement. Disabling Enhanced mid-bout does not erase an already earned second fight. */
bool ki_endurance_step(KiEndurance *, KiSession *, KiGame *, bool enhanced);
void ki_endurance_reset(KiEndurance *);
/* Reproject the inert body with the current camera, without tracking it. */
KiEffect ki_endurance_corpse(const KiEndurance *, const KiGame *);
