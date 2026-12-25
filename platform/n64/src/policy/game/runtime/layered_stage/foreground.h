#pragma once

/* Replaces runtime/layered_stage/foreground.h. */
#define KI_FX_SURFACE_ONLY 1
#define KI_FX_DIRECT_SCALED_RUNS 1
#include "core/effects/hit_effects_render.h"
#include <assert.h>
#include <string.h>
#include "platform/n64/src/arenas/canyon/canyon_foreground.h"
#include "platform/n64/src/arenas/canyon/canyon_layers.h"

#define KI_LAYERED_ANCHORS KI_CANYON_ANCHORS
#define KI_LAYERED_DECK KI_CANYON_DECK
#define KI_LAYERED_ALL KI_CANYON_ALL_LAYERS
#define ki_layered_foreground_enabled ki_canyon_layer_enabled
/* Canyon and Coliseum Bridge use the same scaled foreground painter. Binding clears
 * the shape checks even when a new arena uses the same bank address. */
#define ki_layered_foreground_bind ki_canyon_foreground_bind
#define ki_layered_foreground_sprite ki_canyon_draw_foreground_sprite
