#pragma once
#include <stdbool.h>

typedef enum {
    KI_CASTLE_ROOFTOP_BACKDROP,
    KI_CASTLE_ROOFTOP_SCREEN_EFFECTS,
    KI_CASTLE_ROOFTOP_GEOMETRY,
    KI_CASTLE_ROOFTOP_STAGE_SPRITES,
    KI_CASTLE_ROOFTOP_WORLD_OBJECTS,
    KI_CASTLE_ROOFTOP_LIGHTNING,
    KI_CASTLE_ROOFTOP_FALL_BACKGROUND,
    KI_CASTLE_ROOFTOP_FALL_OVERLAY,
    KI_CASTLE_ROOFTOP_LAYER_COUNT
} KiCastleRooftopLayer;

extern unsigned ki_castle_rooftop_layers;
extern bool ki_castle_rooftop_rdp;
extern bool ki_castle_rooftop_fast;
extern bool ki_castle_rooftop_floor_bilinear;

static inline bool ki_castle_rooftop_layer(KiCastleRooftopLayer layer) {
    return ki_castle_rooftop_layers & (1u << layer);
}
