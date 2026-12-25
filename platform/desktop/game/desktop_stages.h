#pragma once
#include "core/stages.h"

/* The desktop's own stage order: positions in its stage table, not arcade IDs.
 * KI1 stages come first, then the KI2 pack in the order of its catalog. */
#define DESKTOP_KI1_STAGES(X)                                                                      \
    X(MOUNTAIN_TEMPLE)                                                                             \
    X(CASTLE_INTERIOR)                                                                             \
    X(BOXING_GYM)                                                                                  \
    X(TIGER_SHRINE)                                                                                \
    X(MOUNTAIN_SHRINE)                                                                             \
    X(ALTAR)                                                                                       \
    X(LAVA_BRIDGE)                                                                                 \
    X(INDUSTRIAL_WAREHOUSE)                                                                        \
    X(CASTLE_ENTRANCE)                                                                             \
    X(SKULL_CHAMBER)                                                                               \
    X(CHICAGO_ALLEY)                                                                               \
    X(COLISEUM)                                                                                    \
    X(CANYON)                                                                                      \
    X(SKY_PLATFORM)                                                                                \
    X(DESERT_ROOFTOP)                                                                              \
    X(CHICAGO_ROOFTOP)                                                                             \
    X(CASTLE_ROOFTOP)

#define DESKTOP_KI2_STAGES(X)                                                                      \
    X(CASTLE)                                                                                      \
    X(JUNGLE)                                                                                      \
    X(SPACESHIP)                                                                                   \
    X(MUSEUM)                                                                                      \
    X(BRIDGE)                                                                                      \
    X(STONEHENGE)                                                                                  \
    X(SHIP)                                                                                        \
    X(STREET)                                                                                      \
    X(DUNGEON)                                                                                     \
    X(HELIPAD)                                                                                     \
    X(DOJO)                                                                                        \
    X(SKY_STAGE)                                                                                   \
    X(DOCK)

#define DESKTOP_STAGE_ID(name) DESKTOP_STAGE_##name,
#define DESKTOP_KI2_STAGE_ID(name) DESKTOP_STAGE_KI2_##name,

enum {
    DESKTOP_KI1_STAGES(DESKTOP_STAGE_ID) DESKTOP_KI2_STAGES(DESKTOP_KI2_STAGE_ID)
    /* Compared with a stage number, not stage numbers themselves. */
    DESKTOP_STAGE_COUNT,
    DESKTOP_STAGE_FIRST_KI2 = DESKTOP_STAGE_KI2_CASTLE,
    DESKTOP_STAGE_FIRST_KI2_PROJECTED = DESKTOP_STAGE_KI2_DUNGEON
};

#undef DESKTOP_KI2_STAGE_ID
#undef DESKTOP_STAGE_ID
