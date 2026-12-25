#pragma once
#include <stdbool.h>

typedef enum {
    KI_DESERT_ROOFTOP_BACKDROP,
    KI_DESERT_ROOFTOP_SCREEN_EFFECTS,
    KI_DESERT_ROOFTOP_GEOMETRY,
    KI_DESERT_ROOFTOP_FLYING_OBJECTS,
    KI_DESERT_ROOFTOP_FALL_BACKGROUND,
    KI_DESERT_ROOFTOP_FALL_OVERLAY,
    KI_DESERT_ROOFTOP_LAYER_COUNT
} KiDesertRooftopLayer;

extern unsigned ki_desert_rooftop_layers;
extern bool ki_desert_rooftop_rdp;
extern bool ki_desert_rooftop_compact_geometry;
extern bool ki_desert_rooftop_original_walls;
extern bool ki_desert_rooftop_shaped_walls;

static inline bool ki_desert_rooftop_layer(KiDesertRooftopLayer layer) {
    return ki_desert_rooftop_layers & (1u << layer);
}
