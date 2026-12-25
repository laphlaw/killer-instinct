#pragma once
#include "arena_catalog.h"
#include "core/stages.h"

static inline unsigned ki_n64_flat_stage_next(unsigned id) {
    for (unsigned i = 0; i < KI_N64_FLAT_STAGE_COUNT; ++i) {
        if (ki_flat_arenas[i].id == id) {
            return ki_flat_arenas[(i + 1) % KI_N64_FLAT_STAGE_COUNT].id;
        }
    }
    return ki_flat_arenas[0].id;
}

static inline unsigned ki_n64_stage_menu_next(unsigned id) {
    if (id == KI1_STAGE_MOUNTAIN_TEMPLE) {
        return KI1_STAGE_CANYON;
    }
    if (id == KI1_STAGE_CANYON) {
        return KI1_STAGE_COLISEUM;
    }
    if (id == KI1_STAGE_COLISEUM) {
        return KI1_STAGE_SKY_PLATFORM;
    }
    if (id == KI1_STAGE_SKY_PLATFORM) {
        return KI1_STAGE_DESERT_ROOFTOP;
    }
    if (id == KI1_STAGE_DESERT_ROOFTOP) {
        return KI1_STAGE_CASTLE_ROOFTOP;
    }
    if (id == KI1_STAGE_CASTLE_ROOFTOP) {
        return KI1_STAGE_CHICAGO_ROOFTOP;
    }
    return ki_n64_flat_stage_next(id == KI1_STAGE_CHICAGO_ROOFTOP ? KI1_STAGE_MOUNTAIN_TEMPLE : id);
}

/* N64's available KI1 pairs from the desktop Enhanced stage pools.
 * The original Ladder already chooses either of Eyedol's two stages. */
static inline unsigned ki_n64_ladder_alternate(unsigned primary) {
    switch (primary) {
    case KI1_STAGE_CASTLE_INTERIOR:
        return KI1_STAGE_CASTLE_ENTRANCE;
    case KI1_STAGE_CHICAGO_ROOFTOP:
        return KI1_STAGE_CHICAGO_ALLEY;
    case KI1_STAGE_MOUNTAIN_TEMPLE:
        return KI1_STAGE_MOUNTAIN_SHRINE;
    case KI1_STAGE_CASTLE_ROOFTOP:
        return KI1_STAGE_SKULL_CHAMBER;
    default:
        return primary;
    }
}
