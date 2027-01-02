/* Owns the N64 fighter sprite cache and assembles the drawing passes. */
#include "platform/n64/src/arenas/canyon/canyon_direct.h"
#include "platform/n64/n64_error.h"
#include "platform/n64/src/arenas/chicago_rooftop/chicago_rooftop_layers.h"
#include "fighter_draw_controls.h"
#include <libdragon.h>
#include "fighter_runtime.h"
#include "platform/n64/src/diagnostics/rsp_overlay_slots.h"
#include "platform/n64/src/diagnostics/finisher_replays.h"
#include "core/render/fighter_frame_bounds.h"
#include "core/fighter_body.h"
#include "core/render_effect_policy.h"
#define KI_N64_DEFINE_CARTRIDGE_CINEMATICS
#include "core/render/fighter_groups.h"
#include "core/stages.h"
#undef KI_N64_DEFINE_CARTRIDGE_CINEMATICS
#include "cinematic_frame_window.h"
#include "platform/n64/src/io/fighter_bank.h"
#include "fighter_workspace.h"
#include "fighter_body_texture.h"
/* Larger groups use the lossless per-pose window. Glacius 71 also needs
 * room for both held glow textures, shockwave impacts and the RSP tail. */
#define BODY_ROW_READ_BYTES 272
#define BODY_SLOT_BYTES KI_N64_BODY_SLOT_BYTES
#include "core/simulation/animation.h"
#ifndef KI_SURFACE_BGR
#define KI_SURFACE_BGR(s) 0
#endif
#ifndef KI_SURFACE_HAS_FIGHTER_GROUND
#define KI_SURFACE_HAS_FIGHTER_GROUND(s) 0
#define KI_SURFACE_FIGHTER_GROUND(s, p, f, r, n, c) ((void)(c), 0)
#define KI_SURFACE_FIGHTER_GROUND_REVERSE(s) 0
#endif
static unsigned surface_bgr;
static unsigned body_bottom = 240;
static bool fighter_ground_shadows = true;

void ki_n64_fighter_shadows_set(bool enabled) {
    fighter_ground_shadows = enabled;
}

unsigned ki_n64_fighter_shadows_get(void) {
    return fighter_ground_shadows;
}

static unsigned ki_raw_prepare[2], ki_raw_prepare_skips;
static bool coliseum_body_scope, coliseum_body_stage, coliseum_body_allowed;

void ki_n64_coliseum_body_scope(bool active) {
    coliseum_body_scope = active;
}

static const uint8_t *source_palettes;
static unsigned source_palette_count;

void ki_fighters_source_palettes(const uint8_t *data, unsigned count) {
    source_palettes = data;
    source_palette_count = data ? count : 0;
}

#define KI_FX_BGR_SURFACE surface_bgr
#define KI_SHADOW_BGR_SURFACE surface_bgr
#include "core/effects/shadow_draw.h"
#include "core/effects/glow_draw.h"
#define KI_FX_SURFACE_ONLY 1
#define KI_FX_DIRECT_UNSCALED_RUNS 1
#include "core/effects/hit_effects_render.h"
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "platform/n64/src/render/sprites/scaled_sprite_rows.h"
#include "platform/n64/src/render/effects/projectile_impact_draw.h"
#include "platform/n64/src/render/effects/glacius_glow.h"
#include "fighter_palette_policy.h"

/* Cartridge keeps every original compressed group. Three LRU slots per player
 * retain idle/walk/current action, and only the current frame is expanded. */
#define GROUP_SLOTS 3
static unsigned group_slots = 2;
static bool policy_fighter_initialized;
unsigned ki_fighters_load_us, ki_fighters_bytes, ki_fighters_prepare_us, ki_fighters_run_bytes;
unsigned ki_fighters_last_transfer_us, ki_fighters_last_decode_us, ki_fighters_last_transfer_bytes;
unsigned ki_fighters_cache_misses, ki_fighters_transfer_total_bytes, ki_fighters_max_transfer_us;
static KiN64FighterBank body_bank, effect_bank;
static unsigned effect_group_capacity;
static uint16_t palette_bgr[KI_FIGHTER_ASSET_CHARACTERS][128],
    palette_rgba[KI_FIGHTER_ASSET_CHARACTERS][128], effect_palettes[14][32];
static uint16_t player_colors[2][128], player_gradients[2][32];
static bool player_palette_active[2];
static KiAnimationState animation[2];
static unsigned visual_glow_override[2];
static unsigned visual_group[2], visual_frame[2], visual_glow[2], visual_character[2], serial;
static unsigned visual_cinematic[2], visual_clip[2], visual_palette[2];
static const KiFinishingState *visual_finishing;
static uint8_t visual_render_flags[2];
static uint8_t visual_glow_phase[2];

/* The sections share this file's state and stay in this order so that they inline. */
#include "raw_fighters/cache.inc"
#include "raw_fighters/prepare.inc"
#include "raw_fighters/state.inc"
#include "raw_fighters/tint.inc"
#include "platform/n64/src/render/effects/glacius_texture.h"
#include "raw_fighters/body.inc"
#include "raw_fighters/glow.inc"
#include "raw_fighters/shadow_spans.inc"
#include "raw_fighters/effects.inc"
#include "raw_fighters/memory.inc"
