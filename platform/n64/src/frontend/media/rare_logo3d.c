#include <math.h>
#include <string.h>
#include <malloc.h>
#include <libdragon.h>
#include <t3d/t3d.h>
#include <t3d/t3dmath.h>
#include "rare_logo3d.h"
#include "rare_logo3d_data.h"

/* The Rareware badge: a gold slab with a flat bevelled rim, a navy panel,
 * the raised R, and RAREWARE lettered on the panel. Gold and navy are
 * polished: each vertex looks up the reflection of a warm sky (one colour map
 * per metal, its colours measured on the source), shaded by one key light.
 * The rim looks its colour up by the way it faces, so each side of it takes
 * one even shade, bright facing up or sideways and dark facing down. The
 * motion is scene 77's, fitted picture by picture to the source's outline;
 * the size comes from real distance, so the spin has true perspective. At
 * the end the badge burns out in a pale glow, as in the source. */

enum {
    VERT_COUNT = sizeof rare_verts / sizeof *rare_verts * 2,
};

/* Reflection lookup: the sphere-map direction, gently (so the curved rim
 * sweeps the map once rather than wrapping round it), plus where the point
 * sits in view, so a flat face shows bands sliding across it as it turns. */
#define REFLECT_GAIN 1.5f
#define PLACE_GAIN 1.6f

typedef struct {
    float p[3], n[3];
} ReflectVert;

static bool ready;
static surface_t depth;
static T3DViewport viewport;
static T3DMat4FP *matrix;
static T3DVertPacked *verts; /* RAM copy: reflection UVs rewritten */
static T3DVertPacked *text_verts;
static ReflectVert *source;
static rspq_block_t *gold_block, *navy_block, *r_block, *rim_block;
static const RarePose *reflected; /* the pose the UVs were computed for */

/* The turning badge's reflections depend only on its turn: computed once
 * per step during the first turn, then reused. */
enum { SPIN_STEPS = 60 };

typedef struct {
    uint32_t st[SPIN_STEPS][VERT_COUNT];
    bool filled[SPIN_STEPS];
} SpinCache;

static SpinCache *spin_cache;
static bool edge_filter; /* the video chip resolves RDP edge coverage */

static uint8_t lerp8(int a, int b, float t) {
    return (uint8_t)(a + (b - a) * t);
}

static uint8_t clamp8(float v) {
    return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v;
}

static inline float fast_rsqrt(float x) {
    union {
        float f;
        uint32_t i;
    } u = {.f = x};

    u.i = 0x5f3759df - (u.i >> 1);
    return u.f * (1.5f - 0.5f * x * u.f * u.f);
}

static float unpack_normal(uint16_t n, int shift, int bits, float scale) {
    int v = (n >> shift) & ((1 << bits) - 1);
    if (v >= 1 << (bits - 1)) {
        v -= 1 << bits;
    }
    return v / scale;
}

static rspq_block_t *record(unsigned first, unsigned count) {
    rspq_block_begin();
    for (unsigned b = first; b < first + count; ++b) {
        const RareBatch *batch = &rare_batches[b];
        t3d_vert_load(&verts[batch->pair], 0, batch->count);
        const uint8_t *tri = &rare_indices[batch->first_index];
        for (unsigned t = 0; t < batch->tri_count; ++t, tri += 3) {
            t3d_tri_draw(tri[0], tri[1], tri[2]);
        }
        t3d_tri_sync();
    }
    return rspq_block_end();
}

/* The lettering's quad on the panel, facing the camera like the panel. */
static void make_text_quad(void) {
    const float *q = rare_text_quad;
    const int16_t x0 = (int16_t)(q[0] * RARE_SCALE), y0 = (int16_t)(q[1] * RARE_SCALE),
                  x1 = (int16_t)(q[2] * RARE_SCALE), y1 = (int16_t)(q[3] * RARE_SCALE),
                  z = (int16_t)(q[4] * RARE_SCALE);
    const int16_t w = RARE_TEXT_W * 32, h = RARE_TEXT_H * 32;
    const uint16_t up = 0x000f; /* +z, packed */
    text_verts = memalign(16, 2 * sizeof *text_verts);
    text_verts[0] = (T3DVertPacked){.posA = {x0, y1, z},
                                    .normA = up,
                                    .posB = {x1, y1, z},
                                    .normB = up,
                                    .rgbaA = 0xFFFFFFFF,
                                    .rgbaB = 0xFFFFFFFF,
                                    .stA = {0, 0},
                                    .stB = {w, 0}};
    text_verts[1] = (T3DVertPacked){.posA = {x1, y0, z},
                                    .normA = up,
                                    .posB = {x0, y0, z},
                                    .normB = up,
                                    .rgbaA = 0xFFFFFFFF,
                                    .rgbaB = 0xFFFFFFFF,
                                    .stA = {w, h},
                                    .stB = {0, h}};
    data_cache_hit_writeback(text_verts, 2 * sizeof *text_verts);
}

static void init(void) {
    t3d_init((T3DInitParams){});
    depth = surface_alloc(FMT_RGBA16, 320, 240);
    viewport = t3d_viewport_create();
    t3d_viewport_set_area(&viewport, 0, 0, 320, 240);
    matrix = malloc_uncached(sizeof *matrix);
    verts = memalign(16, sizeof rare_verts);
    memcpy(verts, rare_verts, sizeof rare_verts);
    source = malloc(VERT_COUNT * sizeof *source);
    for (unsigned i = 0; i < VERT_COUNT; ++i) {
        const T3DVertPacked *pair = &rare_verts[i / 2];
        const int16_t *pos = i & 1 ? pair->posB : pair->posA;
        const uint16_t packed = i & 1 ? pair->normB : pair->normA;
        const float n[3] = {unpack_normal(packed, 11, 5, 15.5f), unpack_normal(packed, 5, 6, 31.5f),
                            unpack_normal(packed, 0, 5, 15.5f)};
        const float l = fast_rsqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2] + 1e-6f);
        source[i] = (ReflectVert){{pos[0] / RARE_SCALE, pos[1] / RARE_SCALE, pos[2] / RARE_SCALE},
                                  {n[0] * l, n[1] * l, n[2] * l}};
    }
    make_text_quad();
    gold_block = record(RARE_GOLD_FIRST, RARE_GOLD_BATCHES);
    navy_block = record(RARE_NAVY_FIRST, RARE_NAVY_BATCHES);
    r_block = record(RARE_R_FIRST, RARE_R_BATCHES);
    rim_block = record(RARE_RIM_FIRST, RARE_RIM_BATCHES);
    reflected = NULL;
    ready = true;
}

void ki_n64_rare_release(void) {
    if (!ready) {
        return;
    }
    rspq_wait();
    rspq_block_free(gold_block);
    rspq_block_free(navy_block);
    rspq_block_free(r_block);
    rspq_block_free(rim_block);
    t3d_destroy();
    surface_free(&depth);
    free_uncached(matrix);
    free(verts);
    free(text_verts);
    free(source);
    free(spin_cache);
    spin_cache = NULL;
    ready = false;
}

/* R = Rz(roll) Ry(yaw) Rx(pitch): the badge, tipped about its own x axis,
 * spins about the vertical, and roll leans that axis. world = R v + (x, y, z). */
static void pose_matrix(const RarePose *pose, float R[3][3]) {
    const float cy = cosf(pose->yaw), sy = sinf(pose->yaw), cp = cosf(pose->pitch),
                sp = sinf(pose->pitch), cr = cosf(pose->roll), sr = sinf(pose->roll);
    const float r[3][3] = {{cr * cy, cr * sy * sp - sr * cp, cr * sy * cp + sr * sp},
                           {sr * cy, sr * sy * sp + cr * cp, sr * sy * cp - cr * sp},
                           {-sy, cy * sp, cy * cp}};
    memcpy(R, r, sizeof r);
    const float k = 1.0f / RARE_SCALE;
    T3DMat4 m;
    for (int col = 0; col < 3; ++col) {
        for (int row = 0; row < 3; ++row) {
            m.m[col][row] = r[row][col] * k;
        }
        m.m[col][3] = 0;
    }
    m.m[3][0] = pose->x;
    m.m[3][1] = pose->y;
    m.m[3][2] = pose->z;
    m.m[3][3] = 1;
    t3d_mat4_to_fixed(matrix, &m);
}

/* r = v - 2 (n.v) n into the sphere map.
 * The rim's vertices look up their view-space normal instead. */
static inline __attribute__((always_inline)) void
update_reflections(const RarePose *pose, const float R[3][3], bool spin) {
    if (reflected && memcmp(reflected, pose, sizeof *pose - sizeof pose->flash) == 0) {
        return;
    }
    reflected = pose;
    const float T[3] = {pose->x, pose->y, pose->z - RARE_DISTANCE};
    for (unsigned i = 0; i < VERT_COUNT; ++i) {
        const float *q = source[i].p, *m = source[i].n;
        float n0, n1, n2, v0, v1, v2;
        if (spin) {
            /* The loading badge rotates only around Y and moves only along Z. */
            n0 = R[0][0] * m[0] + R[0][2] * m[2];
            n1 = m[1];
            n2 = R[2][0] * m[0] + R[2][2] * m[2];
            v0 = R[0][0] * q[0] + R[0][2] * q[2];
            v1 = q[1];
            v2 = R[2][0] * q[0] + R[2][2] * q[2] + T[2];
        } else {
            n0 = R[0][0] * m[0] + R[0][1] * m[1] + R[0][2] * m[2];
            n1 = R[1][0] * m[0] + R[1][1] * m[1] + R[1][2] * m[2];
            n2 = R[2][0] * m[0] + R[2][1] * m[1] + R[2][2] * m[2];
            v0 = R[0][0] * q[0] + R[0][1] * q[1] + R[0][2] * q[2] + T[0];
            v1 = R[1][0] * q[0] + R[1][1] * q[1] + R[1][2] * q[2] + T[1];
            v2 = R[2][0] * q[0] + R[2][1] * q[1] + R[2][2] * q[2] + T[2];
        }
        const float nv = v0 * n0 + v1 * n1 + v2 * n2;
        /* A visible triangle can have a vertex whose normal faces away.
         * Loading skips and replays poses, so its UVs must never depend on
         * which angle happened to be drawn last. */
        if (!spin && nv > 0) {
            continue;
        }
        T3DVertPacked *pair = &verts[i / 2];
        int16_t *st = i & 1 ? pair->stB : pair->stA;
        if (i >= RARE_RIM_VERT_FIRST && i < RARE_RIM_VERT_END) {
            st[0] = (int16_t)((n0 * RARE_RIM_GAIN + 0.5f) * RARE_ENV * 32.0f);
            st[1] = (int16_t)((-n1 * RARE_RIM_GAIN + 0.5f) * RARE_ENV * 32.0f);
            continue;
        }
        const float vl = fast_rsqrt(v0 * v0 + v1 * v1 + v2 * v2 + 1e-6f);
        const float d = 2.0f * nv * vl;
        const float r0 = v0 * vl - d * n0, r1 = v1 * vl - d * n1, r2 = v2 * vl - d * n2 + 1.0f;
        const float inv = 0.5f * fast_rsqrt(r0 * r0 + r1 * r1 + r2 * r2 + 1e-6f);
        const float place = PLACE_GAIN / -v2; /* where it is seen, about +-0.15 */
        st[0] = (int16_t)((r0 * inv * REFLECT_GAIN + v0 * place + 0.5f) * RARE_ENV * 32.0f);
        st[1] = (int16_t)((-r1 * inv * REFLECT_GAIN - v1 * place + 0.5f) * RARE_ENV * 32.0f);
    }
    data_cache_hit_writeback(verts, sizeof rare_verts);
}

static void metal_mode(void) {
    rdpq_sync_pipe();
    rdpq_mode_begin();
    rdpq_set_mode_standard();
    /* The reflection, lit; then toward the metal's burnt-out colour. */
    rdpq_mode_combiner(RDPQ_COMBINER2((TEX0, 0, SHADE, 0), (0, 0, 0, 1),
                                      (ENV, COMBINED, ENV_ALPHA, COMBINED), (0, 0, 0, 1)));
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_persp(true);
    rdpq_mode_zbuf(true, true);
    /* Blended in the RDP: the video chip's edge filter alone leaves streaks
     * where the R meets the panel. Without that filter (the corner badge
     * during loads), RDP coverage would leave dark dots along every seam. */
    rdpq_mode_antialias(edge_filter ? AA_STANDARD : AA_NONE);
    rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
    rdpq_mode_end();
}

/* In the flash the navy lights up sky blue and the gold goes pale, as in the
 * source, before the glow swallows the badge. */
static void burn(uint8_t r, uint8_t g, uint8_t b, float rate, float flash) {
    rdpq_set_env_color(RGBA32(r, g, b, clamp8(255 * fminf(1.0f, rate * flash))));
}

/* Reflection maps repeat, mirrored; the rim's map, indexed by direction,
 * stops at its edges. */
static void upload_env(const uint16_t *map, bool repeat) {
    surface_t env = surface_make((void *)map, FMT_RGBA16, RARE_ENV, RARE_ENV, RARE_ENV * 2);
    const rdpq_texparms_t mirrored = {.s = {.repeats = REPEAT_INFINITE, .mirror = MIRROR_REPEAT},
                                      .t = {.repeats = REPEAT_INFINITE, .mirror = MIRROR_REPEAT}};
    rdpq_tex_upload(TILE0, &env, repeat ? &mirrored : &(rdpq_texparms_t){});
}

/* Drawn straight after the panel, untested by depth: the rim and the R come
 * after it and cover it where they stand in front. A depth test against the
 * panel it lies on would flicker. Facing away, it is culled. */
static void draw_text(float flash) {
    rdpq_sync_pipe();
    rdpq_mode_begin();
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, PRIM), (TEX0, 0, PRIM, 0)));
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_persp(true);
    rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
    rdpq_mode_end();
    const float hot = fminf(1.0f, 1.8f * flash);
    rdpq_set_prim_color(
        RGBA32(lerp8(250, 255, hot), lerp8(206, 250, hot), lerp8(58, 214, hot), 255));
    surface_t text = surface_make((void *)rare_text, FMT_I8, RARE_TEXT_W, RARE_TEXT_H, RARE_TEXT_W);
    rdpq_tex_upload(TILE0, &text, &(rdpq_texparms_t){});
    t3d_state_set_drawflags(T3D_FLAG_TEXTURED | T3D_FLAG_CULL_BACK);
    t3d_vert_load(text_verts, 0, 4);
    t3d_tri_draw(0, 2, 1); /* counter-clockwise: the quad faces +z */
    t3d_tri_draw(0, 3, 2);
    t3d_tri_sync();
}

/* The burn-out: a soft glow in the badge's own shape, a wide pale one round
 * it and a bright one that swallows it at the peak. */
static void draw_glow(const RarePose *pose) {
    const float k = RARE_DISTANCE / (RARE_DISTANCE - pose->z);
    const float cx = 160 + pose->x * k, cy = 120 - pose->y * k;
    const float hw = RARE_HALF_W * k / RARE_GLOW_INNER, hh = RARE_HALF_H * k / RARE_GLOW_INNER;
    rdpq_sync_pipe();
    rdpq_set_mode_standard();
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, PRIM), (TEX0, 0, PRIM, 0)));
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
    surface_t glow = surface_make((void *)rare_glow, FMT_I8, RARE_GLOW_W, RARE_GLOW_H, RARE_GLOW_W);
    const float f = pose->flash;

    const struct {
        float size, alpha;
        uint8_t r, g, b;
    } layers[] = {{1.3f, 225 * f, 196, 252, 226},
                  {1.0f, 255 * f * f, RARE_FLASH_R, RARE_FLASH_G, RARE_FLASH_B}};

    for (unsigned i = 0; i < sizeof layers / sizeof *layers; ++i) {
        const float rx = hw * layers[i].size, ry = hh * layers[i].size;
        rdpq_set_prim_color(RGBA32(layers[i].r, layers[i].g, layers[i].b, clamp8(layers[i].alpha)));
        rdpq_tex_blit(&glow, cx - rx, cy - ry,
                      &(rdpq_blitparms_t){.scale_x = rx * 2 / RARE_GLOW_W,
                                          .scale_y = ry * 2 / RARE_GLOW_H,
                                          .filtering = true});
    }
}

static void render(const RarePose *pose, float near, float far);

void ki_n64_rare_draw(surface_t *target, unsigned picture) {
    if (picture >= KI_RARE_PICTURES) {
        picture = KI_RARE_PICTURES - 1;
    }
    if (!ready) {
        init();
    }
    const RarePose *pose = &rare_poses[picture];
    float R[3][3];
    pose_matrix(pose, R);
    update_reflections(pose, R, false);

    t3d_viewport_set_area(&viewport, 0, 0, 320, 240);
    edge_filter = true;
    rdpq_attach_clear(target, &depth);
    render(pose, RARE_NEAR, RARE_FAR);
    rdpq_detach_wait();
}

/* The badge turning steadily, small, over what the target already holds:
 * centred in a 4:3 viewport at (x, y, w, h), height pixels tall. Seen
 * straight on in its own viewport, it reflects as it does in the opening.
 * The picture is shown when the RDP finishes; the CPU does not wait. */
void ki_n64_rare_draw_spin(surface_t *target, float yaw, int x, int y, int w, int h, float height,
                           bool recording) {
    if (!ready) {
        init();
    }
    rspq_wait(); /* the last picture's vertices; long done at 30 a second */
    const float k = height / (2 * RARE_HALF_H * h / 240.0f);
    float turn = yaw / 6.2831853f;
    turn -= floorf(turn);
    const unsigned step = (unsigned)(turn * SPIN_STEPS + 0.5f) % SPIN_STEPS;
    static RarePose pose;
    pose = (RarePose){.z = RARE_DISTANCE - RARE_DISTANCE / k,
                      .yaw = step * (6.2831853f / SPIN_STEPS),
                      .pitch = 0.0f};
    float R[3][3];
    pose_matrix(&pose, R);
    /* The loader can cache the finished pixels instead of the UVs. */
    if (!recording && !spin_cache) {
        spin_cache = calloc(1, sizeof *spin_cache); /* no room: compute every picture */
    }
    if (spin_cache && spin_cache->filled[step]) {
        uint32_t *st = spin_cache->st[step];
        for (unsigned i = 0; i < VERT_COUNT / 2; ++i) {
            memcpy(verts[i].stA, &st[2 * i], 4);
            memcpy(verts[i].stB, &st[2 * i + 1], 4);
        }
        data_cache_hit_writeback(verts, sizeof rare_verts);
    } else {
        reflected = NULL;
        update_reflections(&pose, R, true);
        if (spin_cache) {
            uint32_t *st = spin_cache->st[step];
            for (unsigned i = 0; i < VERT_COUNT / 2; ++i) {
                memcpy(&st[2 * i], verts[i].stA, 4);
                memcpy(&st[2 * i + 1], verts[i].stB, 4);
            }
            spin_cache->filled[step] = true;
        }
    }
    t3d_viewport_set_area(&viewport, x, y, w, h);
    edge_filter = false;
    rdpq_attach(target, &depth);
    rdpq_set_scissor(x, y, x + w, y + h);
    /* Depth only spans the badge: the opening's range, at this size, cannot
     * keep the raised R in front of the panel it stands on. */
    const float distance = RARE_DISTANCE - pose.z, reach = 1.3f * RARE_HALF_H;
    render(&pose, distance - reach, distance + reach);
    rdpq_detach_show();
}

static void render(const RarePose *pose, float near, float far) {
    const T3DMat4 view = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, -RARE_DISTANCE, 1}}};
    t3d_viewport_set_projection(&viewport, RARE_FOV_Y, near, far);
    t3d_viewport_set_view_matrix(&viewport, &view);
    t3d_frame_start();
    t3d_viewport_attach(&viewport);
    t3d_screen_clear_depth();

    /* A strong key light from the right front: as in the source, a face
     * turned away to the left goes dim, one turned to the right burns. */
    static const uint8_t ambient[4] = RARE_AMBIENT, key[4] = RARE_KEY;
    const T3DVec3 key_dir = RARE_KEY_DIR;
    t3d_light_set_ambient(ambient);
    t3d_light_set_directional(0, key, &key_dir);
    t3d_light_set_count(1);
    t3d_matrix_push(matrix);
    const enum T3DDrawFlags metal =
        T3D_FLAG_SHADED | T3D_FLAG_TEXTURED | T3D_FLAG_DEPTH | T3D_FLAG_CULL_BACK;
    metal_mode();
    t3d_state_set_drawflags(metal);
    burn(56, 120, 255, 1.3f, pose->flash);
    upload_env(rare_navy_env, true);
    rspq_block_run(navy_block);
    draw_text(pose->flash);
    metal_mode();
    t3d_state_set_drawflags(metal);
    burn(255, 246, 206, 1.6f, pose->flash);
    upload_env(rare_gold_env, true);
    rspq_block_run(gold_block);
    upload_env(rare_rim_env, false);
    rspq_block_run(rim_block);
    upload_env(rare_r_env, true);
    rspq_block_run(r_block);
    t3d_matrix_pop(1);
    if (pose->flash > 0.01f) {
        draw_glow(pose);
    }
}
