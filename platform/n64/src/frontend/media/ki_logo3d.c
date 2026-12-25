#include <math.h>
#include <string.h>
#include <malloc.h>
#include <libdragon.h>
#include <t3d/t3d.h>
#include <t3d/t3dmath.h>
#include "ki_logo3d.h"
#include "ki_logo3d_data.h"

/* Generated data (ki_logo3d_data.h, build_ki_data.py) supplies the logo
 * meshes, one designed pose per source picture (camera, each part's turn and
 * scale, the burst's strength), the chrome's reflection map and the burst's
 * falloff texture.
 *
 * Chrome: per-vertex reflections of the view (computed on the CPU per
 * picture, as in scene 76) into a greyscale sky sphere map, coloured deep
 * blue to white by the combiner and shaded by the lighting. A soft cyan halo comes from the logo
 * rendered greyscale at half resolution, halved twice and blended toward
 * cyan by its brightness (blending, unlike adding, cannot overflow). The
 * burst of light is a soft quad blended toward cyan. Both are drawn first
 * and the logo over them, so the glow sits behind the chrome. */

static bool ready;
static surface_t depth;
static T3DViewport viewport;
static T3DMat4FP *matrices; /* one per part, rebuilt per picture */
static rspq_block_t *object_blocks[KI_OBJECT_COUNT];

static uint8_t scale8(float v) {
    return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v;
}

static float cam_pos[3];            /* world, set by build_view */
static T3DVertPacked *chrome_verts; /* RAM copy of ki_verts: reflection UVs rewritten per picture */
static float part_l[KI_OBJECT_COUNT][3][3],
    part_t[KI_OBJECT_COUNT][3];             /* model units to world, rows */
static float part_r[KI_OBJECT_COUNT][3][3]; /* rotation only, for normals */

static void mat3_mul(float out[3][3], const float a[3][3], const float b[3][3]) {
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            out[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
        }
    }
}

/* Same camera convention as the other scenes: R = Rz(roll) Rx(pitch) Ry(yaw),
 * orbiting (tx, ty, 0) at a distance. */
static void build_view(const float *cam, T3DMat4 *view) {
    const float cy = cosf(cam[0]), sy = sinf(cam[0]);
    const float cp = cosf(cam[1]), sp = sinf(cam[1]);
    const float cr = cosf(cam[2]), sr = sinf(cam[2]);
    const float ry[3][3] = {{cy, 0, sy}, {0, 1, 0}, {-sy, 0, cy}};
    const float rx[3][3] = {{1, 0, 0}, {0, cp, -sp}, {0, sp, cp}};
    const float rz[3][3] = {{cr, -sr, 0}, {sr, cr, 0}, {0, 0, 1}};
    float a[3][3], r[3][3];
    mat3_mul(a, rx, ry);
    mat3_mul(r, rz, a);
    const float d = cam[3];
    const float pos[3] = {cam[4] + r[2][0] * d, cam[5] + r[2][1] * d, r[2][2] * d};
    cam_pos[0] = pos[0];
    cam_pos[1] = pos[1];
    cam_pos[2] = pos[2];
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

/* Part o: tipped back by tip about a horizontal axis through its pivot
 * (90 degrees is edge-on), rolled by roll about the view axis, and scaled
 * by s, in model units (KI_SCALE per world unit):
 * world = (p + s Rz(roll) Rx(-tip) (v - p)) / KI_SCALE + (dx, 0, 0).
 * Column-major. */
static void build_part(unsigned o, float tip, float roll, float s, float dx, T3DMat4FP *out) {
    const float *p = ki_objects[o].pivot;
    const float k = 1.0f / KI_SCALE;
    const float ct = cosf(tip), st = sinf(tip), cr = cosf(roll), sr = sinf(roll);
    /* Rz(roll) * Rx(-tip), rows, times the scale. */
    const float l[3][3] = {
        {cr * s, -sr * ct * s, -sr * st * s},
        {sr * s, cr * ct * s, cr * st * s},
        {0, -st * s, ct * s},
    };
    T3DMat4 m;
    for (int col = 0; col < 3; ++col) {
        for (int row = 0; row < 3; ++row) {
            m.m[col][row] = l[row][col] * k;
        }
        m.m[col][3] = 0;
    }
    for (int row = 0; row < 3; ++row) {
        m.m[3][row] = (p[row] - (l[row][0] * p[0] + l[row][1] * p[1] + l[row][2] * p[2])) * k;
    }
    m.m[3][0] += dx; /* world units: the K and I slide apart as the camera pulls back */
    /* Kept in floats for the reflections. */
    const float inv_s = s > 1e-4f ? 1.0f / s : 0.0f;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            part_l[o][row][col] = l[row][col] * k;
            part_r[o][row][col] = l[row][col] * inv_s;
        }
        part_t[o][row] = m.m[3][row];
    }
    m.m[3][3] = 1;
    t3d_mat4_to_fixed(out, &m);
}

static void record_object(unsigned o) {
    const KiObject *object = &ki_objects[o];
    for (unsigned b = object->first_batch; b < object->first_batch + object->batch_count; ++b) {
        const KiBatch *batch = &ki_batches[b];
        t3d_vert_load(&chrome_verts[batch->pair], 0, batch->count);
        const uint8_t *tri = &ki_indices[batch->first_index];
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

/* 1/sqrt(x): bit-level estimate plus one Newton step (about 0.2% error), a
 * handful of multiplies against ~30 cycles each for sqrt.s and div.s. */
static inline float fast_rsqrt(float x) {
    union {
        float f;
        uint32_t i;
    } u = {.f = x};

    u.i = 0x5f3759df - (u.i >> 1);
    return u.f * (1.5f - 0.5f * x * u.f * u.f);
}

/* Reflections are magnified (as scene 76's are): from the final camera the
 * view direction barely changes across a face, and the source's faces show
 * whole bands of cloud sliding across them. Texels per picture of drift. */
#define REFLECT_GAIN 3.0f
#define REFLECT_SWAY 6.0f   /* texels */
static float reflect_drift; /* texels, applied as the map's offset */
/* The glow eases in as the last letters finish sliding out. */
#define GLOW_FADE 3

/* Model-space position and unit normal of every vertex, unpacked once. */
typedef struct {
    float p[3], n[3];
} ReflectVert;

static ReflectVert *reflect_src;
unsigned kilogo_reflect_us; /* last picture's reflection update, for the test ROM */

static void reflect_prepare(void) {
    const unsigned count = sizeof ki_verts / sizeof *ki_verts * 2;
    reflect_src = malloc(count * sizeof *reflect_src);
    for (unsigned i = 0; i < count; ++i) {
        const T3DVertPacked *pair = &ki_verts[i / 2];
        const int16_t *pos = i & 1 ? pair->posB : pair->posA;
        const uint16_t packed = i & 1 ? pair->normB : pair->normA;
        float n[3] = {unpack_normal(packed, 11, 5, 15.5f), unpack_normal(packed, 5, 6, 31.5f),
                      unpack_normal(packed, 0, 5, 15.5f)};
        const float l = fast_rsqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2] + 1e-6f);
        reflect_src[i] = (ReflectVert){{pos[0], pos[1], pos[2]}, {n[0] * l, n[1] * l, n[2] * l}};
    }
}

/* Chrome, as in scene 76: each vertex's reflection of the real view
 * direction, r = v - 2 (n.v) n in world space, looked up in the sphere map
 * at (rx, -ry) / (2 |r + (0, 0, 1)|) around its centre. Flat faces show
 * gradients and the clouds slide across the letters as they turn. Only
 * vertices facing the camera are updated (the rest are culled). */
static void update_reflections(const KiPose *pose) {
    /* Reflections change only when the camera turns or moves or the K or
     * the I turns: from picture 64 the camera has stopped and both face
     * front, so they are kept (their small sideways slide barely changes
     * what they reflect). The sky's drift is a texture offset instead. */
    static float last[6 + 4];
    static bool have_last;
    float key[6 + 4];
    memcpy(key, pose->cam, sizeof pose->cam);
    key[6] = pose->tip[0];
    key[7] = pose->tip[1];
    key[8] = pose->roll[0];
    key[9] = pose->roll[1];
    if (have_last && !memcmp(key, last, sizeof key)) {
        kilogo_reflect_us = 0;
        return;
    }
    memcpy(last, key, sizeof key);
    have_last = true;
    const uint64_t t0 = get_ticks();
    for (unsigned o = 0; o < KI_ILLER_FIRST;
         ++o) { /* the K and the I; the words keep fixed UVs (see init) */
        if (pose->scale[o] < 0.01f) {
            continue;
        }
        const float (*L)[3] = part_l[o], (*R)[3] = part_r[o], *T = part_t[o];
        const KiBatch *first = &ki_batches[ki_objects[o].first_batch];
        const KiBatch *end = &ki_batches[ki_objects[o].first_batch + ki_objects[o].batch_count - 1];
        for (unsigned i = 2u * first->pair; i < 2u * end->pair + end->count; ++i) {
            const ReflectVert *src = &reflect_src[i];
            const float *q = src->p, *nn = src->n;
            const float n0 = R[0][0] * nn[0] + R[0][1] * nn[1] + R[0][2] * nn[2];
            const float n1 = R[1][0] * nn[0] + R[1][1] * nn[1] + R[1][2] * nn[2];
            const float n2 = R[2][0] * nn[0] + R[2][1] * nn[1] + R[2][2] * nn[2];
            const float v0 = L[0][0] * q[0] + L[0][1] * q[1] + L[0][2] * q[2] + T[0] - cam_pos[0];
            const float v1 = L[1][0] * q[0] + L[1][1] * q[1] + L[1][2] * q[2] + T[1] - cam_pos[1];
            const float v2 = L[2][0] * q[0] + L[2][1] * q[1] + L[2][2] * q[2] + T[2] - cam_pos[2];
            const float nv = v0 * n0 + v1 * n1 + v2 * n2;
            if (nv > 0) {
                continue; /* turned away from the camera */
            }
            const float vl = fast_rsqrt(v0 * v0 + v1 * v1 + v2 * v2 + 1e-6f);
            const float d = 2.0f * nv * vl;
            const float r0 = v0 * vl - d * n0, r1 = v1 * vl - d * n1, r2 = v2 * vl - d * n2 + 1.0f;
            const float inv = 0.5f * fast_rsqrt(r0 * r0 + r1 * r1 + r2 * r2 + 1e-6f);
            T3DVertPacked *pair = &chrome_verts[i / 2];
            int16_t *st = i & 1 ? pair->stB : pair->stA;
            st[0] = (int16_t)((r0 * inv * KI_ENV * REFLECT_GAIN + KI_ENV * 0.5f) * 32.0f);
            st[1] = (int16_t)((-r1 * inv * KI_ENV * REFLECT_GAIN + KI_ENV * 0.5f) * 32.0f);
        }
    }
    data_cache_hit_writeback(chrome_verts, sizeof ki_verts);
    kilogo_reflect_us = TIMER_MICROS(get_ticks() - t0);
}

/* The parts' commands never change: recorded once as rspq blocks. Each word
 * is clipped at its capital's right edge, so it slides out of the letter
 * (the camera is at its final framing then: one world unit per pixel, at
 * the given screen scale). */
static void draw_parts(const KiPose *pose, float screen_scale) {
    const int w = (int)(320 * screen_scale), h = (int)(240 * screen_scale);
    for (unsigned o = 0; o < KI_OBJECT_COUNT; ++o) {
        if (pose->scale[o] < 0.01f) {
            continue;
        }
        if (o == KI_ILLER_FIRST || o == KI_NSTINCT_FIRST) {
            const float edge = pose->clip[o == KI_ILLER_FIRST ? 0 : 1];
            rdpq_set_scissor((int)ceilf(edge * screen_scale), 0, w, h);
        }
        if (!object_blocks[o]) {
            rspq_block_begin();
            record_object(o);
            object_blocks[o] = rspq_block_end();
        }
        t3d_matrix_push(&matrices[o]);
        rspq_block_run(object_blocks[o]);
        t3d_matrix_pop(1);
    }
    rdpq_set_scissor(0, 0, w, h);
}

static void init(void) {
    t3d_init((T3DInitParams){});
    depth = surface_alloc(FMT_RGBA16, 320, 240);
    viewport = t3d_viewport_create();
    t3d_viewport_set_area(&viewport, 0, 0, 320, 240);
    matrices = malloc_uncached(sizeof(T3DMat4FP) * KI_OBJECT_COUNT);
    chrome_verts = memalign(16, sizeof ki_verts); /* cached; flushed per picture */
    memcpy(chrome_verts, ki_verts, sizeof ki_verts);
    reflect_prepare();
    { /* The words are small and never turn: their reflection UVs are set
       * once, from their normals as seen straight on. */
        const unsigned first = 2 * ki_batches[ki_objects[KI_ILLER_FIRST].first_batch].pair;
        for (unsigned i = first; i < sizeof ki_verts / sizeof *ki_verts * 2; ++i) {
            const float *n = reflect_src[i].n;
            T3DVertPacked *pair = &chrome_verts[i / 2];
            int16_t *st = i & 1 ? pair->stB : pair->stA;
            st[0] = (int16_t)((n[0] * 0.35f * KI_ENV + KI_ENV * 0.5f) * 32.0f);
            st[1] = (int16_t)((-n[1] * 0.35f * KI_ENV + KI_ENV * 0.5f) * 32.0f);
        }
        data_cache_hit_writeback(chrome_verts, sizeof ki_verts);
    }
    ready = true;
}

void ki_n64_kilogo_release(void) {
    if (!ready) {
        return;
    }
    rspq_wait();
    for (unsigned o = 0; o < KI_OBJECT_COUNT; ++o) {
        if (object_blocks[o]) {
            rspq_block_free(object_blocks[o]);
        }
        object_blocks[o] = NULL;
    }
    t3d_destroy();
    surface_free(&depth);
    free_uncached(matrices);
    free(chrome_verts);
    free(reflect_src);
    ready = false;
}

static void begin_view(const KiPose *pose, T3DViewport *vp) {
    /* tiny3d uploads the camera when the viewport is attached: set it first. */
    T3DMat4 view;
    build_view(pose->cam, &view);
    t3d_viewport_set_projection(vp, KI_FOV_Y, KI_NEAR, KI_FAR);
    t3d_viewport_set_view_matrix(vp, &view);
    t3d_frame_start();
    t3d_viewport_attach(vp);
    t3d_screen_clear_depth();
}

/* The logo in chrome: the reflection map, picked by each vertex's normal in
 * view space, times a cool lit shade. */
static void draw_chrome(const KiPose *pose, unsigned picture) {
    /* Lit from the right, as in the source: the slopes facing the K's notch
     * (the arm's underside, the leg's top) and the right-hand sides catch
     * the light; the opposite slopes fall darker. */
    static const uint8_t ambient[4] = {185, 190, 205, 0xFF};
    static const uint8_t key[4] = {235, 240, 255, 0xFF};
    const T3DVec3 key_dir = {{0.75f, 0.05f, 0.66f}};
    t3d_light_set_ambient(ambient);
    t3d_light_set_directional(0, key, &key_dir);
    t3d_light_set_count(1);
    static const uint8_t dark[3] = {KI_CHROME_DARK}, light[3] = {KI_CHROME_LIGHT};
    rdpq_sync_pipe();
    rdpq_mode_begin();
    rdpq_set_mode_standard();
    /* The sphere map's grey picks between deep blue and white, then the
     * lighting shades it. */
    rdpq_mode_combiner(RDPQ_COMBINER2((ENV, PRIM, TEX0, PRIM), (0, 0, 0, 1),
                                      (COMBINED, 0, SHADE, 0), (0, 0, 0, 1)));
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_persp(true);
    rdpq_mode_zbuf(true, true);
    rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
    rdpq_mode_end();
    /* In the source the glow runs over the letters: lit in the hold, white-hot
     * in the burst. */
    const float hot = picture < KI_GLOW_FROM
                          ? 0.0f
                          : ki_glow_heat[picture - KI_GLOW_FROM] / 255.0f *
                                fminf(1.0f, (picture - KI_GLOW_FROM + 1) / (float)GLOW_FADE);
    /* Lit, the faces deepen to a saturated azure and their highlights go
     * white, so they keep their contrast; only the burst washes them out. */
    const float lit = fminf(hot / 0.53f, 1.0f), wash = fmaxf((hot - 0.53f) / 0.47f, 0.0f);
    static const uint8_t azure[3] = {26, 112, 236}, washed[3] = {150, 236, 245},
                         white[3] = {240, 255, 252};
    float face[3], shine[3];
    for (int i = 0; i < 3; ++i) {
        face[i] = dark[i] + (azure[i] - dark[i]) * lit;
        face[i] += (washed[i] - face[i]) * wash;
        shine[i] = light[i] + (white[i] - light[i]) * lit;
    }
    rdpq_set_prim_color(RGBA32(scale8(face[0]), scale8(face[1]), scale8(face[2]), 255));
    rdpq_set_env_color(RGBA32(scale8(shine[0]), scale8(shine[1]), scale8(shine[2]), 255));
    surface_t env = surface_make((void *)ki_env, FMT_I8, KI_ENV, KI_ENV, KI_ENV);
    rdpq_tex_upload(
        TILE0, &env,
        &(rdpq_texparms_t){
            .s = {.repeats = REPEAT_INFINITE, .mirror = MIRROR_REPEAT, .translate = reflect_drift},
            .t = {.repeats = REPEAT_INFINITE, .mirror = MIRROR_REPEAT}});
    t3d_state_set_drawflags(T3D_FLAG_SHADED | T3D_FLAG_TEXTURED | T3D_FLAG_DEPTH |
                            T3D_FLAG_CULL_BACK);
    draw_parts(pose, 1.0f);
}

/* The source's glow around the finished logo, on the black background and
 * behind the chrome: its wide light, then the light hugging the letters. */
static void draw_glow(unsigned picture) {
    if (picture < KI_GLOW_FROM) {
        return;
    }
    const unsigned g = picture - KI_GLOW_FROM;
    const float fade = fminf(1.0f, (g + 1) / (float)GLOW_FADE);
    const uint8_t *c = ki_glow_colour[g];
    rdpq_sync_pipe();
    rdpq_set_mode_standard();
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    /* Brightness picks between the faint and the bright colour. */
    rdpq_mode_combiner(RDPQ_COMBINER1((ENV, PRIM, TEX0, PRIM), (TEX0, 0, PRIM, 0)));
    rdpq_set_prim_color(RGBA32(c[0], c[2], c[4], scale8(255 * fade)));
    rdpq_set_env_color(RGBA32(c[1], c[3], c[5], 255));
    surface_t wide = surface_make((void *)ki_glow_wide[g], FMT_I8, KI_GLOW_W, KI_GLOW_H, KI_GLOW_W);
    rdpq_tex_blit(&wide, 0, 0,
                  &(rdpq_blitparms_t){.scale_x = 320.0f / KI_GLOW_W,
                                      .scale_y = 240.0f / KI_GLOW_H,
                                      .filtering = true});
    const float hug = ki_glow_strength[g] / 255.0f * fade;
    if (hug > 0.01f) {
        rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, PRIM), (TEX0, 0, PRIM, 0)));
        rdpq_set_prim_color(RGBA32(c[1], c[3], c[5], scale8(255 * hug)));
        surface_t tight = surface_make((void *)ki_glow_hug, FMT_I8, KI_HUG_W, KI_HUG_H, KI_HUG_W);
        rdpq_tex_blit(&tight, KI_HUG_X, KI_HUG_Y,
                      &(rdpq_blitparms_t){
                          .scale_x = KI_HUG_SCALE_X, .scale_y = KI_HUG_SCALE_Y, .filtering = true});
    }
}

void ki_n64_kilogo_draw(surface_t *target, unsigned picture) {
    if (picture >= KI_LOGO_PICTURES) {
        picture = KI_LOGO_PICTURES - 1;
    }
    if (!ready) {
        init();
    }
    const KiPose *pose = &ki_poses[picture];
    for (unsigned o = 0; o < KI_OBJECT_COUNT; ++o) {
        build_part(o, pose->tip[o], pose->roll[o], pose->scale[o], pose->dx[o], &matrices[o]);
    }
    { /* The camera position for the reflections. */
        T3DMat4 view;
        build_view(pose->cam, &view);
    }
    update_reflections(pose);
    /* A gentle sway of the sky, not a steady slide, which carried the
     * settled logo onto the map's white sky by the end. */
    reflect_drift =
        REFLECT_SWAY *
        (1.0f + sinf(picture * 0.07f)); /* kept positive: rdpq rejects negative tile offsets */

    rdpq_attach_clear(target, &depth);
    draw_glow(picture);
    begin_view(pose, &viewport);
    draw_chrome(pose, picture);
    rdpq_detach_wait();
}
