/* The arcade's damage calculation for a normal hit between two human
 * players. */

#ifndef KI_DAMAGE_H
#define KI_DAMAGE_H
#include <stdint.h>
#include "core/ai/cpu_ai_damage.h"
#include <stdbool.h>

/* Two-human normal-hit path, original 0x88009744 / 0x88009944..0x88009c50.
 * The arcade samples CP0 Count, so callers supply a random count independently
 * of rendering. Arithmetic/order is preserved; this is not a damage lookup. */
typedef struct {
    unsigned attacker_life, victim_life;
    bool attacker_second, victim_second;
    unsigned attacker_danger;
    unsigned hit_scale;        /* Original 0x88033dcc[hit_count], first hit 256. */
    bool victim_half_damage;   /* Actor +0xdf, danger/recovery state. */
    int16_t quarter_threshold; /* Actor +0xfa, signed comparison. */
} KiDamageContext;

static inline unsigned ki_damage_scaled(unsigned raw, const KiDamageContext *c,
                                        bool human_eyedol_hits_cpu, bool special,
                                        uint8_t adjustment) {
    raw += raw >> 2;
    if (c->attacker_danger >= 15) {
        raw *= 2;
    }
    if (special) {
        raw = ki_cpu_ai_damage_special(raw, adjustment);
    }
    int attacker = (int)c->attacker_life + (c->attacker_second ? 0 : 0x8000);
    int victim = (int)c->victim_life + (c->victim_second ? 0 : 0x8000);
    int delta = (victim - attacker) >> 8;
    int factor = 256;
    if (c->victim_second || delta >= 0) {
        factor += delta;
        if (factor < 208) {
            factor = 208;
        }
        if (factor > 320) {
            factor = 320;
        }
    }
    unsigned damage = ((factor * raw) >> 16) * c->hit_scale;
    if (c->victim_half_damage) {
        damage >>= 1;
    }
    /* 09bd0–09c00 checks the physical attacking actor, not projectile owner.
     * Subtraction precedes the final quarter-threshold rule. */
    if (human_eyedol_hits_cpu) {
        damage -= damage >> 2;
    }
    if ((int)c->victim_life < c->quarter_threshold) {
        damage >>= 2;
    }
    return damage;
}

static inline unsigned ki_damage_q8_owned(unsigned base, unsigned range, uint32_t random_count,
                                          const KiDamageContext *c, bool human_eyedol_hits_cpu) {
    unsigned raw = (base << 8) + (range ? random_count % (range << 8) : 0);
    return ki_damage_scaled(raw, c, human_eyedol_hits_cpu, false, 0);
}

static inline unsigned ki_damage_q8(unsigned base, unsigned range, uint32_t random_count,
                                    const KiDamageContext *c) {
    return ki_damage_q8_owned(base, range, random_count, c, false);
}
#endif
