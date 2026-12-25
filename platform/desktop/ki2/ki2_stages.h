#pragma once

/* KI2 stages: name, code name, KI2's own ID, menu label. The simulation runs
 * them as KI1_STAGE_MOUNTAIN_TEMPLE. Their asset key is "ki2-" and the ID. */
#define KI2_STAGES(X)                                                                              \
    X(CASTLE, castle, 0, "Sabrewulf: Castle")                                                      \
    X(JUNGLE, jungle, 1, "Maya: Jungle")                                                           \
    X(SPACESHIP, spaceship, 3, "Glacius: Spaceship")                                               \
    X(MUSEUM, museum, 4, "Fulgore: Museum")                                                        \
    X(BRIDGE, bridge, 5, "Jago: Bridge")                                                           \
    X(DUNGEON, dungeon, 6, "Gargos: Dungeon")                                                      \
    X(HELIPAD, helipad, 7, "Orchid: Helipad")                                                      \
    X(DOJO, dojo, 8, "Kim Wu: Dojo")                                                               \
    X(SKY_STAGE, sky_stage, 9, "Bonus: Sky Stage")                                                 \
    X(DOCK, dock, 10, "Spinal: Dock")                                                              \
    X(STONEHENGE, stonehenge, 11, "Tusk: Stonehenge")                                              \
    X(SHIP, ship, 12, "Spinal: Ship")                                                              \
    X(STREET, street, 15, "TJ Combo: Street")

enum {

#define KI2_STAGE_ID(name, code, id, label) KI2_STAGE_##name = (id),
    KI2_STAGES(KI2_STAGE_ID)
#undef KI2_STAGE_ID
};
