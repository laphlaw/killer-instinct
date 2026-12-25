#pragma once
#include "core/stages.h"

/* N64 presentation policy: exact retained flat catalog IDs, no Game coupling. */
static inline unsigned ki_n64_fighter_palette_cache_stage(unsigned stage) {
    switch (stage) {
    case KI1_STAGE_BOXING_GYM:
    case KI1_STAGE_CASTLE_INTERIOR:
    case KI1_STAGE_CHICAGO_ALLEY:
    case KI1_STAGE_MOUNTAIN_TEMPLE:
    case KI1_STAGE_CASTLE_ENTRANCE:
    case KI1_STAGE_TIGER_SHRINE:
    case KI1_STAGE_MOUNTAIN_SHRINE:
    case KI1_STAGE_ALTAR:
    case KI1_STAGE_SKULL_CHAMBER:
    case KI1_STAGE_LAVA_BRIDGE:
    case KI1_STAGE_INDUSTRIAL_WAREHOUSE:
        return 1;
    default:
        return 0;
    }
}

#define KI_FIGHTER_PALETTE_CACHE_STAGE(stage) ki_n64_fighter_palette_cache_stage(stage)
