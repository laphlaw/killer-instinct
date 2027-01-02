#pragma once
#include "runtime/ai_clock/roof_raster.h"
#include "runtime/projected_draw.h"

/* The three rooftop meshes have at most one sorted child list (nine
 * entries on Castle, eight on Desert, none on Chicago). All other links
 * are immutable. A skipped display must retain the previous permutation. */
enum { KI_ROOF_SORTED = 9, KI_ROOF_EDGES = 512 };

typedef struct {
    unsigned node, count;
    uint32_t order[KI_ROOF_SORTED];
} KiRoofOrder;

static inline bool ki_roof_order_init(KiRoofOrder *out, const KiProjectedDrawAsset *mesh) {
    if (!out || !mesh || mesh->node_count > KI_PROJECTED_DRAW_ITEMS ||
        mesh->link_count > KI_PROJECTED_DRAW_LINKS || mesh->edge_count > KI_ROOF_EDGES) {
        return false;
    }
    KiRoofOrder order = {0};
    for (unsigned i = 0; i < mesh->node_count; ++i) {
        const KiProjectedDrawNode *n = &mesh->node[i];
        if (n->kind != 2) {
            continue;
        }
        if (order.count || !n->count || n->count > KI_ROOF_SORTED || n->first > mesh->link_count ||
            n->count > mesh->link_count - n->first) {
            return false;
        }
        order.node = i;
        order.count = n->count;
        for (unsigned j = 0; j < n->count; ++j) {
            unsigned child = mesh->link[n->first + j];
            if (child >= mesh->node_count || mesh->node[child].kind != 1) {
                return false;
            }
            order.order[j] = child;
        }
    }
    *out = order;
    return true;
}

/* One display at 143B4. Retain the draw state's stable order across
 * displays, including those with an intervening extra simulation pass.
 * Actor (14CEC..14CFC) and sprite (14CB8..14CC0) work are separate. */
typedef struct {
    const KiProjectedDrawAsset *mesh;
    KiRoofOrder *state;
    /* Reset per display. No renderer state is shared with a timing trial. */
    uint8_t visits[KI_ROOF_EDGES];
    bool filled[KI_ROOF_EDGES];
    const int32_t (*points)[3];
    const float *origin;
    int32_t actor_scale;
    unsigned raster, traversal;
    unsigned sprite[4], sprite_count, before_actors;
    void (*observe)(unsigned kind, KiShadedVertex a, KiShadedVertex b, KiShadedVertex c,
                    unsigned cycles);
} KiRoofGraph;

enum { ROOF_EDGE = 3, ROOF_ACTORS = 4 };

/* 14DFC selects material and stops at the first missing scale. 159CC
 * goes directly to the unfilled edge path for a back face. */
static inline unsigned roof_setup(const KiRoofGraph *d, const KiProjectedDrawPrimitive *q,
                                  bool front) {
    if (!front) {
        return 10 + 2 * q->kind;
    }
    unsigned cost = q->kind == 0 ? 15 + 3 * (q->palette == 0x18c6) : q->kind == 1 ? 13 : 11;
    if (!q->kind && q->gate) {
        return cost + 4;
    }
    int32_t sum = 0;
    for (unsigned i = 0; i < 4; i++) {
        int32_t scale = d->points[q->point[i]][2];
        cost += 3;
        if (!scale) {
            return cost;
        }
        sum = ki_raster_add(sum, scale);
    }
    int lod = sum >> 17;
    if (q->kind == 0) {
        return cost + 28;
    }
    if (q->kind == 1) {
        return cost + 41 + (lod >= 18 ? 8 : lod >= 12 ? 11 : 13);
    }
    return cost + 42 + 5 * (q->palette >= 20);
}

/* 14B70 repeats adjacent comparisons through a pass with no swaps.
 * Only the left actor key calls the 125D4 cache loop. */
static inline unsigned roof_sort(KiRoofGraph *d, unsigned id, int32_t scale) {
    const KiProjectedDrawNode *node = &d->mesh->node[id];
    uint32_t *order = d->state->order;
    unsigned cost = 0;
    bool again;
    do {
        again = false;
        cost += 6;
        for (unsigned i = 1; i < node->count; i++) {
            const KiProjectedDrawNode *a = &d->mesh->node[order[i - 1]],
                                      *b = &d->mesh->node[order[i]];
            cost += 28 +
                    (a->leaf_kind == 2 ? 1292
                     : a->leaf_kind    ? -2
                                       : 0) -
                    (b->leaf_kind == 2 ? 1
                     : b->leaf_kind    ? 2
                                       : 0);
            int32_t x = a->leaf_kind == 2 ? scale : d->points[a->anchor][2];
            int32_t y = b->leaf_kind == 2 ? scale : d->points[b->anchor][2];
            if (y < x) {
                unsigned t = order[i - 1];
                order[i - 1] = order[i];
                order[i] = t;
                again = true;
                cost += 3;
            }
        }
    } while (again);
    return cost;
}

static inline bool roof_group(KiRoofGraph *d, unsigned id) {
    const float *o = d->origin;
    const KiProjectedDrawGroup *group = &d->mesh->group[id];
    const float *p = group->plane;
    float f = p[0] * o[0] + p[1] * o[1] + p[2] * o[2] + p[3];
    bool front = f < 0;
    d->traversal += 25 + !front + 5 * group->count;
    /* The three READY bundles have one-sided groups only. */
    if (group->two_sided) {
        return false;
    }
    for (unsigned j = 0; j < group->count; j++) {
        const KiProjectedDrawPrimitive *q =
            &d->mesh->primitive[d->mesh->group_link[group->first + j]];
        d->traversal += roof_setup(d, q, front);
        if (front && q->kind == ROOF_SOLID && q->gate) {
            continue;
        }
        bool visible = front;
        KiShadedVertex v[4];
        for (unsigned i = 0; i < 4; i++) {
            const int32_t *xy = d->points[q->point[i]];
            v[i] = (KiShadedVertex){xy[0] >> 16, xy[1] >> 16, 0};
            visible = visible && xy[2];
        }
        if (visible) {
            for (unsigned i = 0; i < 2; i++) {
                /* The second solid triangle has the opposite winding. */
                bool solid = q->kind == ROOF_SOLID;
                KiShadedVertex a = v[0], b = v[i ? (solid ? 2 : 3) : 1], c = v[i && solid ? 3 : 2];
                unsigned elapsed = roof_triangle_cycles(q->kind, a, b, c);
                d->raster += elapsed;
                if (d->observe) {
                    d->observe(q->kind, a, b, c, elapsed);
                }
            }
        }
        d->traversal += 17;
        for (unsigned i = 0; i < 4; i++) {
            unsigned edge = q->edge[i];
            if (edge == UINT32_MAX) {
                continue;
            }
            if (edge >= d->mesh->edge_count || d->visits[edge] == UINT8_MAX) {
                return false;
            }
            d->filled[edge] |= visible;
            d->traversal += 9 + 2 * (d->filled[edge] != 0);
            if (++d->visits[edge] == d->mesh->edge[edge].references && d->filled[edge]) {
                d->traversal += 5;
                KiShadedVertex a = v[(i + visible) % 4], b = v[(i + !visible) % 4];
                unsigned elapsed = roof_edge_cycles(a.x, a.y, b.x, b.y);
                d->raster += elapsed;
                if (d->observe) {
                    d->observe(ROOF_EDGE, a, b, (KiShadedVertex){0}, elapsed);
                }
            }
        }
    }
    return true;
}

static inline bool roof_node(KiRoofGraph *d, unsigned id, bool sorted) {
    const KiProjectedDrawNode *node = &d->mesh->node[id];
    const uint32_t *order = &d->mesh->link[node->first];
    if (node->kind == 1) {
        d->traversal += !sorted ? 15 : 0;
        d->traversal += node->leaf_kind == 2   ? 17
                        : node->leaf_kind == 1 ? 12
                                               : 14 + 5 * node->count;
        if (node->leaf_kind == 1) {
            if (d->sprite_count == 4) {
                return false;
            }
            d->sprite[d->sprite_count++] = id;
        }
        if (node->leaf_kind == 2) {
            d->before_actors = d->sprite_count;
            if (d->observe) {
                d->observe(ROOF_ACTORS, (KiShadedVertex){0}, (KiShadedVertex){0},
                           (KiShadedVertex){0}, 0);
            }
        }
        if (!node->leaf_kind) {
            for (unsigned i = 0; i < node->count; i++) {
                if (!roof_group(d, order[i])) {
                    return false;
                }
            }
        }
    } else if (node->kind == 2) {
        if (id != d->state->node || node->count != d->state->count ||
            node->count > KI_ROOF_SORTED) {
            return false;
        }
        order = d->state->order;
        d->traversal += 17 + 6 * node->count + roof_sort(d, id, d->actor_scale);
        for (unsigned i = 0; i < node->count; i++) {
            if (!roof_node(d, order[i], true)) {
                return false;
            }
        }
    } else {
        const float *o = d->origin, *p = node->plane;
        unsigned first = p[0] * o[0] + p[1] * o[2] + p[2] < 0;
        d->traversal += 29;
        return roof_node(d, order[first], false) && roof_node(d, order[1 - first], false);
    }
    return true;
}

/* Use only opened rooftop meshes and the corresponding native scene.
 * Initialize state with ki_roof_order_init once at selection. */
static inline bool ki_roof_graph(KiRoofGraph *d) {
    unsigned order[4];
    if (!d || !d->mesh || !d->mesh->source || !d->state || !d->origin || !d->points ||
        d->mesh->edge_count > KI_ROOF_EDGES || d->mesh->source->original_stage < 6 ||
        d->mesh->source->original_stage > 8 ||
        !ki_projected_root_order(d->mesh->source, d->origin[1], order)) {
        return false;
    }
    memset(d->visits, 0, d->mesh->edge_count * sizeof *d->visits);
    memset(d->filled, 0, d->mesh->edge_count * sizeof *d->filled);
    d->sprite_count = d->before_actors = 0;
    d->raster = 0;
    d->traversal = 49 + 9 * order[3] + 3 * (order[3] != 0) + 4 * 72;
    for (unsigned i = 0; i < 4; i++) {
        if (!roof_node(d, d->mesh->root[order[i]], false)) {
            return false;
        }
    }
    return true;
}
