#pragma once

/* KI1 stages in menu order: name, code name, arcade ID, menu label. Assets,
 * saved settings and content files still use older keys. */
#define KI1_STAGES(X)                                                                              \
    X(SKY_PLATFORM, sky_platform, 9, "Bonus: Sky Platform")                                        \
    X(CANYON, canyon, 5, "Chief Thunder: Canyon")                                                  \
    X(DESERT_ROOFTOP, desert_rooftop, 8, "Cinder: Desert Rooftop")                                 \
    X(LAVA_BRIDGE, lava_bridge, 14, "Eyedol: Coliseum")                                            \
    X(COLISEUM, coliseum, 20, "Eyedol: Lava Bridge")                                               \
    X(INDUSTRIAL_WAREHOUSE, industrial_warehouse, 15, "Fulgore: Industrial Warehouse")             \
    X(MOUNTAIN_SHRINE, mountain_shrine, 11, "Glacius: Mountain Shrine")                            \
    X(MOUNTAIN_TEMPLE, mountain_temple, 3, "Glacius: Mountain Temple")                             \
    X(TIGER_SHRINE, tiger_shrine, 10, "Jago: Tiger Shrine")                                        \
    X(CHICAGO_ALLEY, chicago_alley, 2, "Orchid: Chicago Alley")                                    \
    X(CHICAGO_ROOFTOP, chicago_rooftop, 7, "Orchid: Chicago Rooftop")                              \
    X(ALTAR, altar, 12, "Riptor: Altar")                                                           \
    X(CASTLE_ENTRANCE, castle_entrance, 4, "Sabrewulf: Castle Entrance")                           \
    X(CASTLE_INTERIOR, castle_interior, 1, "Sabrewulf: Castle Interior")                           \
    X(CASTLE_ROOFTOP, castle_rooftop, 6, "Spinal: Castle Rooftop")                                 \
    X(SKULL_CHAMBER, skull_chamber, 13, "Spinal: Skull Chamber")                                   \
    X(BOXING_GYM, boxing_gym, 0, "TJ Combo: Boxing Gym")

/* The four projected stages are 6 to 9, so a range from KI1_STAGE_CASTLE_ROOFTOP
 * to KI1_STAGE_SKY_PLATFORM means all of them. KI2 stages run in the simulation
 * as KI1_STAGE_MOUNTAIN_TEMPLE. */
enum {

#define KI1_STAGE_ID(name, code, id, label) KI1_STAGE_##name = (id),
    KI1_STAGES(KI1_STAGE_ID)
#undef KI1_STAGE_ID
};
