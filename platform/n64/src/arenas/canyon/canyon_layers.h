#pragma once
#include <stdbool.h>

typedef enum {
    KI_CANYON_SKY,
    KI_CANYON_PANORAMA,
    KI_CANYON_HORIZON,
    KI_CANYON_SCENERY,
    KI_CANYON_BIRDS,
    KI_CANYON_DECK,
    KI_CANYON_ANCHORS,
    KI_CANYON_FRONT_ROPES,
    KI_CANYON_LAYER_COUNT,
} KiCanyonLayer;

enum { KI_CANYON_ALL_LAYERS = (1u << KI_CANYON_LAYER_COUNT) - 1 };

enum { KI_CANYON_BACK_LAYERS = (1u << KI_CANYON_DECK) | (1u << KI_CANYON_ANCHORS) };

extern unsigned ki_n64_canyon_layers;
// The stages share the same draw order. Coliseum has plasma in the bird slot.
#define KI_COLISEUM_PLASMA KI_CANYON_BIRDS
extern unsigned ki_n64_coliseum_layers;

static inline bool ki_canyon_layer_enabled(unsigned layers, KiCanyonLayer layer) {
    return (layers & (1u << layer)) != 0;
}
