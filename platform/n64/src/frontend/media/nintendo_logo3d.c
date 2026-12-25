#include <math.h>
#include <string.h>
#include <malloc.h>
#include <libdragon.h>
#include <t3d/t3d.h>
#include <t3d/t3dmath.h>
#include "nintendo_logo3d.h"
#include "nintendo_logo3d_data.h"

/* Generated data (nintendo_logo3d_data.h) supplies the extruded meshes, the
 * per-picture camera/object poses fitted to the source movie, the chrome
 * reflection map, and the PRESENTS mask with per-letter colors. */

static bool ready;
static surface_t depth;
static T3DViewport viewport;
static T3DMat4FP *matrices;
static T3DVertPacked *presents_verts;
/* Writable copy of the mesh: reflection UVs are rewritten every picture. */
static T3DVertPacked *chrome_verts;

/* The source bloom is retired: the logo follows the HD remake's clean look. */
/* Ambient is blue so less-lit chrome turns sky blue rather than grey: the
 * source's mid-bright chrome measured (147, 196, 234), about (0.68, 0.79,
 * 0.96) of its white highlights. The white key light keeps lit faces white. */
const KiLogo3dTune ki_logo3d_tune_defaults = {
    .ambient = {0xA8, 0xC8, 0xF5},
    .key = {0x70, 0x70, 0x70},
    .glow_near = {110, 200, 215},
    .glow_wide = {35, 55, 40},
    .reflect_s0 = LOGO_REFLECT_S0,
    .reflect_t0 = LOGO_REFLECT_T0,
    .reflect_size = 2.0f,
    .bloom = 0,
    .bloom_amount = 1.0f,
    .reflect_strength = 1.0f,
    .drift_s = 0.0f,
    .drift_t = 0.0f,
    .key_azimuth = 17.0f, /* the fitted (0.25, 0.55, 0.80) direction */
    .key_elevation = 33.0f,
    .presents_gain = 1.0f,
};
/* Flat chrome colour that reflection strength blends toward: the source
 * chrome's average while the logo holds. */
KiLogo3dTune ki_logo3d_tune = ki_logo3d_tune_defaults;

static void mat3_mul(float out[3][3], const float a[3][3], const float b[3][3]) {
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            out[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
        }
    }
}

/* World to camera R = Rz(roll) Rx(pitch) Ry(yaw); the camera orbits the
 * target (tx, ty, 0) at the given distance and looks down its -z axis.
 * This is the same convention the offline fitter projects with. */
static void build_view(const LogoPose *pose, T3DMat4 *view, float pos_out[3]) {
    const float cy = cosf(pose->cam[0]), sy = sinf(pose->cam[0]);
    const float cp = cosf(pose->cam[1]), sp = sinf(pose->cam[1]);
    const float cr = cosf(pose->cam[2]), sr = sinf(pose->cam[2]);
    const float ry[3][3] = {{cy, 0, sy}, {0, 1, 0}, {-sy, 0, cy}};
    const float rx[3][3] = {{1, 0, 0}, {0, cp, -sp}, {0, sp, cp}};
    const float rz[3][3] = {{cr, -sr, 0}, {sr, cr, 0}, {0, 0, 1}};
    float a[3][3], r[3][3];
    mat3_mul(a, rx, ry);
    mat3_mul(r, rz, a);
    const float dist = pose->cam[3];
    const float pos[3] = {pose->cam[4] + r[2][0] * dist, pose->cam[5] + r[2][1] * dist,
                          r[2][2] * dist};
    pos_out[0] = pos[0];
    pos_out[1] = pos[1];
    pos_out[2] = pos[2];
    for (int c = 0; c < 3; ++c) {
        for (int row = 0; row < 3; ++row) {
            view->m[c][row] = r[row][c];
        }
        view->m[c][3] = 0;
    }
    for (int row = 0; row < 3; ++row) {
        view->m[3][row] = -(r[row][0] * pos[0] + r[row][1] * pos[1] + r[row][2] * pos[2]);
    }
    view->m[3][3] = 1;
}

/* Model = T(pivot + (0, dy, dz)) Rx(rx) T(-pivot) S(1 / LOGO_SCALE). */
static void build_model(const LogoObject *object, const float offset[3], T3DMat4FP *out) {
    const float c = cosf(offset[0]), s = sinf(offset[0]), k = 1.0f / LOGO_SCALE;
    const float *p = object->pivot;
    T3DMat4 m = {{
        {k, 0, 0, 0},
        {0, c * k, s * k, 0},
        {0, -s * k, c * k, 0},
        {0, 0, 0, 1},
    }};
    m.m[3][0] = 0;
    m.m[3][1] = p[1] + offset[1] - (c * p[1] - s * p[2]);
    m.m[3][2] = p[2] + offset[2] - (s * p[1] + c * p[2]);
    t3d_mat4_to_fixed(out, &m);
}

static void draw_object(unsigned index) {
    const LogoObject *object = &logo_objects[index];
    for (unsigned b = object->first_batch; b < object->first_batch + object->batch_count; ++b) {
        const LogoBatch *batch = &logo_batches[b];
        t3d_vert_load(&chrome_verts[batch->pair], 0, batch->count);
        const uint8_t *tri = &logo_indices[batch->first_index];
        for (unsigned t = 0; t < batch->tri_count; ++t, tri += 3) {
            t3d_tri_draw(tri[0], tri[1], tri[2]);
        }
        t3d_tri_sync();
    }
}

static float unpack_normal(uint16_t n, int shift, int bits, float scale) {
    int v = (n >> shift) & ((1 << bits) - 1);
    if (v >= 1 << (bits - 1)) {
        v -= 1 << bits;
    }
    return v / scale;
}

/* 1/sqrt(x) by the bit-level estimate plus one Newton step (about 0.2%
 * error). The VR4300's sqrt.s and div.s cost about 30 cycles each; this is
 * a handful of multiplies, and it runs twice per vertex per picture. */
static inline float fast_rsqrt(float x) {
    union {
        float f;
        uint32_t i;
    } u = {.f = x};

    u.i = 0x5f3759df - (u.i >> 1);
    return u.f * (1.5f - 0.5f * x * u.f * u.f);
}

/* Model-space position and unit normal of every mesh vertex, unpacked once. */
typedef struct {
    float p[3], n[3];
} ReflectVert;

static ReflectVert *reflect_src;
unsigned logo3d_reflect_us; /* last picture's reflection update, for the test ROM */

static void reflect_prepare(void) {
    const unsigned count = sizeof logo_verts / sizeof *logo_verts * 2;
    reflect_src = malloc(count * sizeof *reflect_src);
    const float k = 1.0f / LOGO_SCALE;
    for (unsigned i = 0; i < count; ++i) {
        const T3DVertPacked *pair = &logo_verts[i / 2];
        const int16_t *pos = i & 1 ? pair->posB : pair->posA;
        const uint16_t packed = i & 1 ? pair->normB : pair->normA;
        float n[3] = {unpack_normal(packed, 11, 5, 15.5f), unpack_normal(packed, 5, 6, 31.5f),
                      unpack_normal(packed, 0, 5, 15.5f)};
        const float l = 1.0f / sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2] + 1e-6f);
        reflect_src[i] =
            (ReflectVert){{pos[0] * k, pos[1] * k, pos[2] * k}, {n[0] * l, n[1] * l, n[2] * l}};
    }
}

/* Reflection UVs from the real view direction, so flat faces show gradients
 * and the sky slides across the chrome as the camera moves. World-space
 * reflection r = v - 2 (n.v) n, then the sphere-map projection
 * (rx, -ry) / m with m = 2 |r + (0, 0, 1)|, centred on the map's brightest
 * region (a face looking at the camera samples that centre). */
static inline void set_vertex_uv(int16_t st[2], const ReflectVert *src, float c, float s,
                                 const float shift[3], const float cam[3]) {
    const float *q = src->p, *n = src->n;
    const float v0 = q[0] - cam[0];
    const float v1 = c * q[1] - s * q[2] + shift[1] - cam[1];
    const float v2 = s * q[1] + c * q[2] + shift[2] - cam[2];
    const float n1 = c * n[1] - s * n[2], n2 = s * n[1] + c * n[2];
    const float vl = fast_rsqrt(v0 * v0 + v1 * v1 + v2 * v2 + 1e-6f);
    const float d = 2.0f * (v0 * n[0] + v1 * n1 + v2 * n2) * vl;
    const float r0 = v0 * vl - d * n[0], r1 = v1 * vl - d * n1, r2 = v2 * vl - d * n2 + 1.0f;
    const float inv = 0.5f * fast_rsqrt(r0 * r0 + r1 * r1 + r2 * r2 + 1e-6f);
    const KiLogo3dTune *t = &ki_logo3d_tune;
    st[0] = (int16_t)((r0 * inv * LOGO_CHROME_W * t->reflect_size + t->reflect_s0) * 32.0f);
    st[1] = (int16_t)((-r1 * inv * LOGO_CHROME_H * t->reflect_size + t->reflect_t0) * 32.0f);
}

static void update_reflections(const LogoPose *pose, const float cam[3]) {
    /* Reflections only change when the camera, an object or a setting moves. */
    static LogoPose last;
    static KiLogo3dTune last_tune;
    static bool have_last;
    if (have_last && !memcmp(&last, pose, sizeof last) &&
        !memcmp(&last_tune, &ki_logo3d_tune, sizeof last_tune)) {
        return;
    }
    last = *pose;
    last_tune = ki_logo3d_tune;
    have_last = true;
    for (unsigned o = 0; o < LOGO_OBJECT_COUNT; ++o) {
        if (pose->hidden & (1u << o)) {
            continue;
        }
        const LogoObject *object = &logo_objects[o];
        const float *off = pose->object[o], *p = object->pivot;
        const float c = cosf(off[0]), s = sinf(off[0]);
        const float shift[3] = {0, p[1] + off[1] - (c * p[1] - s * p[2]),
                                p[2] + off[2] - (s * p[1] + c * p[2])};
        /* Skip vertices whose normal faces away from the camera (back caps,
         * far walls): they are culled, so their UVs are never seen. */
        const float *pv = p;
        const float dir[3] = {cam[0] - pv[0], cam[1] - (pv[1] + off[1]), cam[2] - (pv[2] + off[2])};
        const float dn[3] = {dir[0], c * dir[1] + s * dir[2],
                             -s * dir[1] + c * dir[2]}; /* into model space */
        const LogoBatch *first = &logo_batches[object->first_batch];
        const LogoBatch *last_batch = &logo_batches[object->first_batch + object->batch_count - 1];
        for (unsigned i = first->pair; i < last_batch->pair + (last_batch->count + 1u) / 2; ++i) {
            const ReflectVert *a = &reflect_src[2 * i], *b = a + 1;
            if (a->n[0] * dn[0] + a->n[1] * dn[1] + a->n[2] * dn[2] > -0.2f * fabsf(dn[2])) {
                set_vertex_uv(chrome_verts[i].stA, a, c, s, shift, cam);
            }
            if (b->n[0] * dn[0] + b->n[1] * dn[1] + b->n[2] * dn[2] > -0.2f * fabsf(dn[2])) {
                set_vertex_uv(chrome_verts[i].stB, b, c, s, shift, cam);
            }
        }
    }
    data_cache_hit_writeback(chrome_verts, sizeof logo_verts);
}

static void init(void) {
    t3d_init((T3DInitParams){});
    depth = surface_alloc(FMT_RGBA16, 320, 240);
    viewport = t3d_viewport_create();
    t3d_viewport_set_area(&viewport, 0, 0, 320, 240);
    matrices = malloc_uncached(sizeof(T3DMat4FP) * (LOGO_OBJECT_COUNT + 1));
    presents_verts = malloc_uncached(sizeof logo_presents_verts);
    chrome_verts = memalign(16, sizeof logo_verts); /* cached; flushed per picture */
    memcpy(chrome_verts, logo_verts, sizeof logo_verts);
    reflect_prepare();
    memcpy(presents_verts, logo_presents_verts, sizeof logo_presents_verts);
    ready = true;
}

void ki_n64_logo3d_release(void) {
    if (!ready) {
        return;
    }
    rspq_wait();
    t3d_destroy();
    surface_free(&depth);
    free_uncached(matrices);
    free_uncached(presents_verts);
    free(chrome_verts);
    free(reflect_src);
    chrome_verts = NULL;
    reflect_src = NULL;
    matrices = NULL;
    presents_verts = NULL;
    ready = false;
}

static void set_presents_colors(unsigned picture) {
    const uint32_t *colors = logo_presents_colors[picture];
    const float gain = ki_logo3d_tune.presents_gain;
    for (unsigned letter = 0; letter < LOGO_PRESENTS_LETTERS; ++letter) {
        uint32_t c = colors[letter], out = c & 0xFF;
        for (int shift = 24; shift >= 8; shift -= 8) {
            float v = ((c >> shift) & 0xFF) * gain;
            out |= (uint32_t)(v > 255 ? 255 : v) << shift;
        }
        T3DVertPacked *pair = &presents_verts[letter * 2];
        pair[0].rgbaA = pair[0].rgbaB = pair[1].rgbaA = pair[1].rgbaB = out;
    }
}

/* The mirrored texture repeats every two widths. libdragon only accepts
 * offsets in 0..1024 texels, so a large or negative drift is wrapped into
 * one period, which looks identical. */
static float wrap_offset(float offset, int size) {
    const float period = 2.0f * size;
    offset = fmodf(offset, period);
    return offset < 0 ? offset + period : offset;
}

/* Draws the logo and PRESENTS for one picture into the attached surface. */
static void draw_scene(const LogoPose *pose, unsigned picture, T3DViewport *vp) {
    t3d_frame_start();
    t3d_viewport_attach(vp);
    t3d_screen_clear_depth();
    T3DMat4 view;
    float unused_cam[3];
    build_view(pose, &view, unused_cam);
    t3d_viewport_set_projection(vp, LOGO_FOV_Y, LOGO_NEAR, LOGO_FAR);
    t3d_viewport_set_view_matrix(vp, &view);

    const KiLogo3dTune *t = &ki_logo3d_tune;
    /* Faces toward the camera reach full brightness; the sloped sides are
     * brighter above and fall away below, which gives the letters their depth. */
    const uint8_t ambient[4] = {176, 176, 176, 0xFF};
    const uint8_t key[4] = {100, 100, 100, 0xFF};
    const T3DVec3 key_dir = {{0.20f, 0.50f, 0.84f}};
    t3d_light_set_ambient(ambient);
    t3d_light_set_directional(0, key, &key_dir);
    t3d_light_set_count(1);

    /* Chrome: view-dependent reflection (update_reflections), lit by shade. */
    rdpq_sync_pipe();
    rdpq_mode_begin();
    rdpq_set_mode_standard();
    /* Each vertex's alpha picks its surface: 0 is a clean face in the
     * vertex's own colour, 255 a sloped side showing the steel reflection.
     * Cycle 2 applies the colour and the lighting. */
    rdpq_mode_combiner(RDPQ_COMBINER2((TEX0, PRIM, SHADE_ALPHA, PRIM), (0, 0, 0, 1),
                                      (COMBINED, 0, SHADE, 0), (0, 0, 0, 1)));
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_persp(true);
    rdpq_mode_zbuf(true, true);
    rdpq_mode_antialias(AA_REDUCED);
    rdpq_mode_end();
    rdpq_set_prim_color(RGBA32(255, 255, 255, 255));
    surface_t chrome = surface_make((void *)logo_chrome, FMT_RGBA16, LOGO_CHROME_W, LOGO_CHROME_H,
                                    LOGO_CHROME_W * 2);
    rdpq_tex_upload(
        TILE0, &chrome,
        &(rdpq_texparms_t){
            .s = {.repeats = REPEAT_INFINITE,
                  .mirror = MIRROR_REPEAT,
                  .translate = wrap_offset(pose->scroll[0] + picture * t->drift_s, LOGO_CHROME_W)},
            .t = {.repeats = REPEAT_INFINITE,
                  .mirror = MIRROR_REPEAT,
                  .translate = wrap_offset(pose->scroll[1] + picture * t->drift_t, LOGO_CHROME_H)},
        });
    t3d_state_set_drawflags(T3D_FLAG_SHADED | T3D_FLAG_TEXTURED | T3D_FLAG_DEPTH | LOGO_CULL);
    for (unsigned o = 0; o < LOGO_OBJECT_COUNT; ++o) {
        if (pose->hidden & (1u << o)) {
            continue;
        }
        t3d_matrix_push(&matrices[o]);
        draw_object(o);
        t3d_matrix_pop(1);
    }

    /* PRESENTS: flat lettering under the logo with per-letter source colors. */
    t3d_light_set_ambient((const uint8_t[4]){0xFF, 0xFF, 0xFF, 0xFF});
    t3d_light_set_count(0);
    rdpq_sync_pipe();
    rdpq_mode_begin();
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, SHADE), (TEX0, 0, SHADE, 0)));
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_persp(true);
    rdpq_mode_zbuf(false, false);
    rdpq_mode_end();
    surface_t mask = surface_make((void *)logo_presents, FMT_I8, LOGO_PRESENTS_W, LOGO_PRESENTS_H,
                                  LOGO_PRESENTS_W);
    rdpq_tex_upload(TILE0, &mask, NULL);
    t3d_state_set_drawflags(T3D_FLAG_SHADED | T3D_FLAG_TEXTURED);
    t3d_matrix_push(&matrices[LOGO_OBJECT_COUNT]);
    t3d_vert_load(presents_verts, 0, LOGO_PRESENTS_LETTERS * 4);
    for (unsigned letter = 0; letter < LOGO_PRESENTS_LETTERS; ++letter) {
        const unsigned v = letter * 4;
        t3d_tri_draw(v, v + 1, v + 2);
        t3d_tri_draw(v, v + 2, v + 3);
    }
    t3d_tri_sync();
    t3d_matrix_pop(1);
}

void ki_n64_logo3d_draw(surface_t *target, unsigned picture) {
    if (picture >= KI_LOGO3D_FRAMES) {
        picture = KI_LOGO3D_FRAMES - 1;
    }
    if (!ready) {
        init();
    }
    const LogoPose *pose = &logo_poses[picture];

    /* Per-picture state shared by every pass. */
    for (unsigned o = 0; o < LOGO_OBJECT_COUNT; ++o) {
        build_model(&logo_objects[o], pose->object[o], &matrices[o]);
    }
    t3d_mat4_to_fixed(&matrices[LOGO_OBJECT_COUNT], &(T3DMat4){{{1.0f / LOGO_SCALE, 0, 0, 0},
                                                                {0, 1.0f / LOGO_SCALE, 0, 0},
                                                                {0, 0, 1.0f / LOGO_SCALE, 0},
                                                                {0, 0, 0, 1}}});
    set_presents_colors(picture);
    {
        T3DMat4 view;
        float cam[3];
        build_view(pose, &view, cam);
        const uint64_t t0 = get_ticks();
        update_reflections(pose, cam);
        logo3d_reflect_us = TIMER_MICROS(get_ticks() - t0);
    }

    rdpq_attach_clear(target, &depth);
    draw_scene(pose, picture, &viewport);
    rdpq_detach_wait();
}
