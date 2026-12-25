#include <math.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <libdragon.h>
#include <t3d/t3d.h>
#include <t3d/t3dmath.h>
#include "ultra64hd_logo3d.h"
#include "ultra64hd_logo3d_data.h"

/* The scratched plate and the brushed faces sit under the 3D bevels.
 * Reflections run across the bevels, then a laser traces the sign and
 * illuminates two layers of smoke. Motion is a function of the picture
 * alone so the opening can skip or repeat pictures. */

static bool ready;
static surface_t depth;
static T3DViewport viewport;
static T3DMat4FP *matrix;
static rspq_block_t *badge_block, *sign_block, *smoke_block;

static uint8_t clamp8(float v) {
    return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v;
}

/* Stroke path on the front of the sign, in model units.
 * Cut the type left to right, then close the rim at the top right. */
typedef struct {
    int8_t x, y;
} CutPoint;

static const CutPoint cut_path[] = {
    {-81, 53}, {-81, 57}, {-81, 61}, {-81, 66}, {-81, 70}, {-81, 74}, {-78, 71},  {-75, 67},
    {-72, 63}, {-69, 59}, {-66, 55}, {-64, 52}, {-64, 57}, {-64, 62}, {-64, 67},  {-64, 71},
    {-64, 75},                                                                               /* N */
    {-52, 73}, {-52, 68}, {-52, 62}, {-52, 56}, {-52, 51},                                   /* i */
    {-41, 51}, {-41, 58}, {-41, 65}, {-35, 66}, {-30, 65}, {-27, 61}, {-27, 56},  {-27, 51}, /* n */
    {-22, 68}, {-16, 68}, {-10, 68}, {-17, 72}, {-17, 67}, {-17, 62}, {-17, 56},  {-17, 51}, /* t */
    {-6, 60},  {0, 60},   {7, 60},   {4, 66},   {-2, 67},  {-6, 63},  {-6, 57},   {-4, 53},
    {1, 52},   {7, 56},                                                                     /* e */
    {16, 51},  {16, 58},  {16, 65},  {23, 66},  {28, 65},  {30, 61},  {30, 56},   {30, 51}, /* n */
    {39, 57},  {41, 64},  {47, 66},  {52, 69},  {52, 75},  {52, 67},  {52, 59},   {52, 51},
    {42, 52}, /* d */
    {62, 58},  {64, 65},  {71, 66},  {75, 61},  {74, 54},  {67, 52},  {63, 54},   {62, 58},
    {80, 72}, /* o and mark */
    {72, 86},  {86, 81},  {95, 69},  {93, 54},  {82, 42},  {63, 40},  {41, 40},   {19, 40},
    {-3, 40},  {-25, 40}, {-47, 40}, {-69, 40}, {-86, 42}, {-98, 52}, {-101, 66}, {-94, 80},
    {-78, 86}, {-53, 86}, {-28, 86}, {-3, 86},  {22, 86},  {47, 86},  {72, 86},
};

enum {
    SIGN_BOTTOM = 37, /* lowest point of the rim, in model units */
    CUT_END = 156,    /* start on picture zero and close the rim at 5.2 seconds */
    CUT_POINTS = sizeof cut_path / sizeof *cut_path,
    CUT_STEPS = 2, /* subdivisions per segment in the byte-sized arrival map */
    CUT_W = 128,
    CUT_H = 32
};

static_assert((CUT_POINTS - 1) * CUT_STEPS <= 255);

/* Keep the beam, heat and steam on the same continuous path as the
 * shot pulls back. Positions between pictures are used for the steam. */
static float cut_time(float frame) {
    return frame * (CUT_POINTS - 1) / CUT_END;
}

typedef struct {
    float x, y;
} CutPosition;

static CutPosition cut_position(float frame) {
    const float time = cut_time(frame);
    const int i = (int)time;
    const CutPoint a = cut_path[i], b = cut_path[i < CUT_POINTS - 1 ? i + 1 : i];
    const float t = time - i;
    return (CutPosition){a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

/* Two model units per texel. Only the mesh supplies the silhouettes.
 * Store when the beam visits each texel so stepping back works too. */
static uint8_t arrival[CUT_H][CUT_W];
static uint8_t cut_map[CUT_H][CUT_W] __attribute__((aligned(16)));
static T3DVertPacked sign_verts[U64HD_SIGN_BATCHES][T3D_VERTEX_CACHE_SIZE / 2]
    __attribute__((aligned(16)));

/* Spread the distance search across the close-up while the sign is
 * offscreen. Finish immediately if playback seeks into the shot. */
static int cut_segments;

static void prepare_cut(bool visible) {
    if (!cut_segments) {
        /* Reuse the intensity buffer for squared distances during setup. */
        memset(cut_map, 255, sizeof cut_map);
        memset(arrival, (CUT_POINTS - 1) * CUT_STEPS, sizeof arrival);
    }
    const int end = visible ? CUT_POINTS - 1 : cut_segments + 4;
    for (; cut_segments < end && cut_segments < CUT_POINTS - 1; ++cut_segments) {
        const int k = cut_segments;
        CutPoint a = cut_path[k], b = cut_path[k + 1];
        /* Sample long runs along the rim more densely than the letters. */
        const int step = abs(a.x - b.x) > 16 || abs(a.y - b.y) > 16 ? 1 : 2;
        for (int j = 0; j <= 2 * CUT_STEPS; j += step) {
            int x = a.x + (b.x - a.x) * j / (2 * CUT_STEPS);
            int y = a.y + (b.y - a.y) * j / (2 * CUT_STEPS);
            const int u = 64 + x / 2, v = 47 - y / 2;
            for (int row = v - 4; row <= v + 4; ++row) {
                if ((unsigned)row >= CUT_H) {
                    continue;
                }
                for (int col = u - 4; col <= u + 4; ++col) {
                    if ((unsigned)col >= CUT_W) {
                        continue;
                    }
                    int dx = (col - 64) * 2 - x, dy = (47 - row) * 2 - y;
                    int d = dx * dx + dy * dy;
                    if (d < cut_map[row][col]) {
                        cut_map[row][col] = d;
                        arrival[row][col] = CUT_STEPS * k + j / 2;
                    }
                }
            }
        }
    }
}

/* S carries the animated studio lights. T is the signed distance from
 * the beam, updated as the laser and camera move. Both passes use the
 * same triangles so the reflection stays inside the beveled edges. */
static T3DVertPacked badge_verts[U64HD_BADGE_BATCHES][T3D_VERTEX_CACHE_SIZE / 2]
    __attribute__((aligned(16)));

static rspq_block_t *record(unsigned first, unsigned count) {
    rspq_block_begin();
    for (unsigned b = first; b < first + count; ++b) {
        const U64Batch *batch = &u64_batches[b];
        const bool sign = first == U64HD_SIGN_FIRST;
        T3DVertPacked *verts = sign ? sign_verts[b - first] : badge_verts[b];
        memcpy(verts, &u64_verts[batch->pair], ((batch->count + 1) / 2) * sizeof *verts);
        for (int i = 0; i < batch->count; ++i) {
            const int16_t *pos = t3d_vertbuffer_get_pos(verts, i);
            if (sign) {
                int16_t *uv = t3d_vertbuffer_get_uv(verts, i);
                uv[0] = 64 * 32 + pos[0] * 4;
                uv[1] = 47 * 32 - pos[1] * 4;
            } else {
                /* Dim the baked bevel colour while leaving the laser pass
                 * at full strength. Only the neon lights the upper rim. */
                uint32_t *packed = t3d_vertbuffer_get_color(verts, i);
                color_t base = color_from_packed32(*packed);
                base.r = base.r / 2;
                base.g = base.g / 2;
                base.b = base.b * 5 / 8;
                if (pos[1] > SIGN_BOTTOM * U64HD_SCALE) {
                    base.a = 0;
                }
                *packed = color_to_packed32(base);
            }
        }
        t3d_vert_load(verts, 0, batch->count);
        const uint8_t *tri = &u64_indices[batch->first_index];
        for (unsigned t = 0; t < batch->tri_count; ++t, tri += 3) {
            t3d_tri_draw(tri[0], tri[1], tri[2]);
        }
        t3d_tri_sync();
    }
    return rspq_block_end();
}

static void make_letters(void);
static void make_reflection(void);
static void make_pool(void);
static void make_smoke(void);
static rspq_block_t *record_smoke(void);

static void init(void) {
    t3d_init((T3DInitParams){});
    depth = surface_alloc(FMT_RGBA16, 320, 240);
    viewport = t3d_viewport_create();
    t3d_viewport_set_area(&viewport, 0, 0, 320, 240);
    matrix = malloc_uncached(sizeof *matrix);
    badge_block = record(0, U64HD_BADGE_BATCHES);
    data_cache_hit_writeback(badge_verts, sizeof badge_verts);
    make_smoke();
    make_letters();
    make_reflection();
    make_pool();
    cut_segments = 0;
    smoke_block = record_smoke();
    ready = true;
}

void ki_n64_ultra64hd_release(void) {
    if (!ready) {
        return;
    }
    rspq_wait();
    rspq_block_free(badge_block);
    if (sign_block) {
        rspq_block_free(sign_block);
        sign_block = NULL;
    }
    rspq_block_free(smoke_block);
    t3d_destroy();
    surface_free(&depth);
    free_uncached(matrix);
    ready = false;
}

/* Only the part of the wall on screen is loaded. */
static void draw_wall(const U64Pose *p) {
    const float scale = p->zoom * U64HD_WALL_STEP;
    const float left = 160 + p->zoom * (U64HD_WALL_X - p->x),
                top = 120 - p->zoom * (U64HD_WALL_Y - p->y);
    int s0 = (int)floorf(-left / scale) - 1, t0 = (int)floorf(-top / scale) - 1;
    int s1 = (int)ceilf((320 - left) / scale) + 2, t1 = (int)ceilf((240 - top) / scale) + 2;
    if (s0 < 0) {
        s0 = 0;
    }
    if (t0 < 0) {
        t0 = 0;
    }
    if (s1 > U64HD_WALL_W) {
        s1 = U64HD_WALL_W;
    }
    if (t1 > U64HD_WALL_H) {
        t1 = U64HD_WALL_H;
    }
    rdpq_set_mode_standard();
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
    /* Colour, then up to double gain: in a flash the metal burns out to white
     * and its dark scratches stay, rather than the whole wall lifting. */
    rdpq_mode_combiner(RDPQ_COMBINER2((TEX0, 0, PRIM, 0), (0, 0, 0, 1),
                                      (COMBINED, 0, ENV, COMBINED), (0, 0, 0, 1)));
    const float shadow = 1 - fmaxf(p->flash, p->lift);
    rdpq_set_prim_color(RGBA32(clamp8(p->prim[0] * (1 - 0.78f * shadow)),
                               clamp8(p->prim[1] * (1 - 0.63f * shadow)),
                               clamp8(p->prim[2] * (1 - 0.39f * shadow)), 255));
    rdpq_set_env_color(RGBA32(p->env[0], p->env[1], p->env[2], 255));
    surface_t wall =
        surface_make((void *)u64_wall, FMT_I8, U64HD_WALL_W, U64HD_WALL_H, U64HD_WALL_W);
    rdpq_tex_blit(&wall, left + s0 * scale, top + t0 * scale,
                  &(rdpq_blitparms_t){.s0 = s0,
                                      .t0 = t0,
                                      .width = s1 - s0,
                                      .height = t1 - t0,
                                      .scale_x = scale,
                                      .scale_y = scale,
                                      .filtering = true});
}

static void blend_mode(void) {
    rdpq_set_mode_standard();
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
    rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, PRIM), (TEX0, 0, PRIM, 0)));
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
}

static void draw_flare(float x, float y, float rx, float ry, color_t color) {
    rdpq_set_prim_color(color);
    surface_t flare =
        surface_make((void *)u64_flare, FMT_I8, U64HD_FLARE, U64HD_FLARE, U64HD_FLARE);
    rdpq_tex_blit(&flare, x - rx, y - ry,
                  &(rdpq_blitparms_t){.scale_x = rx * 2 / U64HD_FLARE,
                                      .scale_y = ry * 2 / U64HD_FLARE,
                                      .filtering = true});
}

/* Screen-space line through the contact and the source below the shot. */
static float beam_slope(float x, float y) {
    return (314 - x) / (316 - y);
}

/* Draw a tapered beam from below the camera. The red light scatters
 * through the smoke, with a much narrower core at the work surface. */
static void beam(float x, float y, float width, float g, float b, float alpha) {
    const float source = x + beam_slope(x, y) * (240 - y);
    const float a[] = {x - width, y, 1, g, b, alpha};
    const float c[] = {x + width, y, 1, g, b, alpha};
    const float d[] = {source + width * 1.4f, 240, 1, 0.11f, 0.015f, alpha * 0.52f};
    const float e[] = {source - width * 1.4f, 240, 1, 0.11f, 0.015f, alpha * 0.52f};
    rdpq_triangle(&TRIFMT_SHADE, a, c, d);
    rdpq_triangle(&TRIFMT_SHADE, a, d, e);
}

static float sign_scale(const U64Pose *p) {
    return p->zoom * U64HD_DISTANCE / (U64HD_DISTANCE - p->zoom * 17 / U64HD_SCALE);
}

/* A few short streaks of cooling metal fly from the previous contact
 * points. Reconstruct their positions from the stroke for single stepping. */
static void draw_cut(const U64Pose *p, int frame) {
    const float x = p->spark_x, y = p->spark_y;
    blend_mode();
    rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
    const float scale = fmaxf(1, sqrtf(p->zoom / 1.5f));
    beam(x, y, 7 * scale, 0.05f, 0, 0.15f);
    beam(x, y, 2.8f * scale, 0.15f, 0, 0.42f);
    beam(x, y, 1.04f * scale, 0.98f, 0.72f, 1);
    const float z = sign_scale(p);
    for (int age = 0; age < 4 && age <= frame; ++age) {
        const int born = frame - age;
        const CutPosition origin = cut_position(born);
        const float t = age + 0.65f;
        for (int i = age * 3; i < age * 3 + 3; ++i) {
            const float vx = ((born * 13 + i * 7) % 19) - 9;
            const float vy = ((born * 7 + i * 11) % 15) - 8;
            const float sx = 160 + z * (origin.x - p->x) + vx * t;
            const float sy = 120 - z * (origin.y - p->y) + vy * t + 0.9f * t * t;
            const float a = 1 - age * 0.24f;
            const float head[] = {sx, sy, 1, 0.85f, 0.25f, a};
            const float edge[] = {sx + 1.3f, sy + 0.6f, 1, 0.7f, 0.1f, a};
            const float tail[] = {sx - vx * 0.85f, sy - (vy + 1.8f * t) * 0.85f, 1, 0.16f, 0, 0};
            rdpq_triangle(&TRIFMT_SHADE, head, edge, tail);
        }
    }
    blend_mode();
    draw_flare(x, y, 48 * scale, 38 * scale, RGBA32(255, 62, 4, 129));
    draw_flare(x, y, 23 * scale, 20 * scale, RGBA32(255, 137, 12, 233));
    draw_flare(x, y, 9 * scale, 9 * scale, RGBA32(255, 239, 135, 255));
    draw_flare(x, y, 5 * scale, 5 * scale, RGBA32(255, 255, 245, 255));
}

/* Distance falloff with a soft edge and finite reach. */
static float falloff(float x) {
    const float v = 1 - x * x;
    return v > 0 ? v * v : 0;
}

/* The mesh has bevels but no front faces. Scan the top edges once to
 * make a 4-bit brushed reflection, including the holes in the R and A.
 * One texel per model unit fits the whole word in a single TMEM load. */
enum { WORD_W = 192, WORD_H = 40, WORD_TOP = 28, WORD_Z = 16 };

static uint8_t letters[WORD_H][WORD_W / 2] __attribute__((aligned(16)));

/* Mark each crossing at the row's centre. A shared endpoint belongs to
 * only one edge, and a pair of crossings in the same pixel cancels. */
static void mark_edge(const int16_t *top, const int16_t *bottom) {
    const int step = (int)U64HD_SCALE;
    for (int j = 0; j < WORD_H; ++j) {
        const int y = -step * (WORD_TOP + j) - step / 2;
        if (y <= top[1] && y > bottom[1]) {
            const int x = top[0] + (y - top[1]) * (bottom[0] - top[0]) / (bottom[1] - top[1]);
            const int i = (x + step * (WORD_W / 2) + step / 2) / step;
            if ((unsigned)i < WORD_W) {
                letters[j][i / 2] ^= i & 1 ? 1 : 16;
            }
        }
    }
}

static void make_letters(void) {
    memset(letters, 0, sizeof letters);
    for (unsigned b = 0; b < U64HD_BADGE_BATCHES; ++b) {
        const U64Batch *batch = &u64_batches[b];
        const T3DVertPacked *verts = &u64_verts[batch->pair];
        const uint8_t *tri = &u64_indices[batch->first_index];
        for (unsigned t = 0; t < batch->tri_count; ++t, tri += 3) {
            const int16_t *a = NULL;
            for (int k = 0; k < 3; ++k) {
                const T3DVertPacked *pair = &verts[tri[k] / 2];
                const int16_t *v = (tri[k] & 1) ? pair->posB : pair->posA;
                if (v[2] != WORD_Z) {
                    continue;
                }
                if (a) {
                    if (a[1] > v[1]) {
                        mark_edge(a, v);
                    } else {
                        mark_edge(v, a);
                    }
                    break;
                }
                a = v;
            }
        }
    }
    for (int j = 0; j < WORD_H; ++j) {
        const int gloss = 4 + (int)(10 * falloff((j - 10) / 12.0f) + 6 * falloff((j - 35) / 11.0f));
        int inside = 0;
        for (int i = 0; i < WORD_W / 2; ++i) {
            const unsigned edges = letters[j][i];
            inside ^= edges >> 4;
            letters[j][i] = inside * gloss * 16;
            inside ^= edges & 1;
            letters[j][i] |= inside * gloss;
        }
    }
    data_cache_hit_writeback(letters, sizeof letters);
}

/* Reflect the beam slightly to the left of its core, toward the camera.
 * The brushed faces use their gloss texture as a mask for the light. */
typedef struct {
    float slope, origin, width;
} Reflection;

static Reflection reflection(const U64Pose *p) {
    const float slope = beam_slope(p->spark_x, p->spark_y);
    const float width = sqrtf((1 + slope * slope) * p->zoom);
    return (Reflection){slope, p->spark_x - slope * p->spark_y - 5 * width, width};
}

/* In beam coordinates S crosses the beam and T runs from the cut
 * toward the source. Keep the pool of light round behind the tip. */
enum { POOL_W = 64, POOL_H = 32, POOL_TIP = 6 };

static uint8_t pool[POOL_H][POOL_W][2] __attribute__((aligned(16)));

static_assert(sizeof pool <= 4096);

static void make_pool(void) {
    float strength[POOL_H];
    for (int j = 0; j < POOL_H; ++j) {
        const float along = j - POOL_TIP;
        strength[j] = along < 0 ? falloff(along / POOL_TIP) : 1 - 0.017f * along;
    }
    for (int i = 0; i < POOL_W; ++i) {
        const float d = i - (POOL_W - 1) * 0.5f;
        const float core = falloff(d / 8);
        const float spill = falloff(d / 31);
        const uint8_t heat = clamp8(160 * core + 95 * spill);
        const float alpha = 99 * core + 119 * spill;
        for (int j = 0; j < POOL_H; ++j) {
            pool[j][i][0] = heat;
            pool[j][i][1] = clamp8(strength[j] * alpha);
        }
    }
    data_cache_hit_writeback(pool, sizeof pool);
}

/* Cover the plate up to its chamfered rim. The raised metal, neon
 * and smoke are drawn afterwards with their own lighting. */
static void light_plate(const U64Pose *p, const Reflection *r) {
    static const struct {
        float y, left, right;
    } rows[] = {{95.25f, -88.5f, 89},
                {74.75f, -108.75f, 108.75f},
                {-75, -108.75f, 108.75f},
                {-95.5f, -88.75f, 89}};

    const float z = p->zoom * U64HD_DISTANCE / (U64HD_DISTANCE - p->zoom * 8 / U64HD_SCALE);
    const float across = 1 / (2 * r->width);
    const float along = 1 / (10 * r->width);
    blend_mode();
    rdpq_mode_combiner(RDPQ_COMBINER1((PRIM, ENV, TEX0, ENV), (0, 0, 0, TEX0)));
    rdpq_set_prim_color(RGBA32(255, 137, 33, 255));
    rdpq_set_env_color(RGBA32(234, 29, 3, 255));
    surface_t tex = surface_make_linear(pool, FMT_IA16, POOL_W, POOL_H);
    rdpq_tex_upload(TILE0, &tex, NULL);

    enum { ROWS = sizeof rows / sizeof *rows };

    float v[ROWS][2][5];
    for (int i = 0; i < ROWS; ++i) {
        const float y = 120 - z * (rows[i].y - p->y);
        for (int j = 0; j < 2; ++j) {
            const float edge = j ? rows[i].right : rows[i].left;
            /* Keep the close-up within RDP range. Leave the corner
             * slopes intact until both ends are outside the shot. */
            const float x = fminf(512, fmaxf(-512, 160 + z * (edge - p->x)));
            const float dx = x - p->spark_x, dy = y - p->spark_y;
            const float s = POOL_W * 0.5f + (dx - dy * r->slope) * across;
            const float t = POOL_TIP + 0.5f + (dy + dx * r->slope) * along;
            const float vertex[] = {x, y, s, t, 1};
            memcpy(v[i][j], vertex, sizeof vertex);
        }
        if (i && y > 0 && v[i - 1][0][1] < 240) {
            rdpq_triangle(&TRIFMT_TEX, v[i - 1][0], v[i - 1][1], v[i][1]);
            rdpq_triangle(&TRIFMT_TEX, v[i - 1][0], v[i][1], v[i][0]);
        }
    }
}

static void reflect_letters(const Reflection *r, float left, float top, float z) {
    static const struct {
        float offset, green, blue, alpha;
    } bands[] = {{-43, 0.08f, 0, 0}, {-18, 0.22f, 0.02f, 0.9f}, {-5, 0.54f, 0.09f, 1},
                 {0, 1, 0.83f, 1},   {6, 0.63f, 0.15f, 1},      {24, 0.13f, 0, 0}};

    rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, SHADE), (TEX0, 0, SHADE, 0)));
    float v[sizeof bands / sizeof *bands][2][9];
    for (unsigned i = 0; i < sizeof bands / sizeof *bands; ++i) {
        for (int j = 0; j < 2; ++j) {
            const float y = top + j * WORD_H * z;
            const float x = r->origin + y * r->slope + bands[i].offset * r->width;
            const float vertex[] = {
                x,          y, 1, bands[i].green, bands[i].blue, bands[i].alpha, (x - left) / z,
                j * WORD_H, 1};
            memcpy(v[i][j], vertex, sizeof vertex);
        }
        if (i) {
            float (*a)[9] = v[i - 1], (*b)[9] = v[i];
            rdpq_triangle(&TRIFMT_SHADE_TEX, a[0], b[0], b[1]);
            rdpq_triangle(&TRIFMT_SHADE_TEX, a[0], b[1], a[1]);
        }
    }
}

static void draw_letters(const U64Pose *p, const Reflection *r) {
    const float z = p->zoom * U64HD_DISTANCE / (U64HD_DISTANCE - p->zoom * WORD_Z / U64HD_SCALE);
    const float top = 120 + z * (WORD_TOP + p->y);
    if (top >= 240 || p->flash >= 0.99f) {
        return;
    }
    blend_mode();
    rdpq_mode_combiner(RDPQ_COMBINER1((PRIM, ENV, TEX0, ENV), (TEX0, 0, PRIM, 0)));
    rdpq_set_prim_color(RGBA32(143, 131, 114, clamp8((165 + 32 * p->pulse) * (1 - p->flash))));
    rdpq_set_env_color(RGBA32(27, 49, 92, 255));
    surface_t word = surface_make_linear(letters, FMT_I4, WORD_W, WORD_H);
    rdpq_tex_upload(TILE0, &word, NULL);
    const float left = 160 - z * (WORD_W / 2 + p->x);
    rdpq_texture_rectangle_scaled(TILE0, left, top, left + z * WORD_W, top + z * WORD_H, 0, 0,
                                  WORD_W, WORD_H);
    if (r) {
        reflect_letters(r, left, top, z);
    }
}

/* Two moving reflections on the bevels. Their shared diagonal coordinate
 * runs along the metal from bottom left to top right. The intensity and
 * alpha channels carry the hot and cool lights independently. */
static uint8_t strip[U64HD_SHEEN_W][2] __attribute__((aligned(16)));

static void reflect_lights(const U64Pose *p, unsigned picture, float lamp) {
    const float hot = 35 + 17 * sinf(picture * 0.052f - 1.4f);
    const float cold = 64 + 16 * lamp;
    const float spark = 54 + 0.334f * (p->spark_x - 160 + 0.45f * (120 - p->spark_y)) / p->zoom;
    const float visible = 1 - p->flash;
    /* The two pools of light behind the badge catch its lower bevels
     * as the camera pulls out. Match their relative intensities. */
    const float left = (36 + 24 * lamp) / p->zoom;
    const float right = (33 - 23 * lamp) / p->zoom;
    for (int i = 0; i < U64HD_SHEEN_W; ++i) {
        const float warm = 7 + 24 * falloff((i - hot) / 16) + 32 * falloff((i - hot) / 5) +
                           195 * p->spark * falloff((i - spark) / 12);
        const float cool = 7 * falloff((i - 70) / 38.0f) + 40 * falloff((i - cold) / 14) +
                           45 * falloff((i - cold) / 4) + left * falloff((i - 14) / 18.0f) +
                           right * falloff((i - 78) / 16.0f);
        strip[i][0] = clamp8(visible * warm);
        strip[i][1] = clamp8(visible * cool);
    }
    data_cache_hit_writeback(strip, sizeof strip);
}

/* Project the beam onto the polished edges in model space. The Z term
 * accounts for perspective without dividing by depth at every vertex. */
static void project_beam(const U64Pose *p, const Reflection *r) {
    const float center = 160 - 120 * r->slope - r->origin;
    const float scale = 32 * p->zoom / (r->width * U64HD_SCALE);
    const float offset = 32 * (32 + (center + p->zoom * (r->slope * p->y - p->x)) / r->width);
    const float dz = center / U64HD_DISTANCE;
    for (int b = 0; b < U64HD_BADGE_BATCHES; ++b) {
        T3DVertPacked *verts = badge_verts[b];
        for (int i = 0; i < u64_batches[b].count; ++i) {
            const int16_t *pos = t3d_vertbuffer_get_pos(verts, i);
            int16_t *uv = t3d_vertbuffer_get_uv(verts, i);
            uv[1] = offset + scale * (pos[0] + r->slope * pos[1] - dz * pos[2]);
        }
    }
    data_cache_hit_writeback(badge_verts, sizeof badge_verts);
}

/* TMEM rows are eight bytes wide. Repeat each sample across the row
 * so the S coordinate can keep indexing the studio lights. */
static uint8_t edge_light[64][4][2] __attribute__((aligned(16)));

static void make_reflection(void) {
    for (int i = 0; i < 64; ++i) {
        const float d = i - 32;
        const float core = falloff(d / 8);
        const float glow = falloff(d / 31);
        for (int j = 0; j < 4; ++j) {
            edge_light[i][j][0] = clamp8(216 * core + 39 * glow);
            edge_light[i][j][1] = clamp8(107 * core + 168 * glow);
        }
    }
    data_cache_hit_writeback(edge_light, sizeof edge_light);
}

static void reflect_edges(void) {
    rdpq_sync_pipe();
    blend_mode();
    rdpq_mode_persp(true);
    rdpq_mode_combiner(RDPQ_COMBINER1((PRIM, ENV, TEX0, ENV), (TEX0, 0, SHADE, 0)));
    rdpq_set_prim_color(RGBA32(255, 247, 183, 255));
    rdpq_set_env_color(RGBA32(255, 55, 9, 255));
    surface_t tex = surface_make_linear(edge_light, FMT_IA16, 4, 64);
    rdpq_tex_upload(TILE0, &tex, NULL);
    t3d_state_set_drawflags(T3D_FLAG_SHADED | T3D_FLAG_TEXTURED);
    rspq_block_run(badge_block);
}

static unsigned density(unsigned x, unsigned y) {
    return u64_smoke[(y % U64HD_SMOKE) * U64HD_SMOKE + x % U64HD_SMOKE];
}

/* Fold finer copies of the smoke back into itself. This tile fits in
 * TMEM and only needs generating once, even when scrubbing backwards. */
static uint8_t vapor[U64HD_SMOKE][U64HD_SMOKE] __attribute__((aligned(16)));
static uint8_t steam[U64HD_SMOKE][U64HD_SMOKE] __attribute__((aligned(16)));

static void make_smoke(void) {
    for (unsigned y = 0; y < U64HD_SMOKE; ++y) {
        for (unsigned x = 0; x < U64HD_SMOKE; ++x) {
            const unsigned u = x + (density(x, y) >> 4);
            const unsigned v = y + (density(y + 16, x) >> 4);
            const unsigned billow = density(u + v, v - u);
            const unsigned curl = density(u * 2, v * 3);
            const unsigned fine = density(x * 5 + v, y * 5 - u);
            const int value = (195 * billow + 141 * curl + 82 * fine) / 256 - 13;
            vapor[y][x] = value < 0 ? 0 : value > 255 ? 255 : value;
            /* Four soft-edged wisps in one upload, using the same noise
             * as the background clouds. */
            const unsigned mask = u64_flare[(y % U64HD_FLARE) * U64HD_FLARE + x % U64HD_FLARE];
            steam[y][x] = (mask * (40 + 2 * vapor[y][x])) >> 9;
        }
    }
    data_cache_hit_writeback(vapor, sizeof vapor);
    data_cache_hit_writeback(steam, sizeof steam);
}

/* Leave steam at each contact, including halfway along the faster rim
 * strokes. Reproject the older wisps as they rise and the camera moves. */
static void draw_steam(const U64Pose *p, int frame) {
    enum { LIFE = 18 };

    const int last = 2 * CUT_END;
    if (2 * frame >= last + LIFE) {
        return;
    }
    const float z = sign_scale(p);
    blend_mode();
    surface_t tile = surface_make_linear(steam, FMT_I8, U64HD_SMOKE, U64HD_SMOKE);
    rdpq_tex_upload(TILE0, &tile, NULL);
    for (int age = LIFE - 1; age >= 0; --age) {
        const int born = 2 * frame - age;
        if (born < 0 || born > last) {
            continue;
        }
        const CutPosition origin = cut_position(born * 0.5f);
        const float t = age * 0.5f;
        const float drift = sinf(0.87f * born + 0.52f * t);
        const float x = 160 + z * (origin.x - p->x + t * (drift - 0.7f));
        const float y = 120 - z * (origin.y - p->y + 6 + t * (3.1f + 0.5f * drift));
        const float w = z * (6 + 1.65f * t), h = z * (12 + 1.4f * t);
        const float fade = 1 - (float)age / LIFE;
        rdpq_set_prim_color(RGBA32(255, 235, clamp8(255 - 51 * fade), clamp8(190 * fade * fade)));
        const int u = (born & 1) * U64HD_FLARE, v = ((born >> 1) & 1) * U64HD_FLARE;
        rdpq_texture_rectangle_scaled(TILE0, x - w, y - h, x + w, y + h, u, v, u + U64HD_FLARE,
                                      v + U64HD_FLARE);
    }
}

/* After the badge matrix is popped the camera projects one world unit
 * to one pixel at Z=0. Each layer fits in one Tiny3D vertex load. */
enum { COLS = 8, ROWS = 6, GRID = (COLS + 1) * (ROWS + 1) };

static_assert(GRID <= T3D_VERTEX_CACHE_SIZE);
static T3DVertPacked clouds[2][(GRID + 1) / 2] __attribute__((aligned(16)));

static rspq_block_t *record_smoke(void) {
    rspq_block_begin();
    for (int layer = 0; layer < 2; ++layer) {
        for (int n = 0; n < GRID; ++n) {
            int16_t *pos = t3d_vertbuffer_get_pos(clouds[layer], n);
            pos[0] = (n % (COLS + 1)) * (320 / COLS) - 160;
            pos[1] = 120 - (n / (COLS + 1)) * (240 / ROWS);
            *t3d_vertbuffer_get_norm(clouds[layer], n) = 0x000f;
        }
        t3d_vert_load(clouds[layer], 0, GRID);
        for (int j = 0; j < ROWS; ++j) {
            for (int i = 0; i < COLS; ++i) {
                const int a = j * (COLS + 1) + i, d = a + COLS + 1;
                t3d_tri_draw(a, a + 1, d + 1);
                t3d_tri_draw(a, d + 1, d);
            }
        }
        t3d_tri_sync();
    }
    return rspq_block_end();
}

/* Pull the clouds apart with the camera, leaving a thinner veil over
 * the lettering. The flash and the heat of the tube light the vapor
 * locally, even while the light source itself is just off screen. */
static void light_smoke(const U64Pose *p, unsigned picture) {
    const float t = picture / 30.0f;
    const float pull = 1 / p->zoom;
    const float sign_y = 120 - p->zoom * (U64HD_SIGN_Y - p->y);
    for (int n = 0; n < GRID; ++n) {
        const int i = n % (COLS + 1), j = n / (COLS + 1);
        const float x = i * (320 / COLS), y = j * (240 / ROWS);
        const float light = falloff((y - sign_y) / 104) * (0.55f + 0.45f * p->pulse);
        const float heat = light * (p->sign ? p->mix : 0.67f);
        const float edge = 1 - falloff((x - 160) / 164) * falloff((y - 115) / 169);
        const float spark =
            p->spark * falloff((x - p->spark_x) / 110) * falloff((y - p->spark_y) / 90);
        const float roll = sinf(i * 1.3f + j * 0.8f + t * 1.5f);
        const float eddy = sinf(i * 0.9f - j * 1.4f - t + roll);
        const float alpha = (15 + 221 * edge * edge + spark * 96) * (1 - p->flash);
        const color_t tint = RGBA32(clamp8(68 + light * 181 + spark * 255),
                                    clamp8(99 - light * 66 + heat * 142 + spark * 255),
                                    clamp8(141 - light * 97 + heat * 65 + spark * 255), 0);
        for (int layer = 0; layer < 2; ++layer) {
            const float scale = layer ? 0.26f + 0.13f * pull : 0.13f + 0.09f * pull;
            int16_t *uv = t3d_vertbuffer_get_uv(clouds[layer], n);
            uv[0] = 32 *
                    (96 + (x - 160) * scale + (layer ? -4 : 4) * roll + (layer ? 3.1f : -2.3f) * t);
            uv[1] =
                32 * (96 + (y - 120) * scale + (layer ? -3 : 4) * eddy + (layer ? 7.3f : 3.4f) * t);
            *t3d_vertbuffer_get_color(clouds[layer], n) =
                color_to_packed32(tint) | clamp8(alpha * (layer ? 0.68f : 1.0f));
        }
    }
    data_cache_hit_writeback(clouds, sizeof clouds);
}

static void draw_smoke(void) {
    blend_mode();
    rdpq_mode_persp(true);
    rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, SHADE), (TEX0, 0, SHADE, 0)));
    surface_t smoke = surface_make_linear(vapor, FMT_I8, U64HD_SMOKE, U64HD_SMOKE);
    rdpq_tex_upload(
        TILE0, &smoke,
        &(rdpq_texparms_t){.s = {.repeats = REPEAT_INFINITE}, .t = {.repeats = REPEAT_INFINITE}});
    t3d_state_set_drawflags(T3D_FLAG_SHADED | T3D_FLAG_TEXTURED);
    rspq_block_run(smoke_block);
}

/* The IA8 map carries the cut mask in alpha and ember heat in intensity.
 * The laser leaves a hot trail over a slower pulse. Coarse and fine grain
 * peak at different times, fixed to the metal even during the pullback. */
static float ember_texture(int frame) {
    const float phase = (frame - CUT_END - 8) * (2.0f * (float)M_PI / 35);
    const float early = 0.5f + 0.5f * cosf(phase);
    const float late = 0.5f + 0.5f * cosf(phase - 1.2f);
    const float pulse = 0.5f * (early + late);
    const float mix = 0.5f + 0.5f * cosf(phase * 0.5f);
    const unsigned base = 66 * pulse;
    const unsigned warm = 28 + 182 * early * mix;
    const unsigned rekindle = 23 + 154 * early * (1 - mix);
    const unsigned linger = 31 + 185 * late;

    const int now = (int)(CUT_STEPS * cut_time(frame) + 0.5f);
    for (unsigned y = 0; y < CUT_H; ++y) {
        for (unsigned x = 0; x < CUT_W; ++x) {
            const int age = now - arrival[y][x];
            if (age < 0) {
                cut_map[y][x] = 0;
                continue;
            }
            const unsigned vein = vapor[(y + x / 2) % U64HD_SMOKE][x % U64HD_SMOKE];
            const unsigned pocket = density(x - y, 2 * y + x);
            const unsigned grain = density(x * 3 + y, y * 3 - x);
            unsigned heat = base + ((warm * vein + rekindle * pocket + linger * grain) >> 8);
            /* Blend from molten gold into the pulsing material so a
             * long stroke keeps its texture even at peak brightness. */
            if (heat > 222) {
                heat = 222;
            }
            if (age < 24) {
                heat += ((255 - heat) * (24 - age)) / 24;
            }
            cut_map[y][x] = (heat & 0xf0) | 15;
        }
    }
    data_cache_hit_writeback(cut_map, sizeof cut_map);
    return pulse;
}

static void draw_sign_glow(const U64Pose *p, float progress, float heat) {
    const float cx = 160 + p->zoom * (U64HD_SIGN_X - p->x),
                cy = 120 - p->zoom * (U64HD_SIGN_Y - p->y);
    /* The glow goes under the sign, so it never softens the letters: a
     * wide red spill, and a tight neon halo that follows the sign's
     * breathing and surges. */
    rdpq_sync_pipe();
    blend_mode();
    const float a = (13 + 55 * p->pulse + 48 * p->glow + 32 * heat) * (1 - p->flash);
    const float reach = 1 + 0.16f * p->pulse;
    draw_flare(cx, cy + 10 * p->zoom, (118 + 40 * p->glow) * reach * p->zoom,
               (64 + 60 * p->glow) * reach * p->zoom, RGBA32(218, 13, 19, clamp8(a * progress)));
    surface_t shape =
        surface_make((void *)u64_strike, FMT_I8, U64HD_STRIKE_W, U64HD_STRIKE_H, U64HD_STRIKE_W);
    const float hx = (128 + 14 * p->pulse) * p->zoom, hy = (50 + 12 * p->pulse) * p->zoom;
    rdpq_set_prim_color(
        RGBA32(clamp8(136 + 56 * p->pulse + 82 * heat), clamp8(8 + 44 * heat), 30,
               clamp8(progress * (14 + 66 * p->pulse + 70 * heat) * (1 - p->flash))));
    rdpq_tex_blit(&shape, cx - hx, cy - hy,
                  &(rdpq_blitparms_t){.scale_x = hx * 2 / U64HD_STRIKE_W,
                                      .scale_y = hy * 2 / U64HD_STRIKE_H,
                                      .filtering = true});
}

static void draw_sign(float warmth) {
    rdpq_sync_pipe();
    rdpq_mode_begin();
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER1((PRIM, SHADE, TEX0, SHADE), (0, 0, 0, TEX0)));
    rdpq_mode_alphacompare(128);
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_persp(true);
    rdpq_mode_zbuf(true, true);
    rdpq_mode_antialias(AA_REDUCED);
    rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
    rdpq_mode_end();
    surface_t texture = surface_make_linear(cut_map, FMT_IA8, CUT_W, CUT_H);
    rdpq_tex_upload(TILE0, &texture, NULL);
    /* Fade the hot end of the palette smoothly between the four-bit
     * intensity steps, leaving the deep red mesh visible. */
    rdpq_set_prim_color(RGBA32(clamp8(219 + 36 * warmth), clamp8(16 + 180 * warmth),
                               clamp8(24 + 30 * warmth), 255));
    t3d_state_set_drawflags(T3D_FLAG_SHADED | T3D_FLAG_DEPTH | T3D_FLAG_CULL_BACK |
                            T3D_FLAG_TEXTURED);
    rspq_block_run(sign_block);
}

void ki_n64_ultra64hd_draw(surface_t *target, unsigned picture) {
    if (picture >= KI_ULTRA64HD_PICTURES) {
        picture = KI_ULTRA64HD_PICTURES - 1;
    }
    if (!ready) {
        init();
    }
    const int frame = picture;
    const bool cutting = frame <= CUT_END;
    /* Once the laser switches off, keep the last heat pattern and cool
     * its palette over the whole hold. The newest stroke stays hot longest. */
    const int cut_frame = cutting ? frame : CUT_END;
    const float progress = (float)cut_frame / CUT_END;
    const float remaining = 1 - (float)(frame - cut_frame) / (KI_ULTRA64HD_PICTURES - 1 - CUT_END);
    const float warmth = remaining * (0.35f + 0.65f * remaining);

    /* The camera has settled by the last stroke. Use the light just
     * before the source flash so the sign never brightens again. */
    U64Pose pose = u64_poses[frame < CUT_END ? frame : CUT_END - 1];
    if (!cutting) {
        pose.pulse *= 0.25f + 0.75f * warmth;
        pose.glow *= warmth;
        pose.spark = 0;
    } else {
        pose.sign = 1;
        pose.mix = 0;
        /* The N starts outside the shot. Project the contact point even
         * when only the incoming beam is visible during the pullback. */
        const CutPosition tip = cut_position(frame);
        const float z = sign_scale(&pose);
        pose.spark_x = 160 + z * (tip.x - pose.x);
        pose.spark_y = 120 - z * (tip.y - pose.y);
        pose.spark = 0.36f + 0.04f * sinf(frame * 2.5f);
        /* The beam replaces the full-width white flare in the source. */
        pose.glow *= progress;
        if (picture < 116) {
            pose.flash = 0;
            pose.prim[0] = 84;
            pose.prim[1] = 43;
            pose.prim[2] = 47;
            memset(pose.env, 0, sizeof pose.env);
            pose.lift = 0;
        }
    }
    const U64Pose *p = &pose;
    /* The halo reaches the shot before the bottom of the sign.
     * Defer mesh setup until then to leave time for the first reflection. */
    const bool show_sign = p->sign && 120 >= p->zoom * (SIGN_BOTTOM - p->y);
    if (cut_segments < CUT_POINTS - 1) {
        prepare_cut(show_sign);
    }
    if (show_sign && !sign_block) {
        sign_block = record(U64HD_SIGN_FIRST, U64HD_SIGN_BATCHES);
        data_cache_hit_writeback(sign_verts, sizeof sign_verts);
    }
    const float k = p->zoom / U64HD_SCALE;
    const float lamp = sinf(picture * 0.064f + 0.5f);
    const bool smoke = p->flash < 0.99f;
    t3d_mat4_to_fixed(
        matrix,
        &(T3DMat4){
            {{k, 0, 0, 0}, {0, k, 0, 0}, {0, 0, k, 0}, {-p->zoom * p->x, -p->zoom * p->y, 0, 1}}});

    /* The wall covers the target. Only the sign uses the depth buffer. */
    rdpq_attach(target, &depth);
    if (show_sign) {
        t3d_screen_clear_depth();
        rspq_flush();
    }
    draw_wall(p);
    rspq_flush();
    if (smoke && p->zoom < 2.25f) {
        blend_mode();
        /* Cool backlights pick out opposite corners of the badge as
         * it comes into view. Leave the centre dark for the beam. */
        const float spread = 128 * p->zoom;
        const float fill = (1 - p->flash) / p->zoom;
        draw_flare(160 - spread, 186 + 27 * lamp, 112, 91,
                   RGBA32(44, 130, 255, clamp8((109 + 44 * lamp) * fill)));
        draw_flare(160 + spread, 155 - 36 * lamp, 108, 87,
                   RGBA32(59, 149, 255, clamp8((112 - 41 * lamp) * fill)));
    }
    const Reflection bounce = cutting ? reflection(p) : (Reflection){0};
    if (cutting) {
        light_plate(p, &bounce);
    }
    draw_letters(p, cutting ? &bounce : NULL);
    /* Let the RDP work on the plate while the CPU computes the lights. */
    rspq_flush();
    reflect_lights(p, picture, lamp);
    const float heat = show_sign ? ember_texture(cut_frame) : 0;
    if (cutting) {
        project_beam(p, &bounce);
    }

    const T3DMat4 view = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, -U64HD_DISTANCE, 1}}};
    t3d_viewport_set_projection(&viewport, U64HD_FOV_Y, 60.0f, 900.0f);
    t3d_viewport_set_view_matrix(&viewport, &view);
    t3d_frame_start();
    t3d_viewport_attach(&viewport);
    static const uint8_t white[4] = {255, 255, 255, 255};
    t3d_light_set_ambient(white);
    t3d_light_set_count(0);

    t3d_matrix_push(matrix);
    rdpq_sync_pipe();
    rdpq_mode_begin();
    rdpq_set_mode_standard();
    /* Carry the second reflection through alpha to avoid reading the
     * following pixel's texel in the second cycle. */
    rdpq_mode_combiner(RDPQ_COMBINER2((ENV, SHADE, TEX0, SHADE), (0, 0, 0, TEX0),
                                      (PRIM, COMBINED, COMBINED_ALPHA, COMBINED), (0, 0, 0, 1)));
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
    rdpq_mode_persp(true);
    rdpq_mode_antialias(AA_REDUCED);
    rdpq_mode_end();
    surface_t map = surface_make_linear(strip, FMT_IA16, U64HD_SHEEN_W, 1);
    rdpq_tex_upload(TILE0, &map, NULL);
    rdpq_set_env_color(RGBA32(255, 194, 118, 255));
    rdpq_set_prim_color(RGBA32(100, 188, 255, 255));
    t3d_state_set_drawflags(T3D_FLAG_SHADED | T3D_FLAG_TEXTURED);
    rspq_block_run(badge_block);
    if (cutting) {
        reflect_edges();
    }
    if (smoke) {
        rspq_flush();
        light_smoke(p, picture);
    }

    if (p->sign) {
        draw_sign_glow(p, progress, heat * warmth);
    }
    if (show_sign) {
        draw_sign(warmth);
    }
    t3d_matrix_pop(1);

    rdpq_sync_pipe();
    if (smoke) {
        draw_smoke();
    }
    draw_steam(p, frame);
    if (cutting) {
        draw_cut(p, frame);
    }
    rdpq_detach_wait();
}
