#pragma once
#include "arena_catalog.h"
#include "core/stages.h"

static inline bool ki_arena_is_projected(unsigned arena) {
    return arena == KI1_STAGE_DESERT_ROOFTOP || arena == KI1_STAGE_SKY_PLATFORM ||
           arena == KI1_STAGE_CASTLE_ROOFTOP || arena == KI1_STAGE_CHICAGO_ROOFTOP;
}

static inline bool ki_arena_uses_software_renderer(unsigned arena) {
    return arena == KI1_STAGE_CANYON || arena == KI1_STAGE_COLISEUM || ki_arena_is_projected(arena);
}

static inline bool ki_arena_is_layered(unsigned arena) {
    return arena == KI1_STAGE_CANYON || arena == KI1_STAGE_COLISEUM;
}

static inline const KiArenaSpec *ki_arena_special_spec(unsigned arena) {
    static const KiArenaSpec special[] = {
        {KI1_STAGE_COLISEUM, "Reactor", "/reactor/cache.bin", 0, 0, 0, {20, 21, 21, 23}, 0, 0},
        {KI1_STAGE_CANYON, "Canyon", "/canyon/cache.bin", 0, 0, 0, {36, 37, 37, 38}, 0, 0},
        {KI1_STAGE_DESERT_ROOFTOP, "Sunset", "/stage8/cache.bin", 0, 0, 0, {20, 21, 21, 23}, 0, 0},
        {KI1_STAGE_SKY_PLATFORM, "Sky", "/stage9/cache.bin", 0, 0, 0, {44, 45, 45, 47}, 0, 0},
        {KI1_STAGE_CASTLE_ROOFTOP, "Storm", "/stage6/cache.bin", 0, 0, 0, {66, 67, 67, 69}, 0, 0},
        {KI1_STAGE_CHICAGO_ROOFTOP,
         "Moonlit roof",
         "/stage7/cache.bin",
         0,
         0,
         0,
         {44, 45, 45, 47},
         0,
         0},
    };
    for (unsigned i = 0; i < sizeof special / sizeof *special; ++i) {
        if (special[i].id == arena) {
            return &special[i];
        }
    }
    return NULL;
}
