#pragma once
#include "castle_display.h"
#include "roof_graph.h"

/* Body and shadow pairs from 19150 and up to four 15A2C sprite
 * leaves. Offsets address the private native bundle. */
typedef struct {
    unsigned frame, scale, cycles;
} KiRoofBlit;

typedef struct {
    KiRoofBlit world[16], leaves[4];
    unsigned world_count, world_cycles, leaf_cycles[4];
} KiRoofSprites;

static inline bool roof_blit(KiRoofBlit *b, const KiProjectedAsset *asset, unsigned frame,
                             unsigned end, const int32_t *point, int scale, bool shade) {
    if (scale < 0 || scale > 32767 || end > asset->bytes || end < frame || end - frame < 8) {
        return false;
    }
    KiCastleDisplay profile = {.reflected = true};
    KiCastleSprite o = {.sx = point[0], .sy = point[1], .scale = scale, .stretch = 4096};
    const uint8_t *data = asset->bundle + frame;
    unsigned cycles = shade ? castle_shade_cost(&profile, &o, data, end - frame, false, true)
                            : castle_scaled_body(&profile, &o, data, end - frame);
    *b = (KiRoofBlit){frame, scale, cycles};
    return !profile.failed;
}

static inline bool ki_roof_sprites(KiRoofSprites *out, const KiRoofGraph *graph, const KiGame *g) {
    const KiProjectedAsset *asset = graph->mesh->source;
    unsigned stage = asset->original_stage;
    if (!out || g->simulation.stage != stage || graph->sprite_count != (stage == 8 ? 0u : 4u)) {
        return false;
    }
    *out = (KiRoofSprites){0};
    /* The four leaves share a palette. The first copy on either
     * side of the actor pass costs three setup and 64*6 loop cycles. */
    for (unsigned i = 0; i < graph->sprite_count; i++) {
        KiProjectedSpriteAsset s;
        if (!ki_projected_sprite_open(&s, graph->mesh, graph->sprite[i])) {
            return false;
        }
        const int32_t *point = graph->points[s.point];
        /* 15AE8 skips both scaling and the blit on rejected vertices. */
        if (!point[2]) {
            out->leaf_cycles[i] = 109 + 387 * (!i || i == graph->before_actors);
            continue;
        }
        int scale = (int)((int64_t)s.multiplier * point[2] >> 25);
        if (!roof_blit(&out->leaves[i], asset, s.frame, s.end, point, scale, false)) {
            return false;
        }
        out->leaf_cycles[i] = out->leaves[i].cycles + 134 + 387 * (!i || i == graph->before_actors);
    }
    /* 14CEC..14CF4 includes the call to 19150. Chicago returns
     * immediately. Other stages load one palette and draw each
     * moving object's body and shadow at distinct projected anchors. */
    if (stage == 7) {
        out->world_cycles = 12;
        return true;
    }
    KiProjectedWorld8Asset w;
    if (!(stage == 6 ? ki_projected_world6_open(&w, asset) : ki_projected_world8_open(&w, asset))) {
        return false;
    }
    unsigned count = stage == 6 ? 8 : 4;
    out->world_cycles = 499 + 208 * count;
    for (unsigned i = 0; i < count; i++) {
        const int32_t *r = stage == 6 ? g->projected_scene6.objects.object[i].value
                                      : g->projected_scene8.objects.object[i].value;
        unsigned f = (unsigned)r[4] / 2;
        if (f >= (stage == 6 ? 20u : 62u) || r[11] != (stage == 6 ? 2 : 1) || r[3] < 0 ||
            (unsigned)r[3] + 1 >=
                (stage == 6 ? KI_CASTLE_ROOFTOP_POINTS : KI_DESERT_ROOFTOP_POINTS)) {
            return false;
        }
        if (stage == 8 && f == 61) {
            out->world_cycles -= 5;
        }
        for (unsigned k = 0; k < 2; k++) {
            const int32_t *pt = graph->points[r[3] + k];
            KiRoofBlit *b = &out->world[out->world_count++];
            if (!roof_blit(b, asset, w.frame[f], w.end[f], pt, pt[2] >> (8 + r[11]), k != 0)) {
                return false;
            }
            out->world_cycles += b->cycles;
        }
    }
    return true;
}

/* Count the two parts of the sorted scene on either side of the actor
 * draw and the 19150 world pass. Keep the sort state across displays. */
static inline bool roof_scene_work(const KiGame *game, const KiProjectedDrawAsset *mesh,
                                   KiProjectedDrawState *state, unsigned *scene, unsigned *world) {
    unsigned stage = game->simulation.stage;
    KiRoofGraph graph = {.mesh = mesh,
                         .state = state,
                         .origin = game->simulation.projected_motion.origin,
                         .points = stage == 6   ? game->projected_scene6.projected
                                   : stage == 7 ? game->projected_scene7.projected
                                                : game->projected_scene8.projected,
                         .actor_scale = stage == 6 ? game->projected_scene6.actor_scale : 0};
    KiRoofSprites sprites;
    if (!ki_roof_graph(&graph) || !ki_roof_sprites(&sprites, &graph, game)) {
        return false;
    }
    *world = sprites.world_cycles;
    *scene = graph.raster + graph.traversal;
    for (unsigned i = 0; i < graph.sprite_count; i++) {
        *scene += sprites.leaf_cycles[i];
    }
    return true;
}
