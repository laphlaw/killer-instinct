#include "chicago_rooftop_painter.h"
#include "platform/n64/n64_error.h"
#include "core/stages.h"

#include <libdragon.h>
#include <math.h>
#include <string.h>
#include <t3d/t3d.h>
#include <t3d/t3dmath.h>

#include "platform/n64/src/render/display/packed_color.h"
#include "core/render/projected_fall.h"
#include "core/render/projected_raster.h"
#include "platform/n64/src/arenas/projected/projected_rdp.h"

typedef struct {
    float x, y, z, cx, sx, cy, sy, focal, ox, oy;
} ChicagoRooftopCamera;

static ChicagoRooftopCamera chicago_rooftop_camera(const KiLayeredCamera *camera) {
    const int32_t *q = camera->value;
    const float unit = 1.0f / 65536.0f;
    const float cx = ki_layered_source_cos(q[4] * unit), sx = ki_layered_source_sin(q[4] * unit);
    const float cy = ki_layered_source_cos(q[5] * unit), sy = ki_layered_source_sin(q[5] * unit);
    const float distance = q[3] * unit;
    return (ChicagoRooftopCamera){
        q[0] * unit - distance * sx * cy,
        q[1] * unit + distance * sy,
        q[2] * unit - distance * cx * cy,
        cx,
        sx,
        cy,
        sy,
        (q[7] * unit) * (q[8] * unit),
        160 + q[10] * unit,
        128 + q[11] * unit,
    };
}

enum { CHICAGO_FAR_PLANE = 32, CHICAGO_WORLD_SCALE = 512 };

static bool chicago_rooftop_layer_visible(const ChicagoRooftopCamera *view) {
    const float half_width = 2.81f, half_height = 1.71f;
    const float dx = -view->x, dy = 12.7f - view->y, dz = -view->z;
    const float rz = dx * view->sx + dz * view->cx;
    const float x = dx * view->cx - dz * view->sx,
                rx = half_width * (fabsf(view->cx) + fabsf(view->sx));
    const float y = rz * view->sy + dy * view->cy,
                ry = rx * fabsf(view->sy) + half_height * fabsf(view->cy);
    const float z = rz * view->cy - dy * view->sy,
                rz_extent = rx * fabsf(view->cy) + half_height * fabsf(view->sy);
    const float left = view->ox, right = 320.f - view->ox, top = view->oy,
                bottom = 240.f - view->oy;
    const float f = view->focal;
    const float epsilon = 0.01f;
    /* A late roof exit during Eyedol's Ultra puts the lowest repeats beyond
     * the far plane. Cull before their translations overflow Tiny3D's Q16.16. */
    return z + rz_extent >= 0.05f - epsilon && z - rz_extent <= CHICAGO_FAR_PLANE + epsilon &&
           x * f + left * z + rx * f + fabsf(left) * rz_extent >= -epsilon &&
           -x * f + right * z + rx * f + fabsf(right) * rz_extent >= -epsilon &&
           -y * f + top * z + ry * f + fabsf(top) * rz_extent >= -epsilon &&
           y * f + bottom * z + ry * f + fabsf(bottom) * rz_extent >= -epsilon;
}

typedef struct {
    unsigned first, count, kind, material, key;
    bool repeat;
    float center[3], extent[3];
    int axis;
    float bound;
} ChicagoRooftopT3dBatch;

#include "chicago_rooftop_mesh.inc"

static const uint16_t *chicago_rooftop_sprite_depth;
static unsigned chicago_rooftop_sprite_limit;

static inline bool chicago_rooftop_sprite_owns(unsigned x, unsigned y) {
    return (chicago_rooftop_sprite_depth[y * 320 + x] & 0xfffcu) > chicago_rooftop_sprite_limit;
}

#define KI_FX_PIXEL_VISIBLE(x, y) chicago_rooftop_sprite_owns((x), (y))
#include "core/effects/hit_effects_render.h"

static unsigned chicago_rooftop_encode_depth(unsigned z) {
    // Convert the T3D 15-bit vertex depth to the RDP's compressed 18-bit depth.
    z <<= 3;
    unsigned exponent = 0;
    for (unsigned bit = 0x20000; exponent < 7 && (z & bit); bit >>= 1) {
        ++exponent;
    }
    return ((exponent << 11) | ((z >> (exponent < 6 ? 6 - exponent : 0)) & 0x7ffu)) << 2;
}

static void chicago_rooftop_draw_ranked_sprites(uint16_t *output, const uint16_t *depth,
                                                const KiLayeredCamera *camera,
                                                const KiProjectedScene7 *scene,
                                                const KiProjectedSpriteAsset sprites[4],
                                                const uint16_t sprite_order[4]) {
    chicago_rooftop_sprite_depth = depth;
    unsigned order[4] = {0, 1, 2, 3};
    for (unsigned i = 1; i < 4; ++i) {
        const unsigned item = order[i];
        unsigned j = i;
        while (j && sprite_order[item] < sprite_order[order[j - 1]]) {
            order[j] = order[j - 1];
            --j;
        }
        order[j] = item;
    }
    for (unsigned i = 0; i < 4; ++i) {
        const KiProjectedSpriteAsset *sprite = &sprites[order[i]];
        const unsigned rank = sprite_order[order[i]];
        assert(rank && sprite->point < KI_CHICAGO_ROOFTOP_POINTS);
        int32_t point[1][3] = {{0}};
        ki_layered_project_count(camera, scene->world + sprite->point, point, 1);
        if (point[0][2] <= 0 || point[0][2] > 144500000) {
            continue;
        }
        const int scale = (int)(((int64_t)sprite->multiplier * point[0][2]) >> 25);
        if (!scale) {
            continue;
        }
        const uint8_t *raw = sprite->source->bundle + sprite->frame;
        const int64_t x =
            (int64_t)(point[0][0] >> 8) * 16 + 2048 - (int16_t)ki_fx_le16(raw) * (int64_t)scale;
        const int64_t y =
            (int64_t)(point[0][1] >> 8) * 16 + 2048 + (int16_t)ki_fx_le16(raw + 2) * (int64_t)scale;
        const int64_t left = x >> 12, width = ((int64_t)ki_fx_le16(raw + 4) * scale) >> 12;
        if (left >= 320 || left + width <= 0) {
            continue;
        }
        assert(x >= INT32_MIN && x <= INT32_MAX && y >= INT32_MIN && y <= INT32_MAX);
        chicago_rooftop_sprite_limit = chicago_rooftop_encode_depth(0x7000 - rank);
        const KiHitEffectVisual visual = {point[0][0], point[0][1], scale, scale, 1, 0};
        ki_hit_effect_draw_rect_format(output, &visual, raw, sprite->palette, 0, 320, 240, 1);
    }
}

/* Use the original BSP order as depth so different texture batches can be
 * submitted in either order. Each repeat gets its own range of depth values. */
static void chicago_rooftop_rank_node(const KiProjectedDrawAsset *graph, unsigned index, float x,
                                      float z, uint16_t *rank, unsigned *cursor,
                                      const KiProjectedSpriteAsset sprites[4],
                                      uint16_t sprite_order[4]) {
    const KiProjectedDrawNode *node = graph->node + index;
    if (node->kind == 0) {
        float f = node->plane[0] * x + node->plane[1] * z;
        f += node->plane[2];
        const unsigned first = f < 0.0f;
        chicago_rooftop_rank_node(graph, graph->link[node->first + first], x, z, rank, cursor,
                                  sprites, sprite_order);
        chicago_rooftop_rank_node(graph, graph->link[node->first + 1 - first], x, z, rank, cursor,
                                  sprites, sprite_order);
        return;
    }
    if (node->leaf_kind) {
        ++*cursor;
        if (node->leaf_kind == 1) {
            for (unsigned i = 0; i < 4; ++i) {
                if (sprites[i].point == node->anchor) {
                    sprite_order[i] = *cursor * 4;
                }
            }
        }
        return;
    }
    for (unsigned i = 0; i < node->count; ++i) {
        const KiProjectedDrawGroup *group = graph->group + graph->link[node->first + i];
        for (unsigned j = 0; j < group->count; ++j) {
            rank[graph->group_link[group->first + j]] = ++*cursor * 4;
        }
    }
}

static void chicago_rooftop_rank_vertices(ChicagoRooftopT3dMesh *mesh,
                                          const KiProjectedDrawAsset *graph,
                                          const ChicagoRooftopCamera *camera,
                                          const KiProjectedSpriteAsset sprites[4]) {
    uint64_t order = 0;
    for (unsigned i = 0; i < mesh->branch_count; ++i) {
        const KiProjectedDrawNode *node = graph->node + mesh->branches[i];
        const float plane =
            node->plane[0] * camera->x + node->plane[1] * camera->z + node->plane[2];
        order |= (uint64_t)(plane < 0.0f) << i;
    }
    if (mesh->rank_ready && order == mesh->order) {
        return;
    }
    mesh->order = order;
    uint16_t rank[KI_PROJECTED_DRAW_ITEMS] = {0};
    unsigned cursor = 0;
    for (unsigned root = 0; root < 3; ++root) {
        chicago_rooftop_rank_node(graph, graph->root[root], camera->x, camera->z, rank, &cursor,
                                  sprites, mesh->sprite_order);
    }
    assert(cursor * 4 < 0x800);
    for (unsigned i = 0; i < mesh->quad_count; ++i) {
        const uint16_t value = rank[mesh->primitive[i]];
        mesh->verts[2 * i].normA = value;
        mesh->verts[2 * i].normB = value;
        mesh->verts[2 * i + 1].normA = value;
        mesh->verts[2 * i + 1].normB = value;
    }
    mesh->rank_ready = true;
    data_cache_hit_writeback(mesh->verts, 2 * mesh->quad_count * sizeof mesh->verts[0]);
}

static void chicago_rooftop_t3d_view(T3DMat4 *matrix, const ChicagoRooftopCamera *v) {
    const float sx = v->sx, cx = v->cx, sy = v->sy, cy = v->cy;
    const float xx = v->x * CHICAGO_WORLD_SCALE, yy = v->y * CHICAGO_WORLD_SCALE,
                zz = v->z * CHICAGO_WORLD_SCALE;
    const float rz = xx * sx + zz * cx;
    *matrix = (T3DMat4){{{cx, sx * sy, -sx * cy, 0},
                         {0, cy, sy, 0},
                         {-sx, cx * sy, -cx * cy, 0},
                         {-xx * cx + zz * sx, -(rz * sy + yy * cy), rz * cy - yy * sy, 1}}};
}

static bool chicago_rooftop_t3d_visible(const ChicagoRooftopT3dBatch *b,
                                        const ChicagoRooftopCamera *view) {
    if (b->axis) {
        const float eye[] = {view->x, view->y, view->z};
        const float distance = b->axis > 0 ? eye[b->axis - 1] : -eye[-b->axis - 1];
        if (distance > b->bound) {
            return false;
        }
    }
    const float dx = b->center[0] - view->x, dy = b->center[1] - view->y,
                dz = b->center[2] - view->z;
    const float rz = dx * view->sx + dz * view->cx;
    const float x = dx * view->cx - dz * view->sx;
    const float y = rz * view->sy + dy * view->cy;
    const float z = rz * view->cy - dy * view->sy;
    const float rx = b->extent[0] * fabsf(view->cx) + b->extent[2] * fabsf(view->sx);
    const float ryz = b->extent[0] * fabsf(view->sx) + b->extent[2] * fabsf(view->cx);
    const float ry = ryz * fabsf(view->sy) + b->extent[1] * fabsf(view->cy);
    const float rd = ryz * fabsf(view->cy) + b->extent[1] * fabsf(view->sy);
    const float f = view->focal;
    return z + rd >= .04f && (x + rx) * f + view->ox * (z + rd) >= -1.f &&
           (-x + rx) * f + (320.f - view->ox) * (z + rd) >= -1.f &&
           (-y + ry) * f + view->oy * (z + rd) >= -1.f &&
           (y + ry) * f + (240.f - view->oy) * (z + rd) >= -1.f;
}

static void chicago_rooftop_t3d_batch(const T3DVertPacked *verts, const ChicagoRooftopT3dBatch *b) {
    for (unsigned first = 0; first < b->count; first += 14) {
        const unsigned n = b->count - first < 14 ? b->count - first : 14;
        t3d_vert_load(verts + (b->first + first) * 2, 0, n * 4);
        t3d_quad_draw_unindexed(0, n);
    }
}

void ki_chicago_rooftop_painter_prepare(KiChicagoRooftopAdapter *s) {
    if (!s->painter_workspace || s->painter_declined || s->painter_ready) {
        return;
    }
    if (!chicago_rooftop_make_mesh(s->painter_workspace, s->graph, &s->seed)) {
        s->painter_declined = true;
        return;
    }
    /* Keep the original BGR texture bank for the rooftop. The software
     * fall reconstructs the filtered bank before using it again. */
    for (unsigned slot = 0; slot < 8; ++slot) {
        ki_pack4_copy(s->materials->texture[1][slot], s->materials->texture[0][slot], 4096, 0);
    }
    data_cache_hit_writeback(s->materials->texture[1], sizeof s->materials->texture[1]);
    s->painter_ready = true;
}

static bool painter_initialized;

void ki_chicago_rooftop_painter_release(void) {
    if (painter_initialized) {
        /* Tiny3D keeps the overlay's depth offset across destroy/init.
         * Clear the painter flag before the logos reuse vertex normals. */
        t3d_state_set_depth_offset(0);
        rspq_wait();
        t3d_destroy();
        painter_initialized = false;
    }
}

void ki_chicago_rooftop_painter_draw(KiChicagoRooftopAdapter *s, uint16_t *output,
                                     const KiGame *g) {
    const KiLayeredCamera *camera = &g->simulation.projected_motion.camera;
    const unsigned phase = g->simulation.projected_motion.wobble_phase;
    uint16_t *depth = s->tick_rgba;
    /* Software feedback may carry the last row forward when the panorama
     * is fully below the viewport. Preserve that row while borrowing Z. */
    uint16_t history_row[320];
    memcpy(history_row, depth + 239 * 320, sizeof history_row);
    static T3DViewport viewport;
    ChicagoRooftopT3dMesh *mesh = s->painter_workspace;
    T3DMat4FP *view_matrices = mesh->view_matrices;
    uint16_t (*shade_tile)[128] = mesh->shade_tile;
    const unsigned shade_rows = 5 + mesh->solid_count;
    if (!painter_initialized) {
        t3d_init((T3DInitParams){.matrixStackSize = 2});
        viewport = t3d_viewport_create();
        viewport.guardBandScale = 8;
        painter_initialized = true;
    }
    const ChicagoRooftopCamera base = chicago_rooftop_camera(camera);
    chicago_rooftop_rank_vertices(mesh, s->graph, &base, s->sprites);
    const T3DVertPacked *verts = mesh->verts;
    const KiProjectedFallParameters *fall = ki_projected_fall_parameters(KI1_STAGE_CHICAGO_ROOFTOP);
    surface_t display = surface_make_linear(output, FMT_RGBA16, 320, 240);
    surface_t zbuf = surface_make_linear(depth, FMT_RGBA16, 320, 240);
    if (!mesh->tiles_ready) {
        for (unsigned slot = 3; slot <= 6; ++slot) {
            const uint16_t *window =
                s->palette7.colors + KI_PROJECTED_PALETTE7_PREFIX_WORDS + slot * 128 - 16;
            for (unsigned x = 0; x < 128; ++x) {
                shade_tile[slot - 3][x] = ki_projected_bgr_to_rgba(window[x]);
            }
        }
        for (unsigned i = 0; i < mesh->solid_count; ++i) {
            for (unsigned j = 0; j < 128; ++j) {
                shade_tile[5 + i][j] = ki_projected_bgr_to_rgba(mesh->solids[i]);
            }
        }
        data_cache_hit_writeback(shade_tile, shade_rows * sizeof shade_tile[0]);
        mesh->tiles_ready = true;
    }
    if (phase != mesh->phase) {
        uint16_t p[32];
        if (!ki_projected_palette20(p, phase)) {
            ki_n64_fatal("Cannot build Moonlit lightning palette");
        }
        for (unsigned x = 0; x < 128; ++x) {
            shade_tile[4][x] = x >= 16 && x < 48 ? ki_projected_bgr_to_rgba(p[x - 16]) : 1;
        }
        data_cache_hit_writeback(shade_tile[4], sizeof shade_tile[4]);
        mesh->phase = phase;
    }

    unsigned mask = 1;
    ChicagoRooftopCamera layer_views[10];
    T3DMat4 base_matrix;
    chicago_rooftop_t3d_view(&base_matrix, &base);
    for (unsigned i = 0; i < 10; ++i) {
        ChicagoRooftopCamera view = base;
        view.y += i * (float)fall->camera_y_offset / 65536.0f;
        if (i && !chicago_rooftop_layer_visible(&view)) {
            continue;
        }
        mask |= 1u << i;
        layer_views[i] = view;
        T3DMat4 v;
        chicago_rooftop_t3d_view(&v, &view);
        t3d_mat4_to_fixed_3x4(&view_matrices[i], &v);
    }
    data_cache_hit_writeback(view_matrices, sizeof mesh->view_matrices);
    data_cache_writeback_invalidate_all();
    rdpq_attach(&display, &zbuf);
    rdpq_clear_z(ZBUF_MAX);
    const float near = 25.6f, far = CHICAGO_FAR_PLANE * CHICAGO_WORLD_SCALE;
    const T3DMat4 projection = {
        {{base.focal / 160.f, 0, 0, 0},
         {0, base.focal / 120.f, 0, 0},
         {1.f - base.ox / 160.f, base.oy / 120.f - 1.f, -(far + near) / (far - near), -1.f},
         {0, 0, -2.f * far * near / (far - near), 0}}};
    t3d_viewport_set_w_normalize(&viewport, near, far);
    viewport.matCamera = base_matrix;
    viewport.matProj = projection;
    t3d_viewport_attach(&viewport);
    rdpq_mode_begin();
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_TEX);
    rdpq_mode_persp(false);
    rdpq_mode_zbuf(true, true);
    rdpq_mode_dithering(DITHER_NONE_NONE);
    rdpq_mode_end();
    t3d_state_set_drawflags(T3D_FLAG_TEXTURED | T3D_FLAG_DEPTH | T3D_FLAG_NO_LIGHT |
                            T3D_FLAG_CULL_BACK);
    unsigned oldkind = ~0u, oldmaterial = ~0u, active_layer = ~0u;
    for (unsigned j = 0; j < mesh->count; ++j) {
        const ChicagoRooftopT3dBatch *b = mesh->batches + j;
        for (unsigned layer = 0; layer < (b->repeat ? 10u : 1u); ++layer) {
            if (!(mask & (1u << layer))) {
                continue;
            }
            if (!chicago_rooftop_t3d_visible(b, &layer_views[layer])) {
                continue;
            }
            if (b->kind != oldkind || b->material != oldmaterial) {
                const void *tex;
                unsigned width, height;
                if (b->kind == 1) {
                    width = 64;
                    height = 32;
                    tex = s->materials->texture[1][b->material / 2] + (b->material & 1) * 2048;
                } else {
                    width = 128;
                    height = shade_rows;
                    tex = shade_tile;
                }
                surface_t tile = surface_make_linear((void *)tex, FMT_RGBA16, width, height);
                rdpq_tex_upload(TILE0, &tile, NULL);
                oldmaterial = b->material;
                oldkind = b->kind;
            }
            if (active_layer != layer) {
                t3d_matrix_set(&view_matrices[layer], false);
                /* The Tiny3D overlay reads the high bit as an arcade painter
                 * flag. The remaining bits give this repeat's depth range. */
                t3d_state_set_depth_offset((int16_t)(0xf000 - layer * 0x800 - 0x3fff));
                active_layer = layer;
            }
            chicago_rooftop_t3d_batch(verts, b);
        }
    }
    ki_chicago_rooftop_rdp_end_with_audio();
    chicago_rooftop_draw_ranked_sprites(output, depth, camera, &g->projected_scene7, s->sprites,
                                        mesh->sprite_order);
    memcpy(depth + 239 * 320, history_row, sizeof history_row);
}
