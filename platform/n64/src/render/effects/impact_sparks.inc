#include "impact_sparks.h"
#include "impact_spark_runs.h"

#include <libdragon.h>

enum {
    SPARK_TEXTURE_EDGE = 32,
    SPARK_SOURCE_WIDTH = 40,
    SPARK_SOURCE_HEIGHT = 39,
    SPARK_LAST_SIZE = 160,
    SPARK_FADES = 16,
    SPARK_WIDTH = 320,
    SPARK_HEIGHT = 240,
    SPARK_COLOR = 7,
    SPARK_PALETTE_STAMPS = KI_PARTICLES / 2,
    SPARK_REPLAY_OFFSET =
        (KI_N64_SPARK_SCRATCH_BYTES + KI_N64_SPARK_ALIGNMENT - 1) & ~(KI_N64_SPARK_ALIGNMENT - 1),
};

typedef struct {
    int x, y, width, height;
    unsigned fade;
} SparkStamp;

typedef struct {
    uint16_t step, first, past, uv;
} SparkAxis;

typedef struct {
    const KiParticle *particle;
    int32_t point[3];
    unsigned slot;
} SparkReplay;

static surface_t spark_texture;
static SparkStamp *spark_stamps;
static SparkReplay *spark_replay;
static unsigned spark_count;
static KiSparkRun spark_run;
static unsigned spark_run_palette;
/* Palette -1 owns the original blue atlas. */
static int spark_atlas_palette;
static SparkAxis *spark_axis_x, *spark_axis_y;
static unsigned spark_alpha[SPARK_FADES], spark_white[SPARK_FADES];
static unsigned spark_palette_alpha[SPARK_FADES];

_Static_assert(KI_PARTICLES * (sizeof(SparkStamp) + 16) + 15 + SPARK_FADES * 16 + 24 <=
                   KI_N64_SPARK_SCRATCH_BYTES,
               "Blue spark commands fit the command storage");
_Static_assert(KI_PARTICLES * sizeof(SparkStamp) + SPARK_PALETTE_STAMPS * 32 + 15 + 16 <=
                   KI_N64_SPARK_SCRATCH_BYTES,
               "Palette spark commands fit even when the fade changes on each stamp");
_Static_assert(SPARK_REPLAY_OFFSET + KI_N64_SPARK_RUN_MIN * sizeof(SparkReplay) <=
                   KI_N64_SPARK_ADAPTIVE_SCRATCH_BYTES,
               "Deferred sprites fit after the command storage");

static void spark_trim(const uint32_t *art, unsigned edges[4]) {
    unsigned total = 0;
    for (unsigned i = 0; i < SPARK_TEXTURE_EDGE * SPARK_TEXTURE_EDGE; ++i) {
        total += art[i] & 255u;
    }
    unsigned left = 0, top = 0, right = SPARK_TEXTURE_EDGE, bottom = SPARK_TEXTURE_EDGE;
    unsigned lost = 0;
    while (right - left > 6 && bottom - top > 6) {
        unsigned opacity[4] = {0};
        for (unsigned y = top; y < bottom; ++y) {
            opacity[0] += art[y * SPARK_TEXTURE_EDGE + left] & 255u;
            opacity[2] += art[y * SPARK_TEXTURE_EDGE + right - 1] & 255u;
        }
        for (unsigned x = left; x < right; ++x) {
            opacity[1] += art[top * SPARK_TEXTURE_EDGE + x] & 255u;
            opacity[3] += art[(bottom - 1) * SPARK_TEXTURE_EDGE + x] & 255u;
        }
        unsigned least = 0;
        for (unsigned i = 1; i < 4; ++i) {
            if (opacity[i] < opacity[least]) {
                least = i;
            }
        }
        if ((lost + opacity[least]) * 100 > total * 24) {
            break;
        }
        lost += opacity[least];
        switch (least) {
        case 0:
            ++left;
            break;
        case 1:
            ++top;
            break;
        case 2:
            --right;
            break;
        case 3:
            --bottom;
            break;
        }
    }
    edges[0] = left;
    edges[1] = top;
    edges[2] = right;
    edges[3] = bottom;
}

static void spark_build_axes(SparkAxis *axes, const unsigned edges[4]) {
    for (unsigned axis = 0; axis < 2; ++axis) {
        for (unsigned size = 1; size <= SPARK_LAST_SIZE; ++size) {
            unsigned step = 32768 / size;
            unsigned first = size * edges[axis] / SPARK_TEXTURE_EDGE;
            unsigned past = (size * edges[2 + axis] + SPARK_TEXTURE_EDGE - 1) / SPARK_TEXTURE_EDGE;
            axes[axis * (SPARK_LAST_SIZE + 1) + size] =
                (SparkAxis){step, first, past, (first * step) >> 5};
        }
    }
}

static void spark_fade_palette(void) {
    unsigned blue[SPARK_FADES] = {0}, white[SPARK_FADES] = {0};
    for (unsigned f = 0; f < SPARK_FADES; ++f) {
        for (unsigned y = 0; y < SPARK_SOURCE_HEIGHT; ++y) {
            for (unsigned x = 0; x < SPARK_SOURCE_WIDTH; ++x) {
                unsigned index = projectile_impact.index[y][x];
                if (index != 255) {
                    unsigned color = particle_palette[SPARK_COLOR][16 + (index >> 1) - f] & 32767;
                    blue[f] += color >> 10;
                    white[f] += (color & 31) + ((color >> 5) & 31);
                }
            }
        }
    }
    for (unsigned f = 0; f < SPARK_FADES; ++f) {
        spark_alpha[f] = blue[0] ? 255 * blue[f] / blue[0] : 0;
        unsigned w =
            (blue[f] && white[0]) ? (unsigned)(255.0 * white[f] / white[0] * blue[0] / blue[f]) : 0;
        spark_white[f] = w > 255 ? 255 : w;
    }
}

static void spark_make_blue_texture(void) {
    uint32_t *art = spark_texture.buffer;
    for (unsigned y = 0; y < SPARK_TEXTURE_EDGE; ++y) {
        for (unsigned x = 0; x < SPARK_TEXTURE_EDGE; ++x) {
            unsigned sx = (2 * x + 1) * SPARK_SOURCE_WIDTH / (2 * SPARK_TEXTURE_EDGE);
            unsigned sy = SPARK_SOURCE_HEIGHT - 1 -
                          (2 * y + 1) * SPARK_SOURCE_HEIGHT / (2 * SPARK_TEXTURE_EDGE);
            unsigned index = projectile_impact.index[sy][sx];
            unsigned color =
                index == 255 ? 0 : particle_palette[SPARK_COLOR][16 + (index >> 1)] & 32767;
            unsigned red = (color & 31) * 255 / 31;
            unsigned green = ((color >> 5) & 31) * 255 / 31;
            unsigned blue = (color >> 10) * 255 / 31;
            unsigned alpha = blue * 4 / 5;
            unsigned core = (red > green ? red : green) * 4;
            if (alpha < core) {
                alpha = core;
            }
            if (alpha > 255) {
                alpha = 255;
            }
            red *= 3;
            green *= 3;
            art[y * SPARK_TEXTURE_EDGE + x] = ((red > 255 ? 255 : red) << 24) |
                                              ((green > 255 ? 255 : green) << 16) | 0xff00 | alpha;
        }
    }
    if (spark_axis_x) {
        unsigned edges[4];
        spark_trim(art, edges);
        spark_build_axes(spark_axis_x, edges);
    }
    data_cache_hit_writeback(art, KI_N64_SPARK_TEXTURE_BYTES);
    spark_atlas_palette = -1;
}

void ki_n64_prepare_spark_texture(void *texture_storage, size_t texture_bytes, void *scratch,
                                  size_t scratch_bytes) {
    spark_stamps = NULL;
    spark_replay = NULL;
    spark_axis_x = spark_axis_y = NULL;
    spark_count = 0;
    spark_run = KI_SPARK_RUN_NONE;

    _Static_assert(SPARK_TEXTURE_EDGE * SPARK_TEXTURE_EDGE * sizeof(uint32_t) ==
                       KI_N64_SPARK_TEXTURE_BYTES,
                   "Spark texture capacity");
    _Static_assert(KI_N64_SPARK_TEXTURE_BYTES + 2 * (SPARK_LAST_SIZE + 1) * sizeof(SparkAxis) ==
                       KI_N64_SPARK_TEXTURE_AXES_BYTES,
                   "Spark texture and axes capacity");
    if (!texture_storage || !scratch || texture_bytes < KI_N64_SPARK_TEXTURE_BYTES ||
        scratch_bytes < KI_N64_SPARK_SCRATCH_BYTES ||
        (((uintptr_t)texture_storage | (uintptr_t)scratch) & (KI_N64_SPARK_ALIGNMENT - 1)) ||
        !projectile_impact.loaded) {
        return;
    }
    spark_texture =
        surface_make_linear(texture_storage, FMT_RGBA32, SPARK_TEXTURE_EDGE, SPARK_TEXTURE_EDGE);
    if (texture_bytes >= KI_N64_SPARK_TEXTURE_AXES_BYTES) {
        spark_axis_x = (void *)((uint8_t *)texture_storage + KI_N64_SPARK_TEXTURE_BYTES);
        spark_axis_y = spark_axis_x + SPARK_LAST_SIZE + 1;
        if (scratch_bytes >= KI_N64_SPARK_ADAPTIVE_SCRATCH_BYTES) {
            spark_replay = (void *)((uint8_t *)scratch + SPARK_REPLAY_OFFSET);
        }
    }
    spark_fade_palette();
    spark_make_blue_texture();
    spark_stamps = scratch;
}

#include "impact_sparks_palette.inc"

/* Point-sampled derivatives match libdragon, including the original origin
 * for rectangles clipped at the upper or left edge. */
static uint64_t *spark_emit_rectangle(uint64_t *cmd, const SparkStamp *stamp) {
    SparkAxis x_axis = spark_axis_x[stamp->width], y_axis = spark_axis_y[stamp->height];
    int x = stamp->x + x_axis.first, y = stamp->y + y_axis.first;
    int right = stamp->x + x_axis.past, bottom = stamp->y + y_axis.past;
    if (right <= 0 || bottom <= 0 || x >= SPARK_WIDTH || y >= SPARK_HEIGHT || right <= x ||
        bottom <= y) {
        return cmd;
    }
    int u = x < 0 ? -((stamp->x * x_axis.step) >> 5) : x_axis.uv;
    int v = y < 0 ? -((stamp->y * y_axis.step) >> 5) : y_axis.uv;
    uint32_t last = 0xe4000000u | ((unsigned)right * 4 << 12) | (unsigned)bottom * 4;
    uint32_t first = ((x < 0 ? 0u : (unsigned)x * 4) << 12) | (y < 0 ? 0u : (unsigned)y * 4);
    *cmd++ = ((uint64_t)last << 32) | first;
    *cmd++ = ((uint64_t)(uint16_t)u << 48) | ((uint64_t)(uint16_t)v << 32) |
             ((uint32_t)x_axis.step << 16) | y_axis.step;
    return cmd;
}

static uint32_t spark_fade_color(unsigned fade, bool blue) {
    if (!blue) {
        return UINT32_C(0xffffff00) | spark_palette_alpha[fade];
    }
    unsigned w = spark_white[fade];
    return (w << 24) | (w << 16) | 0xff00 | spark_alpha[fade];
}

static uint64_t *spark_emit_fade(uint64_t *cmd, unsigned fade, bool blue) {
    *cmd++ = UINT64_C(0xe700000000000000); /* PIPE_SYNC */
    *cmd++ = UINT64_C(0xfa00000000000000) | spark_fade_color(fade, blue);
    return cmd;
}

static void spark_emit_cropped(unsigned fades, bool blue) {
    uint64_t *begin =
        (uint64_t *)(((uintptr_t)(spark_stamps + KI_PARTICLES) + 15) & ~(uintptr_t)15);
    uint64_t *cmd = begin;
    *cmd++ = UINT64_C(0xe800000000000000); /* TILE_SYNC */
    if (blue) {
        /* Retain the existing fade ordering for the blue artwork. */
        for (int f = SPARK_FADES - 1; f >= 0; --f) {
            if (!(fades & (1u << f))) {
                continue;
            }
            cmd = spark_emit_fade(cmd, f, true);
            for (unsigned i = 0; i < spark_count; ++i) {
                const SparkStamp *stamp = &spark_stamps[i];
                if (stamp->fade == (unsigned)f) {
                    cmd = spark_emit_rectangle(cmd, stamp);
                }
            }
        }
    } else {
        unsigned previous = SPARK_FADES;
        for (unsigned i = 0; i < spark_count; ++i) {
            const SparkStamp *stamp = &spark_stamps[i];
            if (stamp->fade != previous) {
                previous = stamp->fade;
                cmd = spark_emit_fade(cmd, previous, false);
            }
            cmd = spark_emit_rectangle(cmd, stamp);
        }
    }
    *cmd++ = UINT64_C(0xe700000000000000); /* PIPE_SYNC */
    int bytes = (cmd - begin) * sizeof(*begin);
    data_cache_hit_writeback(begin, bytes);
    rdpq_exec(begin, bytes);
}

static void spark_draw_rectangle(const SparkStamp *stamp) {
    rdpq_texture_rectangle_scaled(TILE0, stamp->x, stamp->y, stamp->x + stamp->width,
                                  stamp->y + stamp->height, 0, 0, SPARK_TEXTURE_EDGE,
                                  SPARK_TEXTURE_EDGE);
}

static void spark_render(uint16_t *pixels, bool blue) {
    int left = SPARK_WIDTH, right = 0, top = SPARK_HEIGHT, bottom = 0;
    unsigned fades = 0;
    bool cropped = spark_axis_x && spark_count >= 6;
    for (unsigned i = 0; i < spark_count; ++i) {
        const SparkStamp *stamp = &spark_stamps[i];
        if (stamp->x < left) {
            left = stamp->x;
        }
        if (stamp->x + stamp->width > right) {
            right = stamp->x + stamp->width;
        }
        if (stamp->y < top) {
            top = stamp->y;
        }
        if (stamp->y + stamp->height > bottom) {
            bottom = stamp->y + stamp->height;
        }
        fades |= 1u << stamp->fade;
        cropped = cropped && stamp->width <= SPARK_LAST_SIZE && stamp->height <= SPARK_LAST_SIZE;
    }
    left = left < 0 ? 0 : left & ~7;
    right = right > SPARK_WIDTH ? SPARK_WIDTH : (right + 7) & ~7;
    top = top < 0 ? 0 : top;
    bottom = bottom > SPARK_HEIGHT ? SPARK_HEIGHT : bottom;
    for (int y = top; y < bottom; ++y) {
        data_cache_hit_writeback_invalidate(pixels + y * SPARK_WIDTH + left, (right - left) * 2);
    }
    rdpq_attach(projection_surface, NULL);
    rdpq_mode_push();
    rdpq_set_mode_standard();
    rdpq_mode_antialias(AA_NONE);
    rdpq_mode_filter(FILTER_POINT);
    rdpq_mode_dithering(DITHER_NONE_NONE);
    if (blue) {
        rdpq_mode_combiner(RDPQ_COMBINER1((PRIM, ENV, TEX0, ENV), (TEX0, 0, PRIM, 0)));
        rdpq_set_prim_color(RGBA32(255, 255, 255, 255));
        unsigned area = (right - left) * (bottom - top);
        unsigned density = area ? spark_count * 24000u / area : 0;
        if (density > 65) {
            density = 65;
        }
        rdpq_set_env_color(RGBA32(48 + density, 42 + 3 * density / 4, 255, 255));
    } else {
        rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, TEX0), (TEX0, 0, PRIM, 0)));
    }
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_alphacompare(1);
    rdpq_tex_upload(TILE0, &spark_texture, NULL);
    if (cropped) {
        spark_emit_cropped(fades, blue);
    } else if (blue) {
        for (int f = SPARK_FADES - 1; f >= 0; --f) {
            if (!(fades & (1u << f))) {
                continue;
            }
            rdpq_set_prim_color(color_from_packed32(spark_fade_color(f, true)));
            for (unsigned i = 0; i < spark_count; ++i) {
                const SparkStamp *stamp = &spark_stamps[i];
                if (stamp->fade == (unsigned)f) {
                    spark_draw_rectangle(stamp);
                }
            }
        }
    } else {
        for (unsigned i = 0; i < spark_count; ++i) {
            const SparkStamp *stamp = &spark_stamps[i];
            rdpq_set_prim_color(color_from_packed32(spark_fade_color(stamp->fade, false)));
            spark_draw_rectangle(stamp);
        }
    }
    rdpq_mode_pop();
    rdpq_detach_wait();
    spark_count = 0;
}

static void n64_flush_sparks(uint16_t *pixels) {
    if (spark_run == KI_SPARK_RUN_DEFERRED) {
        for (unsigned i = 0; i < spark_count; ++i) {
            const SparkReplay *saved = &spark_replay[i];
            draw_projected_particle_immediate(pixels, saved->particle, saved->slot, saved->point);
        }
        spark_count = 0;
    } else if (spark_count) {
        spark_render(pixels, spark_run == KI_SPARK_RUN_BLUE);
    }
    spark_run = KI_SPARK_RUN_NONE;
}

static bool n64_queue_spark(uint16_t *pixels, const KiParticle *particle, unsigned slot,
                            const int32_t point[3]) {
    if (!spark_stamps) {
        return false;
    }
    bool blue = particle->type == 1 && particle->color == SPARK_COLOR && group6_dense_impact;
    int scale = point[2] >> 9;
    if (particle->life < 8) {
        scale = (scale * particle->life) >> 3;
    }
    scale >>= 1;
    if (particle->type != 1 || (!blue && !spark_replay) || scale <= 0 || scale > 16384 ||
        ki_feedback_region_mode || surface_bgr || KI_FX_BGR15_SURFACE ||
        !projection_surface->buffer || surface_get_format(projection_surface) != FMT_RGBA16 ||
        projection_surface->width != SPARK_WIDTH || projection_surface->height != SPARK_HEIGHT ||
        projection_surface->stride != SPARK_WIDTH * sizeof(uint16_t)) {
        n64_flush_sparks(pixels);
        return false;
    }
    int xq = (point[0] >> 8) * 16 + 2048 - projectile_impact.origin_x * scale;
    int yq = (point[1] >> 8) * 16 + 2048 + projectile_impact.origin_y * scale;
    int x = xq >> 12, y = yq >> 12;
    int width = ((xq & 4095) + SPARK_SOURCE_WIDTH * scale) >> 12;
    int height = SPARK_SOURCE_HEIGHT * scale >> 12;
    int top = y - height + 1;
    if (!width || !height || x >= SPARK_WIDTH || x + width <= 0 || top >= SPARK_HEIGHT || y < 0) {
        return true;
    }
    unsigned palette = particle->color % 14;
    if (ki_n64_spark_run_breaks(spark_run, spark_run_palette, palette, blue)) {
        n64_flush_sparks(pixels);
    }
    if (spark_run == KI_SPARK_RUN_NONE) {
        spark_run = blue ? KI_SPARK_RUN_BLUE : KI_SPARK_RUN_DEFERRED;
        spark_run_palette = palette;
        if (blue && spark_atlas_palette >= 0) {
            spark_make_blue_texture();
        }
    }
    if (spark_count == (blue ? KI_PARTICLES : SPARK_PALETTE_STAMPS)) {
        spark_render(pixels, blue);
    }
    spark_stamps[spark_count] =
        (SparkStamp){x, top, width, height, particle->life < 16 ? 15 - particle->life : 0};
    if (spark_run == KI_SPARK_RUN_DEFERRED) {
        spark_replay[spark_count] = (SparkReplay){particle, {point[0], point[1], point[2]}, slot};
    }
    if (ki_n64_spark_run_ready(spark_run, ++spark_count)) {
        if (spark_atlas_palette != (int)palette) {
            spark_make_palette_texture(palette);
        }
        spark_run = KI_SPARK_RUN_PALETTE;
    }
    return true;
}
