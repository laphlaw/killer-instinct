#include <libdragon.h>
#include "platform/n64/n64_error.h"
#include "projected_rdp.h"
#include "runtime/projected_draw.h"
#include "platform/n64/src/arenas/castle_rooftop/castle_rooftop_layers.h"
#include "platform/n64/src/arenas/chicago_rooftop/chicago_rooftop_layers.h"
#include "platform/n64/src/audio/audio.h"
#include "platform/n64/src/arenas/sky_platform/sky_platform_packed.h"
#include "core/stages.h"
#include "core/inline.h"

enum { WIDTH = 320, HEIGHT = 240, PALETTE_SLOTS = 10, PALETTE_WINDOW = 128 };

static _Alignas(16) uint32_t textures[PALETTE_SLOTS][PALETTE_WINDOW];
static bool enabled = true;
bool ki_castle_rooftop_floor_bilinear = true;
bool ki_chicago_rooftop_grate_bilinear = true;
unsigned ki_chicago_rooftop_light_phase;
static bool drawing_sky_platform;
static unsigned drawing_projected_stage;
static bool attached;
static bool geometry_mode;
static bool geometry_flat;
static const uint16_t *castle_rooftop_quad_texture;
static bool canvas_rgba;
static void (*desert_rooftop_after_submit)(void);
static const uint16_t *desert_rooftop_materials;
static const uint16_t *desert_rooftop_tiles;
static surface_t target;
static uint16_t *canvas;

typedef struct {
    uint16_t first, second;
} ProjectedEdgeRef;

/* Each painter pass keeps its projected vertices immutable through its CPU
 * barrier. Store indices so the full edge queue takes only four bytes per edge. */
static const int32_t (*edge_points)[3];

static ProjectedEdgeRef edges[KI_PROJECTED_DRAW_LINKS];
static unsigned edge_count;
static unsigned prepared, loaded_slot, triangles, batches, fallbacks;
static unsigned frames, total_triangles, total_batches, total_fallbacks;
unsigned ki_sky_platform_layers = (1u << KI_SKY_PLATFORM_LAYER_COUNT) - 1;

static struct {
    const KiProjectedAsset *owner;
    int32_t points[KI_SKY_PLATFORM_POINTS][3];
    float origin[3];
    rspq_block_t *commands;
    ProjectedEdgeRef edges[128];
    unsigned edge_count, triangles, observed, layers;
    unsigned texture_generation;
    bool recording;
} sky_platform_geometry;

static unsigned texture_generation;
static bool sky_cpu_boundary;

void ki_sky_platform_geometry_release(void) {
    assert(!sky_platform_geometry.recording);
    if (sky_platform_geometry.commands) {
        rspq_wait();
        rspq_block_free(sky_platform_geometry.commands);
        sky_platform_geometry.commands = NULL;
    }
    sky_platform_geometry.observed = 0;
    sky_platform_geometry.owner = NULL;
}

/* Match every projected coordinate and the original plane-test origin.
 * Sky Platform's validated sort nodes share anchors and retain the same order.
 * The attached backdrop owns the render target and changes independently. */
KiSkyPlatformGeometryPath
ki_sky_platform_geometry_begin(const KiProjectedAsset *owner,
                               const int32_t points[KI_SKY_PLATFORM_POINTS][3],
                               const float origin[3]) {
    assert(drawing_sky_platform && attached && canvas_rgba && !geometry_mode);
    const bool same =
        sky_platform_geometry.owner == owner &&
        sky_platform_geometry.layers == ki_sky_platform_layers &&
        !memcmp(sky_platform_geometry.origin, origin, sizeof sky_platform_geometry.origin) &&
        !memcmp(sky_platform_geometry.points, points, sizeof sky_platform_geometry.points);
    if (sky_platform_geometry.commands && same &&
        sky_platform_geometry.texture_generation == texture_generation) {
        rspq_block_run(sky_platform_geometry.commands);
        triangles = sky_platform_geometry.triangles;
        batches = 1;
        edge_count = sky_platform_geometry.edge_count;
        edge_points = sky_platform_geometry.points;
        memcpy(edges, sky_platform_geometry.edges, edge_count * sizeof edges[0]);
        return KI_SKY_PLATFORM_GEOMETRY_REPLAY;
    }
    if (!same || sky_platform_geometry.commands) {
        ki_sky_platform_geometry_release();
        sky_platform_geometry.owner = owner;
        sky_platform_geometry.layers = ki_sky_platform_layers;
        memcpy(sky_platform_geometry.origin, origin, sizeof sky_platform_geometry.origin);
        memcpy(sky_platform_geometry.points, points, sizeof sky_platform_geometry.points);
    }
    if (same && sky_platform_geometry.observed >= 8) {
        heap_stats_t heap;
        sys_get_heap_stats(&heap);
        /* The 40-triangle block uses 16 KiB with this SDK. Keep
         * contiguous headroom with the 48-triangle recording cap. */
        if (heap.free - heap.fragmented >= 64 * 1024) {
            rspq_block_begin();
            sky_platform_geometry.recording = true;
            return KI_SKY_PLATFORM_GEOMETRY_RECORD;
        }
    }
    return KI_SKY_PLATFORM_GEOMETRY_OBSERVE;
}

void ki_sky_platform_geometry_end(KiSkyPlatformGeometryPath path, bool drawn) {
    if (path == KI_SKY_PLATFORM_GEOMETRY_ORIGINAL || path == KI_SKY_PLATFORM_GEOMETRY_REPLAY) {
        return;
    }
    const bool eligible =
        drawn && attached && geometry_mode && batches == 1 && !fallbacks && !sky_cpu_boundary &&
        triangles > 0 && triangles <= 48 &&
        edge_count <= sizeof sky_platform_geometry.edges / sizeof sky_platform_geometry.edges[0];
    if (path == KI_SKY_PLATFORM_GEOMETRY_OBSERVE) {
        if (!eligible) {
            sky_platform_geometry.observed = 0;
        } else if (sky_platform_geometry.observed < 8) {
            ++sky_platform_geometry.observed;
        }
        return;
    }
    assert(eligible && sky_platform_geometry.recording);
    /* Record only GPU geometry. Edge smoothing still samples the
     * live background after the normal framebuffer ownership fence. */
    rdpq_mode_pop();
    geometry_mode = false;
    sky_platform_geometry.commands = rspq_block_end();
    sky_platform_geometry.recording = false;
    sky_platform_geometry.triangles = triangles;
    sky_platform_geometry.edge_count = edge_count;
    memcpy(sky_platform_geometry.edges, edges, edge_count * sizeof edges[0]);
    sky_platform_geometry.texture_generation = texture_generation;
    rspq_block_run(sky_platform_geometry.commands);
}

bool ki_projected_rdp_enabled(void) {
    return enabled;
}

bool ki_projected_rdp_toggle(void) {
    enabled = !enabled;
    if (!enabled) {
        ki_sky_platform_geometry_release();
    }
    frames = total_triangles = total_batches = total_fallbacks = 0;
    return enabled;
}

void ki_projected_rdp_begin(uint16_t *pixels, bool rgba) {
    assert(!canvas && !attached && !drawing_sky_platform && !drawing_projected_stage);
    assert(!rgba || enabled);
    drawing_sky_platform = true;
    sky_cpu_boundary = false;
    canvas = enabled ? pixels : NULL;
    canvas_rgba = rgba;
    prepared = triangles = batches = fallbacks = edge_count = 0;
}

void ki_projected_rdp_begin_bgr(uint16_t *pixels, unsigned stage) {
    assert(!canvas && !attached && !drawing_sky_platform && !drawing_projected_stage);
    canvas = pixels;
    canvas_rgba = false;
    const bool rooftop = stage >= KI1_STAGE_CASTLE_ROOFTOP && stage <= KI1_STAGE_DESERT_ROOFTOP;
    assert(rooftop);
    drawing_projected_stage = stage;
    prepared = triangles = batches = fallbacks = edge_count = 0;
}

void ki_desert_rooftop_rdp_begin(uint16_t *pixels, const uint16_t *materials, const uint16_t *tiles,
                                 bool target_attached) {
    ki_projected_rdp_begin_bgr(pixels, KI1_STAGE_DESERT_ROOFTOP);
    canvas_rgba = true;
    desert_rooftop_materials = materials;
    desert_rooftop_tiles = tiles;
    attached = target_attached;
}

const uint16_t *ki_desert_rooftop_rdp_texture_fallback(uint16_t *pixels, const uint16_t *original,
                                                       unsigned bank, unsigned slot) {
    if (desert_rooftop_materials && pixels == canvas) {
        return desert_rooftop_materials + (bank * 8 + slot) * 4096;
    }
    return original;
}

bool ki_projected_rdp_begin_indexed(uint16_t *pixels, const KiProjectedAsset *asset,
                                    unsigned frame) {
    assert(!canvas && !attached);
    if (!enabled || !ki_sky_platform_attach_indexed_rgba(&target, pixels, asset, frame)) {
        return false;
    }
    ki_projected_rdp_begin(pixels, true);
    attached = true;
    return true;
}

void ki_projected_rdp_flush(void) {
    if (drawing_sky_platform) {
        assert(!sky_platform_geometry.recording);
        sky_cpu_boundary = true;
    }
    if (!attached) {
        return;
    }
    if (geometry_mode) {
        rdpq_mode_pop();
    }
    // Attachment relinquishes the target's cache lines before drawing.
    // CPU painters call this before reading or writing the target again.
    rdpq_detach_wait();
    attached = geometry_mode = false;
}

int ki_projected_rdp_edge(uint16_t *pixels, const int32_t points[][3], unsigned first,
                          unsigned second, unsigned *edge_writes) {
    if (drawing_sky_platform && !ki_sky_platform_layer(KI_SKY_PLATFORM_SMOOTHING)) {
        return 1;
    }
    if (desert_rooftop_tiles && canvas == pixels) {
        return 1;
    }
    const int32_t *a = points[first], *b = points[second];
    int y0 = a[1] >> 16, y1 = b[1] >> 16;
    if (!canvas || canvas != pixels) {
        return ki_projected_edge(pixels, a[0] >> 16, y0, b[0] >> 16, y1, edge_writes);
    }
    if (y0 == y1) {
        return 1;
    }
    assert(edge_count < KI_PROJECTED_DRAW_LINKS && (!edge_count || points == edge_points));
    edge_points = points;
    edges[edge_count++] = (ProjectedEdgeRef){first, second};
    return 1;
}

bool ki_projected_rdp_cpu_barrier(unsigned *edge_writes) {
    ki_projected_rdp_flush();
    // Keep pending edge writes before the intervening CPU sprite or actor.
    bool ok = true;
    if (drawing_sky_platform && canvas_rgba && !ki_feedback_region_mode) {
        for (unsigned i = 0; i < edge_count && ok; ++i) {
            const int32_t *a = edge_points[edges[i].first], *b = edge_points[edges[i].second];
            ok = ki_projected_edge_native_rgba(canvas, a[0] >> 16, a[1] >> 16, b[0] >> 16,
                                               b[1] >> 16, edge_writes);
        }
    } else {
        for (unsigned i = 0; i < edge_count && ok; ++i) {
            const int32_t *a = edge_points[edges[i].first], *b = edge_points[edges[i].second];
            ok = ki_projected_edge_format(canvas, a[0] >> 16, a[1] >> 16, b[0] >> 16, b[1] >> 16,
                                          edge_writes, canvas_rgba);
        }
    }
    edge_count = 0;
    return ok;
}

void ki_desert_rooftop_rdp_after_submit(void (*work)(void)) {
    assert(!desert_rooftop_after_submit || !work);
    desert_rooftop_after_submit = work;
}

bool ki_projected_rdp_end(unsigned tick, unsigned *edge_writes) {
    if ((drawing_sky_platform || drawing_projected_stage == KI1_STAGE_DESERT_ROOFTOP ||
         drawing_projected_stage == KI1_STAGE_CASTLE_ROOFTOP ||
         drawing_projected_stage == KI1_STAGE_CHICAGO_ROOFTOP) &&
        canvas_rgba && attached && desert_rooftop_after_submit) {
        if (geometry_mode) {
            rdpq_mode_pop();
        }
        rdpq_detach();
        attached = geometry_mode = false;
        rspq_flush();
        desert_rooftop_after_submit();
        rspq_wait();
    }
    bool ok = ki_projected_rdp_cpu_barrier(edge_writes);
    canvas = NULL;
    desert_rooftop_materials = NULL;
    desert_rooftop_tiles = NULL;
    drawing_sky_platform = false;
    if (drawing_projected_stage) {
        if (tick < 5 || !(tick % 240)) {
            debugf("%s_RDP_FRAME tick=%u triangles=%u batches=%u fallbacks=%u\n",
                   drawing_projected_stage == KI1_STAGE_DESERT_ROOFTOP    ? "SUNSET"
                   : drawing_projected_stage == KI1_STAGE_CHICAGO_ROOFTOP ? "MOONLIT"
                                                                          : "STORM",
                   tick, triangles, batches, fallbacks);
        }
        drawing_projected_stage = 0;
        return ok;
    }
    total_triangles += triangles;
    total_batches += batches;
    total_fallbacks += fallbacks;
    if (++frames == 1 || frames % 60 == 0) {
        debugf("SKY_RDP_FRAME enabled=%u tick=%u frames=%u triangles=%u batches=%u fallbacks=%u "
               "direct=%u\n",
               enabled, tick, frames, total_triangles, total_batches, total_fallbacks, canvas_rgba);
    }
    return ok;
}

uint16_t ki_projected_rdp_fallback_color(uint16_t *pixels, uint16_t color) {
    return canvas_rgba && canvas == pixels ? ki_projected_bgr_to_rgba(color) : color;
}

const uint16_t *ki_projected_rdp_fallback_palette(uint16_t *pixels, const uint16_t *palette,
                                                  unsigned colors) {
    static uint16_t converted[KI_PROJECTED_PALETTE7_WORDS];
    if (!canvas_rgba || canvas != pixels) {
        return palette;
    }
    assert(colors <= KI_PROJECTED_PALETTE7_WORDS);
    for (unsigned i = 0; i < colors; ++i) {
        converted[i] = ki_projected_bgr_to_rgba(palette[i]);
    }
    return converted;
}

static void geometry_begin(void) {
    if (geometry_mode) {
        return;
    }
    if (!attached) {
        data_cache_writeback_invalidate_all();
        target = surface_make_linear(canvas, FMT_RGBA16, WIDTH, HEIGHT);
        rdpq_attach(&target, NULL);
        attached = true;
    }
    rdpq_mode_push();
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_TEX);
    rdpq_set_blend_color(RGBA32(0, 0, 0, 1));
    uint64_t coverage = canvas_rgba ? SOM_COVERAGE_DEST_ZAP : SOM_COVERAGE_DEST_CLAMP;
    rdpq_set_other_modes_raw(SOM_TF0_RGB | SOM_TF1_RGB | SOM_RGBDITHER_NONE | SOM_ALPHADITHER_NONE |
                             SOM_ALPHACOMPARE_THRESHOLD | coverage |
                             (UINT64_C(1) << SOM_BLALPHA_SHIFT));
    geometry_mode = true;
    geometry_flat = false;
    loaded_slot = ~0u;
    ++batches;
}

static void geometry_textured(void) {
    geometry_begin();
    if (!geometry_flat) {
        return;
    }
    rdpq_mode_combiner(RDPQ_COMBINER_TEX);
    geometry_flat = false;
}

void ki_desert_rooftop_rdp_resume(void) {
    const bool drawing = drawing_projected_stage == KI1_STAGE_DESERT_ROOFTOP;
    assert(drawing && canvas_rgba);
    geometry_begin();
}

bool ki_desert_rooftop_rdp_solid(uint16_t *pixels, uint16_t color,
                                 const KiShadedVertex vertices[3]) {
    if (!desert_rooftop_materials || pixels != canvas) {
        return false;
    }
    if (ki_raster_clip(vertices[0]) & ki_raster_clip(vertices[1]) & ki_raster_clip(vertices[2])) {
        return true;
    }
    float v[3][2];
    for (unsigned i = 0; i < 3; ++i) {
        const KiShadedVertex p = vertices[i];
        if (p.x < -1024 || p.x > 1023 || p.y < -1024 || p.y > 1023) {
            return false;
        }
        v[i][0] = p.x;
        v[i][1] = p.y;
    }
    int dx1 = vertices[1].x - vertices[0].x, dy1 = vertices[1].y - vertices[0].y;
    int dx2 = vertices[2].x - vertices[0].x, dy2 = vertices[2].y - vertices[0].y;
    if (dx1 * dy2 == dx2 * dy1) {
        return true;
    }

    geometry_begin();
    if (!geometry_flat) {
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        geometry_flat = true;
    }
    rdpq_set_prim_color(
        RGBA32((color & 31) << 3, ((color >> 5) & 31) << 3, ((color >> 10) & 31) << 3, 255));
    rdpq_triangle(&TRIFMT_FILL, v[0], v[1], v[2]);
    ++triangles;
    return true;
}

bool ki_desert_rooftop_rdp_texture(uint16_t *pixels, unsigned bank, unsigned slot,
                                   const KiTexturedVertex vertices[3]) {
    if (!desert_rooftop_tiles || pixels != canvas) {
        return false;
    }
    unsigned clip = 15;
    float v[3][5];
    for (unsigned i = 0; i < 3; ++i) {
        KiTexturedVertex p = vertices[i];
        clip &= ki_raster_clip((KiShadedVertex){p.x, p.y, 0});
        if (p.x < -1024 || p.x > 1023 || p.y < -1024 || p.y > 1023) {
            return false;
        }
        v[i][0] = p.x;
        v[i][1] = p.y;
        v[i][2] = p.u * .5f;
        v[i][3] = p.v * .5f;
        v[i][4] = 1;
    }
    int dx1 = vertices[1].x - vertices[0].x, dy1 = vertices[1].y - vertices[0].y;
    int dx2 = vertices[2].x - vertices[0].x, dy2 = vertices[2].y - vertices[0].y;
    if (clip || dx1 * dy2 == dx2 * dy1) {
        return true;
    }

    geometry_textured();
    unsigned texture = bank * 8 + slot;
    unsigned tile = PALETTE_SLOTS + texture;
    if (loaded_slot != tile) {
        surface_t image = surface_make_linear(
            (void *)(desert_rooftop_tiles + texture * KI_DESERT_ROOFTOP_MATERIAL_TEXELS),
            FMT_RGBA16, KI_DESERT_ROOFTOP_MATERIAL_SIZE, KI_DESERT_ROOFTOP_MATERIAL_SIZE);
        rdpq_tex_upload(TILE0, &image,
                        &(rdpq_texparms_t){
                            .s.repeats = REPEAT_INFINITE,
                            .t.repeats = REPEAT_INFINITE,
                        });
        loaded_slot = tile;
    }
    rdpq_triangle(&TRIFMT_TEX, v[0], v[1], v[2]);
    ++triangles;
    return true;
}

typedef struct {
    float x, y, z, u, v;
} DesertRooftopFloorVertex;

typedef struct {
    float x, y, z, cx, sx, cy, sy, focal, ox, oy;
} DesertRooftopCamera;

static float floor_distance(DesertRooftopFloorVertex p, unsigned plane, float focal, float ox,
                            float oy) {
    switch (plane) {
    case 0:
        return p.z - 0.05f;
    case 1:
        return p.x * focal + ox * p.z;
    case 2:
        return (320 - ox) * p.z - p.x * focal;
    case 3:
        return oy * p.z - p.y * focal;
    default:
        return (240 - oy) * p.z + p.y * focal;
    }
}

/* Most quads are entirely inside or outside a plane. Avoid rebuilding and
 * copying their vertex list; mixed cases retain the original intersection math. */
static inline __attribute__((always_inline)) unsigned
desert_rooftop_clip_plane(DesertRooftopFloorVertex vertices[10], unsigned count, unsigned plane,
                          float focal, float ox, float oy) {
    float distance[10];
    unsigned inside = 0;
    for (unsigned i = 0; i < count; ++i) {
        distance[i] = floor_distance(vertices[i], plane, focal, ox, oy);
        inside += distance[i] >= 0;
    }
    if (inside == count) {
        return count;
    }
    if (!inside) {
        return 0;
    }
    DesertRooftopFloorVertex clipped[10];
    unsigned next = 0;
    DesertRooftopFloorVertex a = vertices[count - 1];
    float da = distance[count - 1];
    for (unsigned i = 0; i < count; ++i) {
        DesertRooftopFloorVertex b = vertices[i];
        float db = distance[i];
        if ((da < 0) != (db < 0)) {
            float t = da / (da - db);
            clipped[next++] = (DesertRooftopFloorVertex){
                a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
                a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t,
            };
        }
        if (db >= 0) {
            clipped[next++] = b;
        }
        a = b;
        da = db;
    }
    memcpy(vertices, clipped, next * sizeof *vertices);
    return next;
}

static DesertRooftopCamera desert_rooftop_camera(const KiLayeredCamera *camera) {
    const int32_t *q = camera->value;
    const float unit = 1.0f / 65536.0f;
    const float cx = ki_layered_source_cos(q[4] * unit), sx = ki_layered_source_sin(q[4] * unit);
    const float cy = ki_layered_source_cos(q[5] * unit), sy = ki_layered_source_sin(q[5] * unit);
    const float distance = q[3] * unit;
    return (DesertRooftopCamera){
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

#if KI_N64_STORM_TRIANGLE_ABI
#include <rdpq_constants.h>
_Static_assert(!RDPQ_TRIANGLE_REFERENCE && TILE0 == 0 && RDPQ_CMD_TRI == 0x08 &&
                   RDPQ_CMD_TRIANGLE_DATA == 0x1F && RDPQ_CMD_TRIANGLE == 0x1E,
               "Unexpected triangle overlay ABI");
extern void __rdpq_autosync_use(uint32_t);

/* Pack each shared fan vertex once using the pinned SDK TRIFMT_TEX rules. */
typedef struct {
    uint32_t xy, st;
    int32_t w, inverse;
} CastleRoofVertex;

static int32_t castle_rooftop_s16_16(float f) {
    if (f >= 32768.f) {
        return INT32_MAX;
    }
    if (f < -32768.f) {
        return INT32_MIN;
    }
    return (int32_t)floorf(f * 65536.f);
}

static CastleRoofVertex castle_roof_vertex(const float p[5]) {
    const int16_t x = (int16_t)floorf(p[0] * 4.f), y = (int16_t)floorf(p[1] * 4.f);
    const int16_t s = (int16_t)(p[2] * 32.f), t = (int16_t)(p[3] * 32.f);
    return (CastleRoofVertex){((uint32_t)(uint16_t)x << 16) | (uint16_t)y,
                              ((uint32_t)(uint16_t)s << 16) | (uint16_t)t,
                              castle_rooftop_s16_16(1.f / p[4]), castle_rooftop_s16_16(p[4])};
}

static void castle_roof_triangle(const CastleRoofVertex *a, const CastleRoofVertex *b,
                                 const CastleRoofVertex *c) {
    __rdpq_autosync_use(AUTOSYNC_PIPE | AUTOSYNC_TILE(TILE0) | AUTOSYNC_TMEM(0));
    rspq_write(RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE_DATA, 0, a->xy, 0, 0, a->st, a->w, a->inverse);
    rspq_write(RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE_DATA, 32, b->xy, 0, 0, b->st, b->w, b->inverse);
    rspq_write(RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE_DATA, 64, c->xy, 0, 0, c->st, c->w, c->inverse);
    rdpq_write(12, RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE, 0xC000 | ((RDPQ_CMD_TRI | 2) << 8));
}
#endif

static void rooftop_textured_quad_s(const DesertRooftopCamera *camera, const float xyz[4][3],
                                    const uint16_t *texture, unsigned tile_width,
                                    unsigned tile_height, float left, float right, float top,
                                    float bottom, const rdpq_texparms_t *wrap,
                                    const float *s_coords) {
    const float focal = camera->focal, ox = camera->ox, oy = camera->oy;
    /* Clipping a convex quadrilateral against five planes adds at most
     * one vertex per plane. */
    DesertRooftopFloorVertex vertices[10];
    unsigned count = 4;
    for (unsigned i = 0; i < 4; ++i) {
        bool right_corner = i == 1 || i == 2;
        const float dx = xyz[i][0] - camera->x, dy = xyz[i][1] - camera->y,
                    dz = xyz[i][2] - camera->z;
        const float rz = dx * camera->sx + dz * camera->cx;
        vertices[i] = (DesertRooftopFloorVertex){
            dx * camera->cx - dz * camera->sx,
            rz * camera->sy + dy * camera->cy,
            rz * camera->cy - dy * camera->sy,
            s_coords       ? s_coords[i]
            : right_corner ? right
                           : left,
            i >= 2 ? bottom : top,
        };
    }
    const bool castle_rooftop = drawing_projected_stage == KI1_STAGE_CASTLE_ROOFTOP ||
                                drawing_projected_stage == KI1_STAGE_CHICAGO_ROOFTOP;
    const bool direct_rooftop = canvas_rgba && castle_rooftop;
    if (direct_rooftop) {
        count = desert_rooftop_clip_plane(vertices, 4, 0, focal, ox, oy);
        if (count) {
            count = desert_rooftop_clip_plane(vertices, count, 1, focal, ox, oy);
        }
        if (count) {
            count = desert_rooftop_clip_plane(vertices, count, 2, focal, ox, oy);
        }
        if (count) {
            count = desert_rooftop_clip_plane(vertices, count, 3, focal, ox, oy);
        }
        if (count) {
            count = desert_rooftop_clip_plane(vertices, count, 4, focal, ox, oy);
        }
    } else {
        for (unsigned plane = 0; plane < 5 && count; ++plane) {
            count = desert_rooftop_clip_plane(vertices, count, plane, focal, ox, oy);
        }
    }
    if (count < 3) {
        return;
    }
    float v[10][5];
    for (unsigned i = 0; i < count; ++i) {
        DesertRooftopFloorVertex p = vertices[i];
        const float inv_z = 1 / p.z;
        v[i][0] = ox + p.x * focal * inv_z;
        v[i][1] = oy - p.y * focal * inv_z;
        v[i][2] = p.u;
        v[i][3] = p.v;
        v[i][4] = inv_z;
    }
    geometry_textured();
    if (!castle_rooftop || !castle_rooftop_quad_texture) {
        rdpq_mode_persp(true);
    }
    surface_t image = surface_make_linear((void *)texture, FMT_RGBA16, tile_width, tile_height);
    if (!castle_rooftop || castle_rooftop_quad_texture != texture) {
        rdpq_tex_upload(TILE0, &image, wrap);
    }
    if (castle_rooftop) {
        castle_rooftop_quad_texture = texture;
    }
#if KI_N64_STORM_TRIANGLE_ABI
    if (direct_rooftop) {
        CastleRoofVertex packed[10];
        for (unsigned i = 0; i < count; ++i) {
            packed[i] = castle_roof_vertex(v[i]);
        }
        for (unsigned i = 1; i + 1 < count; ++i) {
            castle_roof_triangle(&packed[0], &packed[i], &packed[i + 1]);
        }
    } else
#endif
    {
        for (unsigned i = 1; i + 1 < count; ++i) {
            rdpq_triangle(&TRIFMT_TEX, v[0], v[i], v[i + 1]);
        }
    }
    triangles += count - 2;
    if (!castle_rooftop) {
        rdpq_mode_persp(false);
    }
    loaded_slot = ~0u;
}

static inline void rooftop_textured_quad(const DesertRooftopCamera *camera, const float xyz[4][3],
                                         const uint16_t *texture, unsigned tile_width,
                                         unsigned tile_height, float left, float right, float top,
                                         float bottom, const rdpq_texparms_t *wrap) {
    rooftop_textured_quad_s(camera, xyz, texture, tile_width, tile_height, left, right, top, bottom,
                            wrap, NULL);
}

static void rooftop_quad(const DesertRooftopCamera *camera, const float xyz[4][3],
                         const uint16_t *texture, float width, float top, float bottom, bool repeat,
                         bool mirror) {
    const rdpq_texparms_t wrap = {
        .s = {.repeats = REPEAT_INFINITE, .mirror = mirror},
        .t = {.repeats = REPEAT_INFINITE},
    };
    rooftop_textured_quad(camera, xyz, texture, KI_DESERT_ROOFTOP_MATERIAL_SIZE,
                          KI_DESERT_ROOFTOP_MATERIAL_SIZE, 0, width, top, bottom,
                          repeat ? &wrap : NULL);
}

static void desert_rooftop_quad(const DesertRooftopCamera *camera, const float xyz[4][3],
                                const uint16_t *texture) {
    rooftop_quad(camera, xyz, texture, 31.99f, 0, 31.99f, false, false);
}

static void desert_rooftop_floor_quad(const DesertRooftopCamera *camera, const float xyz[4][3],
                                      const uint16_t *texture) {
    geometry_textured();
    rdpq_mode_filter(FILTER_BILINEAR);
    desert_rooftop_quad(camera, xyz, texture);
    rdpq_mode_filter(FILTER_POINT);
}

bool ki_desert_rooftop_rdp_floor(uint16_t *pixels, const KiLayeredCamera *camera) {
    if (!desert_rooftop_tiles || pixels != canvas) {
        return false;
    }
    DesertRooftopCamera view = desert_rooftop_camera(camera);
    if (view.y <= 14.0f) {
        return true;
    }
    static const float xyz[4][3] = {
        {-1.72f, 14, -1.72f},
        {1.688f, 14, -1.72f},
        {1.688f, 14, 1.688f},
        {-1.72f, 14, 1.688f},
    };
    desert_rooftop_floor_quad(&view, xyz,
                              desert_rooftop_tiles + 13 * KI_DESERT_ROOFTOP_MATERIAL_TEXELS);
    return true;
}

#include "platform/n64/src/arenas/desert_rooftop/desert_rooftop_mesh.h"

bool ki_desert_rooftop_rdp_walls(uint16_t *pixels, const KiLayeredCamera *camera, bool shaped) {
    if (!desert_rooftop_tiles || pixels != canvas) {
        return false;
    }
    DesertRooftopCamera view = desert_rooftop_camera(camera);
    if (shaped) {
        // The mesh winds around the shell from the -Z side, followed by the roof.
        // Without a depth buffer, walk both ways from the far wall's midpoint so
        // recessed side faces cannot paint over the nearer corner lights.
        enum { QUADS_PER_SIDE = 12, WALL_QUADS = 4 * QUADS_PER_SIDE };

        int far_side =
            fabsf(view.z) >= fabsf(view.x) ? (view.z >= 0 ? 0 : 2) : (view.x >= 0 ? 3 : 1);
        int start = far_side * QUADS_PER_SIDE + QUADS_PER_SIDE / 2;
        for (unsigned slot = 0; slot < sizeof desert_rooftop_mesh / sizeof *desert_rooftop_mesh;
             ++slot) {
            int i = slot;
            if (slot < WALL_QUADS) {
                int step = slot / 2;
                i = (slot & 1) ? start - 1 - step : start + step;
                if (i < 0) {
                    i += WALL_QUADS;
                } else if (i >= WALL_QUADS) {
                    i -= WALL_QUADS;
                }
            }
            const float (*p)[3] = desert_rooftop_mesh[i].point;
            if (desert_rooftop_mesh[i].roof) {
                if (view.y <= 14.0f) {
                    continue;
                }
            } else {
                float x = p[1][0] - p[0][0], z = p[1][2] - p[0][2];
                float y = p[2][1] - p[0][1];
                float ny = z * (p[2][0] - p[0][0]) - x * (p[2][2] - p[0][2]);
                if (-z * y * (view.x - p[0][0]) + ny * (view.y - p[0][1]) +
                        x * y * (view.z - p[0][2]) >=
                    0) {
                    continue;
                }
            }
            unsigned tile = desert_rooftop_mesh[i].tile;
            bool repeat = !desert_rooftop_mesh[i].roof && (tile == 0 || tile == 6);
            bool mirror = repeat && tile == 0 && p[2][1] == 13.5f &&
                          (fabsf(p[3][0] - p[2][0]) > 0.8f || fabsf(p[3][2] - p[2][2]) > 0.8f);
            if (repeat) {
                tile = tile == 6 ? KI_DESERT_ROOFTOP_CORNER_STONE_TILE
                                 : KI_DESERT_ROOFTOP_WALL_STONE_TILE;
            }
            const uint16_t *texture =
                desert_rooftop_tiles + tile * KI_DESERT_ROOFTOP_MATERIAL_TEXELS;
            if (desert_rooftop_mesh[i].roof) {
                desert_rooftop_floor_quad(&view, p, texture);
            } else if (repeat) {
                rooftop_quad(&view, p, texture, mirror ? 64.0f : 32.0f, (p[2][1] - p[0][1]) * 64.0f,
                             0, true, mirror);
            } else {
                desert_rooftop_quad(&view, p, texture);
            }
        }
        return true;
    }
    static const float walls[4][4][3] = {
        {{-1.7f, 6, -1.7f}, {1.7f, 6, -1.7f}, {1.7f, 14, -1.7f}, {-1.7f, 14, -1.7f}},
        {{1.7f, 6, -1.7f}, {1.7f, 6, 1.7f}, {1.7f, 14, 1.7f}, {1.7f, 14, -1.7f}},
        {{1.7f, 6, 1.7f}, {-1.7f, 6, 1.7f}, {-1.7f, 14, 1.7f}, {1.7f, 14, 1.7f}},
        {{-1.7f, 6, 1.7f}, {-1.7f, 6, -1.7f}, {-1.7f, 14, -1.7f}, {-1.7f, 14, 1.7f}},
    };
    const bool visible[4] = {view.z > -1.7f, view.x < 1.7f, view.z<1.7f, view.x> - 1.7f};
    for (unsigned i = 0; i < 4; ++i) {
        if (visible[i]) {
            desert_rooftop_quad(&view, walls[i],
                                desert_rooftop_tiles + KI_DESERT_ROOFTOP_WALL_TILE *
                                                           KI_DESERT_ROOFTOP_MATERIAL_TEXELS);
        }
    }
    return true;
}

void ki_rooftop_prepare_panorama(uint16_t *dest, const uint8_t *source, unsigned rows) {
    for (unsigned y = 0; y < rows; ++y) {
        for (unsigned x = 0; x < 960; ++x) {
            dest[x] = (uint16_t)(source[x * 2] | (source[x * 2 + 1] << 8));
        }
        dest += 960;
        source += 1928;
        if ((y & 7u) == 7u && ki_n64_audio_load_yields()) {
            ki_n64_audio_load_service();
        }
    }
}

void ki_rooftop_panorama(uint16_t *pixels, const uint16_t *source, unsigned rows,
                         const uint8_t *raw, int top, int split, int bottom, const int32_t pan[2]) {
    int columns[2] = {pan[0] % 960, pan[1] % 960};
    for (unsigned i = 0; i < 2; ++i) {
        if (columns[i] < 0) {
            columns[i] += 960;
        }
    }
    for (int y = 0; y < 240; ++y) {
        uint16_t *dest = pixels + y * 320;
        if (y < top || y >= bottom) {
            memset(dest, 0, 640);
            continue;
        }
        unsigned x = columns[y >= split];
        unsigned row_index = y - top;
        unsigned count = 960 - x < 320 ? 960 - x : 320;
        if (source && row_index < rows) {
            const uint16_t *row = source + row_index * 960;
            memcpy(dest, row + x, count * sizeof *dest);
            if (count < 320) {
                memcpy(dest + count, row, (320 - count) * sizeof *dest);
            }
        } else {
            const uint8_t *row = raw + row_index * 1928;
            for (unsigned i = 0; i < count; ++i) {
                dest[i] = (uint16_t)(row[(x + i) * 2] | (row[(x + i) * 2 + 1] << 8));
            }
            for (unsigned i = count; i < 320; ++i) {
                dest[i] = (uint16_t)(row[(i - count) * 2] | (row[(i - count) * 2 + 1] << 8));
            }
        }
    }
}

#include "platform/n64/src/arenas/castle_rooftop/castle_rooftop_mesh.h"
#include "platform/n64/src/arenas/chicago_rooftop/chicago_rooftop_mesh.h"

enum {
    CHICAGO_ROOFTOP_FLOOR_MATERIAL = 3,
    CHICAGO_ROOFTOP_FLOOR_PANELS = 10,
    CHICAGO_ROOFTOP_FLOOR_SHADES = 16,
    CHICAGO_ROOFTOP_GRATE_MATERIAL = 4,
    CHICAGO_ROOFTOP_WALL_SOLID = 9,
    CHICAGO_ROOFTOP_WALL_SOLID_SIZE = 4,
    CHICAGO_ROOFTOP_WALL_PULSE = 10,
};

enum {
    CASTLE_ROOFTOP_STONE = 1,
    CASTLE_ROOFTOP_TRIM = 2,
    CASTLE_ROOFTOP_MINARET = 3,
    CASTLE_ROOFTOP_EDGE = 6,
    CASTLE_ROOFTOP_WINDOW = 7,
    CASTLE_ROOFTOP_LOWER_WALL = 8,
    CASTLE_ROOFTOP_BEVEL = 9,
    CASTLE_ROOFTOP_RETURN = 10,
};

static void castle_rooftop_wall_quad(const DesertRooftopCamera *view, const float points[4][3],
                                     const uint16_t tiles[11][1024]) {
    /* Each 0.8-unit bay repeats original stone or window art. The bottom
     * two courses alternate stone and window panels on the recovered mesh. */
    float lower[4][3], strip[4][3], upper[4][3], cornice[4][3];
    memcpy(lower, points, sizeof lower);
    memcpy(strip, points, sizeof strip);
    memcpy(upper, points, sizeof upper);
    memcpy(cornice, points, sizeof cornice);
    lower[2][1] = lower[3][1] = 11.64f;
    strip[0][1] = strip[1][1] = 11.6f;
    strip[2][1] = strip[3][1] = 12.0f;
    upper[0][1] = upper[1][1] = 12.0f;
    upper[2][1] = upper[3][1] = 13.58f;
    cornice[0][1] = cornice[1][1] = 13.58f;
    rooftop_quad(view, lower, tiles[CASTLE_ROOFTOP_LOWER_WALL], 96, 0, 32, true, false);
    desert_rooftop_quad(view, strip, tiles[4]);
    rooftop_quad(view, upper, tiles[CASTLE_ROOFTOP_WINDOW], 192, 64, 0, true, false);
    rooftop_quad(view, cornice, tiles[CASTLE_ROOFTOP_TRIM], 384, 32, 0, true, false);
}

typedef enum { CASTLE_ROOF_LIVE, CASTLE_ROOF_RECORD, CASTLE_ROOF_REPLAY } CastleRoofDraw;

static struct {
    rspq_block_t *commands;
    KiLayeredCamera camera;
    const KiProjectedMaterials *materials;
    const KiProjectedPalette7 *palette;
    unsigned triangles;
    bool floor_bilinear, valid;
} castle_roof;

void ki_castle_rooftop_release_roof_block(void) {
    if (castle_roof.commands) {
        rspq_wait();
        rspq_block_free(castle_roof.commands);
        castle_roof.commands = NULL;
    }
    castle_roof.valid = false;
}

/* The roof's immutable materials, camera and floor filter determine the
 * entire RGBA command stream. Panorama and the target attachment stay live. */
static CastleRoofDraw castle_roof_pick(const KiLayeredCamera *camera,
                                       const KiProjectedMaterials *materials,
                                       const KiProjectedPalette7 *palette) {
    const bool drawing = drawing_projected_stage == KI1_STAGE_CASTLE_ROOFTOP;
    assert(attached && canvas_rgba && drawing);
    const bool same = castle_roof.valid && castle_roof.materials == materials &&
                      castle_roof.palette == palette &&
                      castle_roof.floor_bilinear == ki_castle_rooftop_floor_bilinear &&
                      !memcmp(&castle_roof.camera, camera, sizeof *camera);
    if (same && castle_roof.commands) {
        rspq_block_run(castle_roof.commands);
        triangles = castle_roof.triangles;
        batches = 1;
        return CASTLE_ROOF_REPLAY;
    }
    if (!same) {
        ki_castle_rooftop_release_roof_block();
        castle_roof.camera = *camera;
        castle_roof.materials = materials;
        castle_roof.palette = palette;
        castle_roof.floor_bilinear = ki_castle_rooftop_floor_bilinear;
        castle_roof.valid = true;
        return CASTLE_ROOF_LIVE;
    }
    /* Bounded triangle count and contiguous heap for SDK command chunks. */
    if (!castle_roof.triangles || castle_roof.triangles > 64) {
        return CASTLE_ROOF_LIVE;
    }
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    if (heap.free - heap.fragmented < 64 * 1024) {
        return CASTLE_ROOF_LIVE;
    }
    rspq_block_begin();
    return CASTLE_ROOF_RECORD;
}

static void castle_roof_keep(CastleRoofDraw draw) {
    if (draw == CASTLE_ROOF_LIVE) {
        castle_roof.triangles = triangles;
        return;
    }
    assert(draw == CASTLE_ROOF_RECORD && castle_roof.valid && triangles == castle_roof.triangles &&
           batches == 1 && geometry_mode && attached && !fallbacks && !edge_count);
    rdpq_mode_pop();
    geometry_mode = false;
    castle_roof.commands = rspq_block_end();
    rspq_block_run(castle_roof.commands);
}

/* At every original panel corner the shade depends on the parity of X-Z.
 * The panel diagonals follow constant X-Z, so neighboring triangles form
 * continuous diagonal strips with one linear shade gradient across each. */
static void chicago_rooftop_draw_floor_repeat(const DesertRooftopCamera *view,
                                              const uint16_t *ramp) {
    static const float roof[4][3] = {
        {-2.16f, 14.4f, -2.16f},
        {2.16f, 14.4f, -2.16f},
        {2.16f, 14.4f, 2.16f},
        {-2.16f, 14.4f, 2.16f},
    };
    /* Twenty alternating shade ramps run along the x-z diagonal.
     * One repeated, mirrored ramp draws those same stripes over the roof. */
    static const float s_coords[4] = {160, 320, 160, 0};
    const rdpq_texparms_t wrap = {.s = {.repeats = REPEAT_INFINITE, .mirror = true}};
    rooftop_textured_quad_s(view, roof, ramp, CHICAGO_ROOFTOP_FLOOR_SHADES, 1, 0, 0, 0, 0, &wrap,
                            s_coords);
}

static void chicago_rooftop_draw_floor(const DesertRooftopCamera *view, const uint16_t *ramp) {
    static const float coordinates[CHICAGO_ROOFTOP_FLOOR_PANELS + 1] = {
        -2.16f, -1.728f, -1.296f, -0.864f, -0.432f, 0, 0.432f, 0.864f, 1.296f, 1.728f, 2.16f,
    };
    /* Cover small RDP rasterization gaps where two strips share an edge. */
    static const float roof[4][3] = {
        {-2.16f, 14.4f, -2.16f},
        {2.16f, 14.4f, -2.16f},
        {2.16f, 14.4f, 2.16f},
        {-2.16f, 14.4f, 2.16f},
    };
    rooftop_textured_quad(view, roof, ramp, CHICAGO_ROOFTOP_FLOOR_SHADES, 1, 8, 8, 0, 0, NULL);
    float near_x = coordinates[0], near_z = coordinates[CHICAGO_ROOFTOP_FLOOR_PANELS];
    float far_x = near_x, far_z = near_z;
    for (int diagonal = 1 - CHICAGO_ROOFTOP_FLOOR_PANELS; diagonal <= CHICAGO_ROOFTOP_FLOOR_PANELS;
         ++diagonal) {
        const float next_near_x = coordinates[diagonal > 0 ? diagonal : 0];
        const float next_near_z = coordinates[diagonal < 0 ? -diagonal : 0];
        const float next_far_x =
            coordinates[CHICAGO_ROOFTOP_FLOOR_PANELS + (diagonal < 0 ? diagonal : 0)];
        const float next_far_z =
            coordinates[CHICAGO_ROOFTOP_FLOOR_PANELS - (diagonal > 0 ? diagonal : 0)];
        const float quad[4][3] = {
            {near_x, 14.4f, near_z},
            {next_near_x, 14.4f, next_near_z},
            {next_far_x, 14.4f, next_far_z},
            {far_x, 14.4f, far_z},
        };
        const bool rising = (diagonal + CHICAGO_ROOFTOP_FLOOR_PANELS) % 2 != 0;
        rooftop_textured_quad(view, quad, ramp, CHICAGO_ROOFTOP_FLOOR_SHADES, 1, rising ? 1 : 15,
                              rising ? 15 : 1, 0, 0, NULL);
        near_x = next_near_x;
        near_z = next_near_z;
        far_x = next_far_x;
        far_z = next_far_z;
    }
}

/* Only one rooftop is resident. Share converted tiles across stages. */
typedef union {
    uint16_t castle_rooftop[11][1024];

    struct {
        uint16_t floor[CHICAGO_ROOFTOP_FLOOR_SHADES];
        uint16_t floor_repeat[CHICAGO_ROOFTOP_FLOOR_SHADES];
        uint16_t wall[CHICAGO_ROOFTOP_WALL_SOLID - 4][1024];
        uint16_t pulse[32];
        uint16_t grate[KI_DESERT_ROOFTOP_MATERIAL_TEXELS];
        uint16_t solid[CHICAGO_ROOFTOP_WALL_SOLID_SIZE * CHICAGO_ROOFTOP_WALL_SOLID_SIZE];
    } chicago_rooftop;
} RooftopTiles;

/* Converts the eleven Castle Rooftop tiles from the stage materials. */
KI_ALWAYS_INLINE void castle_rooftop_load_tiles(uint16_t (*tiles)[1024],
                                                const KiProjectedMaterials *materials,
                                                const KiProjectedPalette7 *palette7, bool rgba) {
    for (unsigned tile = 0; tile < 11; ++tile) {
        for (unsigned i = 0; i < 1024; ++i) {
            unsigned x = i % 32, y = i / 32;
            unsigned u = 1 + x * 61 / 31, v = 1 + y * 61 / 31;
            uint16_t color;
            if (tile == 0) {
                color = castle_rooftop_floor[i];
            } else if (tile == 4) {
                color = 6342;
            } else if (tile == 5) {
                color = 4228;
            } else if (tile == CASTLE_ROOFTOP_LOWER_WALL) {
                unsigned slot = ((x >= 16) == (y >= 16)) ? 4 : 2;
                color = materials->texture[0][slot][(63 - (y % 16) * 4) * 64 + 63 - (x % 16) * 4];
            } else if (tile == CASTLE_ROOFTOP_BEVEL || tile == CASTLE_ROOFTOP_RETURN) {
                unsigned shade =
                    tile == CASTLE_ROOFTOP_BEVEL ? 4 + (x * 4 + y * 7) / 31 : 4 + x * 11 / 31;
                unsigned slot = tile == CASTLE_ROOFTOP_BEVEL ? 1 : 2;
                color = palette7->colors[KI_PROJECTED_PALETTE7_PREFIX_WORDS + slot * 128 + shade];
            } else {
                unsigned slot = tile == CASTLE_ROOFTOP_STONE     ? 4
                                : tile == CASTLE_ROOFTOP_TRIM    ? 0
                                : tile == CASTLE_ROOFTOP_MINARET ? 3
                                : tile == CASTLE_ROOFTOP_EDGE    ? 5
                                                                 : 2;
                color = materials->texture[0][slot][v * 64 + u];
            }
            tiles[tile][i] = rgba ? ki_projected_bgr_to_rgba(color) : color;
        }
    }
}

/* Draws Castle Rooftop: the visible mesh faces, then the floor and its edge stones. */
KI_ALWAYS_INLINE void castle_rooftop_draw(uint16_t *pixels, const KiLayeredCamera *camera,
                                          const DesertRooftopCamera *view,
                                          const KiProjectedMaterials *materials,
                                          const KiProjectedPalette7 *palette7, unsigned stage,
                                          unsigned tick, bool rgba, bool preattached,
                                          uint16_t (*tiles)[1024]) {
    ki_projected_rdp_begin_bgr(pixels, stage);
    attached = preattached;
    castle_rooftop_quad_texture = NULL;
    canvas_rgba = rgba;
    const CastleRoofDraw draw =
        preattached ? castle_roof_pick(camera, materials, palette7) : CASTLE_ROOF_LIVE;
    if (draw == CASTLE_ROOF_REPLAY) {
        unsigned edge_writes = 0;
        ki_projected_rdp_end(tick, &edge_writes);
        return;
    }
    geometry_textured();
    if (!rgba) {
        rdpq_set_other_modes_raw(SOM_TF0_RGB | SOM_TF1_RGB | SOM_RGBDITHER_NONE |
                                 SOM_ALPHADITHER_NONE | SOM_COVERAGE_DEST_ZAP);
    }
    for (unsigned i = 1; i < sizeof castle_rooftop_mesh / sizeof *castle_rooftop_mesh; ++i) {
        const float (*p)[3] = castle_rooftop_mesh[i].point;
        unsigned material = castle_rooftop_mesh[i].material;
        /* The fast mesh has inward-facing normals and draws without a depth buffer.
         * Cull hidden faces so a far side of a turret cannot cover the facade. */
        const float ax = p[1][0] - p[0][0], ay = p[1][1] - p[0][1], az = p[1][2] - p[0][2];
        const float bx = p[2][0] - p[0][0], by = p[2][1] - p[0][1], bz = p[2][2] - p[0][2];
        const float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
        if (nx * (view->x - p[0][0]) + ny * (view->y - p[0][1]) + nz * (view->z - p[0][2]) >= 0) {
            continue;
        }
        if (material == 25) {
            castle_rooftop_wall_quad(view, p, tiles);
        } else if (material == 26 || material == 27) {
            rooftop_quad(view, p,
                         tiles[material == 26 ? CASTLE_ROOFTOP_STONE : CASTLE_ROOFTOP_MINARET],
                         31.99f, 64, 0, true, false);
        } else if (material == 8456) {
            desert_rooftop_quad(
                view, p, tiles[p[0][1] >= 13.6f ? CASTLE_ROOFTOP_BEVEL : CASTLE_ROOFTOP_RETURN]);
        } else {
            desert_rooftop_quad(view, p, tiles[5]);
        }
    }
    if (view->y > 14.0f) {
        if (ki_castle_rooftop_floor_bilinear) {
            rdpq_mode_filter(FILTER_BILINEAR);
        }
        desert_rooftop_quad(view, castle_rooftop_mesh[0].point, tiles[0]);
        if (ki_castle_rooftop_floor_bilinear) {
            rdpq_mode_filter(FILTER_POINT);
        }
        // Ten original 0.4-unit stones per edge, repeated on one strip.
        static const float edge[4][4][3] = {
            {{-2, 14, -2.4f}, {2, 14, -2.4f}, {2, 14, -2}, {-2, 14, -2}},
            {{2.4f, 14, -2}, {2.4f, 14, 2}, {2, 14, 2}, {2, 14, -2}},
            {{2, 14, 2.4f}, {-2, 14, 2.4f}, {-2, 14, 2}, {2, 14, 2}},
            {{-2.4f, 14, 2}, {-2.4f, 14, -2}, {-2, 14, -2}, {-2, 14, 2}},
        };
        for (unsigned i = 0; i < 4; ++i) {
            rooftop_quad(view, edge[i], tiles[CASTLE_ROOFTOP_EDGE], 320, 0, 31.99f, true, false);
        }
    }
    if (preattached) {
        castle_roof_keep(draw);
    }
    unsigned edge_writes = 0;
    ki_projected_rdp_end(tick, &edge_writes);
}

/* Converts Chicago Rooftop's floor shades, wall, solid and grate tiles. */
KI_ALWAYS_INLINE void chicago_rooftop_load_tiles(RooftopTiles *rooftop_tiles,
                                                 const KiProjectedMaterials *materials,
                                                 const KiProjectedPalette7 *palette7, bool rgba) {
    uint16_t (*wall_tiles)[1024] = rooftop_tiles->chicago_rooftop.wall;
    const uint16_t *shade = palette7->colors + KI_PROJECTED_PALETTE7_PREFIX_WORDS +
                            CHICAGO_ROOFTOP_FLOOR_MATERIAL * 128;
    for (unsigned i = 0; i < CHICAGO_ROOFTOP_FLOOR_SHADES; ++i) {
        rooftop_tiles->chicago_rooftop.floor[i] =
            rgba ? ki_projected_bgr_to_rgba(shade[i]) : shade[i];
    }
    for (unsigned i = 0; i < CHICAGO_ROOFTOP_FLOOR_SHADES; ++i) {
        unsigned shade_index = 1 + (14 * i + 7) / 15;
        rooftop_tiles->chicago_rooftop.floor_repeat[i] =
            rooftop_tiles->chicago_rooftop.floor[shade_index];
    }
    data_cache_hit_writeback(rooftop_tiles->chicago_rooftop.floor,
                             sizeof rooftop_tiles->chicago_rooftop.floor);
    data_cache_hit_writeback(rooftop_tiles->chicago_rooftop.floor_repeat,
                             sizeof rooftop_tiles->chicago_rooftop.floor_repeat);
    for (unsigned tile = 0; tile < CHICAGO_ROOFTOP_WALL_SOLID - 4; ++tile) {
        for (unsigned i = 0; i < 1024; ++i) {
            wall_tiles[tile][i] =
                rgba ? ki_projected_bgr_to_rgba(chicago_rooftop_wall_tiles[tile][i])
                     : chicago_rooftop_wall_tiles[tile][i];
        }
    }
    data_cache_hit_writeback(wall_tiles, sizeof rooftop_tiles->chicago_rooftop.wall);
    /* A small tile suffices for the uniform wall material. */
    uint16_t solid = chicago_rooftop_wall_tiles[CHICAGO_ROOFTOP_WALL_SOLID - 4][0];
    if (rgba) {
        solid = ki_projected_bgr_to_rgba(solid);
    }
    for (unsigned i = 0; i < CHICAGO_ROOFTOP_WALL_SOLID_SIZE * CHICAGO_ROOFTOP_WALL_SOLID_SIZE;
         ++i) {
        rooftop_tiles->chicago_rooftop.solid[i] = solid;
    }
    data_cache_hit_writeback(rooftop_tiles->chicago_rooftop.solid,
                             sizeof rooftop_tiles->chicago_rooftop.solid);
    /* Every grate quadrant uses the same inset of original material 4. */
    const uint16_t *source = materials->texture[0][CHICAGO_ROOFTOP_GRATE_MATERIAL];
    for (unsigned y = 0; y < KI_DESERT_ROOFTOP_MATERIAL_SIZE; ++y) {
        for (unsigned x = 0; x < KI_DESERT_ROOFTOP_MATERIAL_SIZE; ++x) {
            unsigned u = 1 + x * 61 / (KI_DESERT_ROOFTOP_MATERIAL_SIZE - 1);
            unsigned v = 1 + y * 61 / (KI_DESERT_ROOFTOP_MATERIAL_SIZE - 1);
            uint16_t color = source[v * 64 + u];
            rooftop_tiles->chicago_rooftop.grate[y * KI_DESERT_ROOFTOP_MATERIAL_SIZE + x] =
                rgba ? ki_projected_bgr_to_rgba(color) : color;
        }
    }
    data_cache_hit_writeback(rooftop_tiles->chicago_rooftop.grate,
                             sizeof rooftop_tiles->chicago_rooftop.grate);
}

/* Lists the Chicago Rooftop faces that face the camera and are not hidden
 * under the roof. Returns their count. */
KI_ALWAYS_INLINE unsigned chicago_rooftop_visible(const DesertRooftopCamera *view,
                                                  unsigned *visible) {
    unsigned count = 0;
    for (unsigned i = 0; i < sizeof chicago_rooftop_mesh / sizeof *chicago_rooftop_mesh; ++i) {
        const float (*p)[3] = chicago_rooftop_mesh[i].point;
        unsigned material = chicago_rooftop_mesh[i].tile;
        float x = p[1][0] - p[0][0], z = p[1][2] - p[0][2];
        float y = p[2][1] - p[0][1];
        float ny = z * (p[2][0] - p[0][0]) - x * (p[2][2] - p[0][2]);
        if (p[0][1] == p[2][1]) {
            if (view->y <= p[0][1]) {
                continue;
            }
        } else if (material != CHICAGO_ROOFTOP_WALL_PULSE && -z * y * (view->x - p[0][0]) +
                                                                     ny * (view->y - p[0][1]) +
                                                                     x * y * (view->z - p[0][2]) >=
                                                                 0) {
            continue;
        }
        /* A face fully behind the opaque floor needs no texture upload or
         * triangle setup. The four ray/floor intersections bound its convex
         * projected footprint; crossing or coplanar faces remain admitted. */
        bool covered = view->y > 14.4f;
        for (unsigned j = 0; covered && j < 4; ++j) {
            if (p[j][1] >= 14.4f) {
                covered = false;
                break;
            }
            float t = (view->y - 14.4f) / (view->y - p[j][1]);
            float hit_x = view->x + (p[j][0] - view->x) * t;
            float hit_z = view->z + (p[j][2] - view->z) * t;
            covered = hit_x > -2.159f && hit_x < 2.159f && hit_z > -2.159f && hit_z < 2.159f;
        }
        if (!covered) {
            visible[count++] = i;
        }
    }
    return count;
}

/* Draws the roof: the floor, then the four grates. */
KI_ALWAYS_INLINE void chicago_rooftop_draw_roof(const DesertRooftopCamera *view,
                                                RooftopTiles *rooftop_tiles, bool rgba) {
    if (rgba) {
        chicago_rooftop_draw_floor_repeat(view, rooftop_tiles->chicago_rooftop.floor_repeat);
    } else {
        chicago_rooftop_draw_floor(view, rooftop_tiles->chicago_rooftop.floor);
    }
    /* The filter interpolates RGBA5551 channels, so the BGR graph
     * fallback retains point sampling. */
    const bool smooth = rgba && ki_chicago_rooftop_grate_bilinear;
    if (smooth) {
        rdpq_mode_filter(FILTER_BILINEAR);
    }
    /* The recovered 2x2 grate repeats mirror in both axes, including the
     * quadrant joins. Map one quad per grate so they share one TMEM load. */
    const rdpq_texparms_t grate_wrap = {
        .s = {.repeats = 2, .mirror = true},
        .t = {.repeats = 2, .mirror = true},
    };
    static const float grate[4][4][3] = {
        {{-1.728f, 14.4f, -1.728f},
         {-0.864f, 14.4f, -1.728f},
         {-0.864f, 14.4f, -0.864f},
         {-1.728f, 14.4f, -0.864f}},
        {{0.864f, 14.4f, -1.728f},
         {1.728f, 14.4f, -1.728f},
         {1.728f, 14.4f, -0.864f},
         {0.864f, 14.4f, -0.864f}},
        {{-1.728f, 14.4f, 0.864f},
         {-0.864f, 14.4f, 0.864f},
         {-0.864f, 14.4f, 1.728f},
         {-1.728f, 14.4f, 1.728f}},
        {{0.864f, 14.4f, 0.864f},
         {1.728f, 14.4f, 0.864f},
         {1.728f, 14.4f, 1.728f},
         {0.864f, 14.4f, 1.728f}},
    };
    const float span = 2 * KI_DESERT_ROOFTOP_MATERIAL_SIZE;
    for (unsigned i = 0; i < sizeof grate / sizeof *grate; ++i) {
        rooftop_textured_quad(view, grate[i], rooftop_tiles->chicago_rooftop.grate,
                              KI_DESERT_ROOFTOP_MATERIAL_SIZE, KI_DESERT_ROOFTOP_MATERIAL_SIZE, 0,
                              span, 0, span, &grate_wrap);
    }
    if (smooth) {
        rdpq_mode_filter(FILTER_POINT);
    }
}

static void rooftop_rdp_draw(uint16_t *pixels, const KiLayeredCamera *camera,
                             const KiProjectedMaterials *materials,
                             const KiProjectedPalette7 *palette7, unsigned stage, unsigned tick,
                             bool rgba, bool preattached) {
    const bool supported = stage == KI1_STAGE_CASTLE_ROOFTOP || stage == KI1_STAGE_CHICAGO_ROOFTOP;
    assert(supported);
    if (stage != KI1_STAGE_CASTLE_ROOFTOP && castle_roof.valid) {
        ki_castle_rooftop_release_roof_block();
    }

    static _Alignas(16) RooftopTiles rooftop_tiles;

    static int format = -1;
    static unsigned loaded_stage;
    static unsigned phase = ~0u;
    if (stage == KI1_STAGE_CASTLE_ROOFTOP) {
        uint16_t (*tiles)[1024] = rooftop_tiles.castle_rooftop;
        DesertRooftopCamera view = desert_rooftop_camera(camera);
        if (format != rgba || loaded_stage != stage) {
            ki_castle_rooftop_release_roof_block();
            castle_rooftop_load_tiles(tiles, materials, palette7, rgba);
            data_cache_hit_writeback(tiles, sizeof rooftop_tiles.castle_rooftop);
            format = rgba;
            loaded_stage = stage;
        }
        castle_rooftop_draw(pixels, camera, &view, materials, palette7, stage, tick, rgba,
                            preattached, tiles);
        return;
    }
    uint16_t (*wall_tiles)[1024] = rooftop_tiles.chicago_rooftop.wall;
    if (format != rgba || loaded_stage != stage) {
        chicago_rooftop_load_tiles(&rooftop_tiles, materials, palette7, rgba);
        format = rgba;
        loaded_stage = stage;
        phase = ~0u;
    }
    if (phase != ki_chicago_rooftop_light_phase) {
        uint16_t palette[32];
        if (!ki_projected_palette20(palette, ki_chicago_rooftop_light_phase)) {
            ki_n64_fatal("Cannot build Moonlit lightning palette");
        }
        /* Every row of the animated strip is the same horizontal ramp. */
        for (unsigned i = 0; i < 32; ++i) {
            rooftop_tiles.chicago_rooftop.pulse[i] =
                rgba ? ki_projected_bgr_to_rgba(palette[i]) : palette[i];
        }
        data_cache_hit_writeback(rooftop_tiles.chicago_rooftop.pulse,
                                 sizeof rooftop_tiles.chicago_rooftop.pulse);
        phase = ki_chicago_rooftop_light_phase;
    }
    DesertRooftopCamera view = desert_rooftop_camera(camera);
    ki_projected_rdp_begin_bgr(pixels, stage);
    castle_rooftop_quad_texture = NULL;
    canvas_rgba = rgba;
    geometry_textured();
    if (!rgba) {
        rdpq_set_other_modes_raw(SOM_TF0_RGB | SOM_TF1_RGB | SOM_RGBDITHER_NONE |
                                 SOM_ALPHADITHER_NONE | SOM_COVERAGE_DEST_ZAP);
    }
    unsigned visible[sizeof chicago_rooftop_mesh / sizeof *chicago_rooftop_mesh];
    unsigned count = chicago_rooftop_visible(&view, visible);
    /* Walls and bevels meet at shared edges. Batch their materials; retain
     * the overlaid pulse strips after those surfaces, then the opaque roof. */
    for (unsigned material = 4; material <= CHICAGO_ROOFTOP_WALL_PULSE; ++material) {
        for (unsigned j = 0; j < count; ++j) {
            const KiChicagoRooftopQuad *q = &chicago_rooftop_mesh[visible[j]];
            if (q->tile != material) {
                continue;
            }
            if (material == CHICAGO_ROOFTOP_WALL_SOLID) {
                const float last = CHICAGO_ROOFTOP_WALL_SOLID_SIZE - 0.01f;
                rooftop_textured_quad(&view, q->point, rooftop_tiles.chicago_rooftop.solid,
                                      CHICAGO_ROOFTOP_WALL_SOLID_SIZE,
                                      CHICAGO_ROOFTOP_WALL_SOLID_SIZE, 0, last, 0, last, NULL);
            } else if (material == CHICAGO_ROOFTOP_WALL_PULSE) {
                rooftop_textured_quad(&view, q->point, rooftop_tiles.chicago_rooftop.pulse, 32, 1,
                                      0, 31.99f, 0, 0, NULL);
            } else {
                desert_rooftop_quad(&view, q->point, wall_tiles[material - 4]);
            }
        }
    }
    if (view.y > 14.4f) {
        chicago_rooftop_draw_roof(&view, &rooftop_tiles, rgba);
    }
    unsigned edge_writes = 0;
    ki_projected_rdp_end(tick, &edge_writes);
}

void ki_rooftop_rdp_draw(uint16_t *pixels, const KiLayeredCamera *camera,
                         const KiProjectedMaterials *materials, const KiProjectedPalette7 *palette7,
                         unsigned stage, unsigned tick, bool rgba) {
    rooftop_rdp_draw(pixels, camera, materials, palette7, stage, tick, rgba, false);
}

void ki_castle_rooftop_rdp_draw_attached(uint16_t *pixels, const KiLayeredCamera *camera,
                                         const KiProjectedMaterials *materials,
                                         const KiProjectedPalette7 *palette7, unsigned tick) {
    const surface_t *surface = rdpq_get_attached();
    assert(surface && surface->buffer == pixels && surface->width == 320 &&
           surface->height == 240 && surface->stride == 640);
    rooftop_rdp_draw(pixels, camera, materials, palette7, 6, tick, true, true);
}

bool ki_projected_rdp_triangle(uint16_t *pixels, const uint16_t *palette, unsigned colors,
                               int first, unsigned slot, const KiShadedVertex vertices[3]) {
    enum { shade_bias = 16 };

    if (!canvas || pixels != canvas) {
        return false;
    }
    if (ki_raster_clip(vertices[0]) & ki_raster_clip(vertices[1]) & ki_raster_clip(vertices[2])) {
        return true;
    }
    if (vertices[0].y == vertices[1].y && vertices[0].y == vertices[2].y) {
        return true; // The arcade shaded path emits nothing for all-horizontal triangles.
    }
    if (slot >= PALETTE_SLOTS || colors != KI_PROJECTED_PALETTE7_WORDS ||
        first != -(KI_PROJECTED_PALETTE7_PREFIX_WORDS + PALETTE_WINDOW * (int)slot)) {
        ++fallbacks;
        return false;
    }

    float v[3][5];
    for (unsigned i = 0; i < 3; ++i) {
        const KiShadedVertex p = vertices[i];
        if (p.x < -1024 || p.x > 1023 || p.y < -1024 || p.y > 1023 || p.shade < -shade_bias ||
            p.shade >= PALETTE_WINDOW - shade_bias) {
            ++fallbacks;
            return false;
        }
        // Keep the arcade palette index as an affine texture coordinate.
        v[i][0] = p.x;
        v[i][1] = p.y;
        v[i][2] = p.shade + shade_bias;
        v[i][3] = 0;
        v[i][4] = 1;
    }
    int dx1 = vertices[1].x - vertices[0].x, dy1 = vertices[1].y - vertices[0].y;
    int dx2 = vertices[2].x - vertices[0].x, dy2 = vertices[2].y - vertices[0].y;
    if (dx1 * dy2 == dx2 * dy1) {
        ++fallbacks;
        return false;
    }

    if (!(prepared & (1u << slot))) {
        ++texture_generation;
        const uint16_t *window = palette - first - shade_bias;
        for (unsigned i = 0; i < PALETTE_WINDOW; ++i) {
            unsigned word = window[i];
            if (canvas_rgba) {
                word = ki_projected_bgr_to_rgba(word);
            }
            // The same texture encoding works for raw BGR and visible RGBA words.
            textures[slot][i] = (((word >> 11) & 31) << 27) | (((word >> 6) & 31) << 19) |
                                (((word >> 1) & 31) << 11) | ((word & 1) ? 192 : 64);
        }
        data_cache_hit_writeback(textures[slot], sizeof(textures[slot]));
        prepared |= 1u << slot;
    }
    geometry_textured();
    if (slot != loaded_slot) {
        surface_t image = surface_make_linear(textures[slot], FMT_RGBA32, PALETTE_WINDOW, 1);
        rdpq_tex_upload(TILE0, &image, NULL);
        loaded_slot = slot;
    }
    rdpq_triangle(&TRIFMT_TEX, v[0], v[1], v[2]);
    ++triangles;
    return true;
}

/* Same fence and CPU audio window as the existing direct rooftops. */
void ki_chicago_rooftop_rdp_end_with_audio(void) {
    rdpq_detach();
    rspq_flush();
    if (desert_rooftop_after_submit) {
        desert_rooftop_after_submit();
    }
    rspq_wait();
}
