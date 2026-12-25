#include "projected_rdp.h"
#include "platform/n64/src/arenas/castle_rooftop/castle_rooftop_layers.h"
#define KI_FX_BGR_SURFACE 1
#include "core/effects/hit_effects_render.h"
#include "runtime/projected_draw.h"
#include "core/render/projected_texture.h"
#include "runtime/projected_draw/hardware.h"
#include "core/stages.h"
#include <inttypes.h>
#include <string.h>
#include <math.h>
#include <stdio.h>

/* Private sections share bounds-checked bundle readers and stay in this
 * compilation unit. Responsibility map: docs/code-layout.md. */
#include "runtime/projected_draw/assets.inc"
#include "runtime/projected_draw/materials.inc"

#include "runtime/projected_draw/sort.inc"

typedef struct {
    uint16_t *pixels;
    const KiProjectedDrawAsset *asset;
    KiProjectedDrawState *state;
    const KiProjectedScene *scene;
    const KiProjectedDrawView *view;
    KiProjectedDrawStats *stats;
    const KiProjectedMaterials *materials;
    const KiProjectedSpriteAsset *sprites;
    const int32_t *actor_scale;
    KiProjectedActorDraw actor;
    void *actor_context;
    unsigned actor_called;
} Draw;

static int draw_primitive(Draw *d, unsigned index, int culled) {
    const KiProjectedDrawPrimitive *p = &d->asset->primitive[index];
    const int visible = !culled && d->scene->projected[p->point[0]][2] &&
                        d->scene->projected[p->point[1]][2] &&
                        d->scene->projected[p->point[2]][2] && d->scene->projected[p->point[3]][2];
    ++d->stats->primitives;
    if (visible) {
        if ((p->kind == 0 && p->gate) || (p->kind == 2 && d->view->clip_mode && p->palette != 5)) {
            return 1;
        }
        if (!ki_projected_material_fill(d->pixels, d->asset, d->scene, d->view, d->materials, index,
                                        d->stats)) {
            fprintf(stderr,
                    "PROJECTED_FILL_REJECT stage=%u primitive=%u source=%08" PRIx32 " kind=%" PRIu32
                    " palette=%" PRId32 "\n",
                    d->asset->source->original_stage, index, BASE + p->offset, p->kind, p->palette);
            for (unsigned i = 0; i < 4; ++i) {
                const int32_t *q = d->scene->projected[p->point[i]];
                fprintf(stderr,
                        "PROJECTED_FILL_VERTEX point=%" PRIu32 " xy=%" PRId32 ",%" PRId32
                        " scale=%" PRId32 " shade=%" PRId32 " uv=%" PRId32 ",%" PRId32 "\n",
                        p->point[i], q[0] >> 16, q[1] >> 16, q[2], p->shade[i], p->uv[i][0],
                        p->uv[i][1]);
            }
            return 0;
        }
        if (d->state->edge_mode) {
            return 1;
        }
    }
    for (unsigned i = 0; i < 4; ++i) {
        if (p->edge[i] != NONE) {
            unsigned edge = p->edge[i];
            const unsigned visits = ++d->state->visits[edge];
            if (visible) {
                ++d->state->filled[edge];
            }
            if (visits == d->asset->edge[edge].references && d->state->filled[edge]) {
                unsigned x = visible ? (i + 1) % 4 : i, y = visible ? i : (i + 1) % 4;
                const int32_t *a = d->scene->projected[p->point[x]],
                              *b = d->scene->projected[p->point[y]];
                if (!ki_projected_rdp_edge(d->pixels, d->scene->projected, p->point[x], p->point[y],
                                           &d->stats->edge_writes)) {
                    fprintf(stderr,
                            "PROJECTED_EDGE_REJECT stage=%u primitive=%u source=%08" PRIx32
                            " xy=%" PRId32 ",%" PRId32 ",%" PRId32 ",%" PRId32 "\n",
                            d->asset->source->original_stage, index, BASE + p->offset, a[0] >> 16,
                            a[1] >> 16, b[0] >> 16, b[1] >> 16);
                    return 0;
                }
                ++d->stats->edges;
            }
        }
    }
    return 1;
}

static int draw_group(Draw *d, unsigned index) {
    if (d->asset->source->original_stage == KI1_STAGE_CASTLE_ROOFTOP &&
        !ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_GEOMETRY)) {
        return 1;
    }
    const KiProjectedDrawGroup *g = &d->asset->group[index];
    const float *o = d->view->origin, *p = g->plane;
    float f = p[0] * o[0], b = p[1] * o[1], c = p[2] * o[2];
    f += b;
    f += c;
    f += p[3];
    int front = f < 0.0f, culled = !front && !g->two_sided;
    d->state->edge_mode = (unsigned)(!front && g->two_sided);
    ++d->stats->groups;
    for (unsigned i = 0; i < g->count; ++i) {
        if (!draw_primitive(d, d->asset->group_link[g->first + i], culled)) {
            return 0;
        }
    }
    return 1;
}

static int draw_node(Draw *d, unsigned index, unsigned depth) {
    if (depth >= 128) {
        return 0;
    }
    const KiProjectedDrawNode *n = &d->asset->node[index];
    uint32_t *order = d->state->order + n->first;
    if (n->kind == 1) {
        if (n->leaf_kind == 2 && d->actor) {
            if (d->asset->source->original_stage == KI1_STAGE_CASTLE_ROOFTOP &&
                !ki_projected_rdp_cpu_barrier(&d->stats->edge_writes)) {
                return 0;
            }
            if (d->actor_called) {
                return 1;
            }
            d->actor_called = 1;
            return d->actor(d->pixels, d->actor_context);
        }
        if (n->leaf_kind == 1 && d->sprites) {
            if (d->asset->source->original_stage == KI1_STAGE_CASTLE_ROOFTOP) {
                if (!ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_STAGE_SPRITES)) {
                    return 1;
                }
                if (!ki_projected_rdp_cpu_barrier(&d->stats->edge_writes)) {
                    return 0;
                }
            }
            for (unsigned i = 0; i < 4; ++i) {
                if (d->sprites[i].point == n->anchor) {
                    return ki_projected_sprite_draw(d->pixels, &d->sprites[i], d->scene);
                }
            }
            return 0;
        }
        if (n->leaf_kind != 0) {
            return 0;
        }
        for (unsigned i = 0; i < n->count; ++i) {
            if (!draw_group(d, order[i])) {
                return 0;
            }
        }
    } else if (n->kind == 2) {
        if (!draw_sort(d->asset, d->state, d->scene, index, d->actor_scale)) {
            return 0;
        }
        for (unsigned i = 0; i < n->count; ++i) {
            if (!draw_node(d, order[i], depth + 1)) {
                return 0;
            }
        }
    } else {
        const float *o = d->view->origin;
        float f = n->plane[0] * o[0], b = n->plane[1] * o[2];
        f += b;
        f += n->plane[2];
        unsigned first = f < 0.0f ? 1 : 0;
        if (!draw_node(d, order[first], depth + 1) || !draw_node(d, order[1 - first], depth + 1)) {
            return 0;
        }
    }
    return 1;
}

#include "runtime/projected_draw/roots.inc"
#include "runtime/projected_draw/backgrounds.inc"
#include "runtime/projected_draw/sprites.inc"
