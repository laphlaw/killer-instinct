#ifndef KI_COMBAT_THREAT_H
#define KI_COMBAT_THREAT_H

#include "core/simulation/simulation.h"
#include "core/stages.h"

/* 06A24..06AB4: subtract in the arcade's world axes before rounding
 * down to whole units. Fighter depth is relative to projectile Z=68608.
 * MULT and ADDU retain the low word, then SLT compares signed values. */
static inline bool ki_combat_threat_in_range(const KiSimulation *simulation, unsigned target,
                                             uint32_t source_x, uint32_t source_z, unsigned radius) {
    const KiFighter *other = &simulation->fighters[target];
    uint32_t dx = (uint32_t)other->x_q8 - source_x;
    uint32_t dz = (uint32_t)other->depth_q8 + 68608u - source_z;
    if (simulation->stage >= KI1_STAGE_CASTLE_ROOFTOP &&
        simulation->stage <= KI1_STAGE_DESERT_ROOFTOP) {
        dx = 0u - dx;
        dz = 0u - dz;
    }
    /* Arithmetic shifts in unsigned storage to keep wrapping products defined. */
    dx = (dx >> 8) | (dx > INT32_MAX ? 0xff000000u : 0u);
    dz = (dz >> 8) | (dz > INT32_MAX ? 0xff000000u : 0u);
    if (radius == 255) {
        radius = 300;
    }
    uint32_t squared = dx * dx + dz * dz;
    return squared > INT32_MAX || squared <= radius * radius;
}

#endif
