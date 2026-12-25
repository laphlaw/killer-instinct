#pragma once
#include <stdbool.h>

typedef enum {
    KI_CHICAGO_ROOFTOP_BACKDROP,
    KI_CHICAGO_ROOFTOP_MONITOR,
    KI_CHICAGO_ROOFTOP_SCREEN_EFFECTS,
    KI_CHICAGO_ROOFTOP_SKY_GLOWS,
    KI_CHICAGO_ROOFTOP_GEOMETRY,
    KI_CHICAGO_ROOFTOP_FALL_BACKGROUND,
    KI_CHICAGO_ROOFTOP_FALL_OVERLAY,
    KI_CHICAGO_ROOFTOP_LAYER_COUNT
} KiChicagoRooftopLayer;

enum { KI_CHICAGO_ROOFTOP_ALL_LAYERS = (1u << KI_CHICAGO_ROOFTOP_LAYER_COUNT) - 1 };

extern unsigned ki_chicago_rooftop_layers;
extern bool ki_chicago_rooftop_fast_fighters;
extern bool ki_chicago_rooftop_rdp_fast;
extern bool ki_chicago_rooftop_grate_bilinear;
extern unsigned ki_chicago_rooftop_light_phase;

static inline bool ki_chicago_rooftop_layer(KiChicagoRooftopLayer layer) {
    return ki_chicago_rooftop_layers & (1u << layer);
}
