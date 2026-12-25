#pragma once

#include <libdragon.h>
#include <math.h>
#include <string.h>

enum {
    TITLE_STORM_HEADER = 8,
    TITLE_MAX_MATTE = 4096,
    TITLE_W = 320,
    TITLE_H = 240,
    TITLE_DX = 32,
    TITLE_DY = 24,
    TITLE_NX = TITLE_W / TITLE_DX,
    TITLE_NY = TITLE_H / TITLE_DY,
};

typedef struct {
    uint64_t started;
    double next_flash;
    unsigned matte_bytes, rng, peak;
    unsigned glow; /* the flash drawn last, 0 to 126: it lights the logo too */
    bool flashing;
    uint8_t asset[TITLE_STORM_HEADER + TITLE_MAX_MATTE];
} KiN64TitleStorm;

static inline unsigned title_storm_random(KiN64TitleStorm *storm) {
    storm->rng = storm->rng * 1664525u + 1013904223u;
    return storm->rng >> 12;
}

static inline void title_storm_schedule(KiN64TitleStorm *storm) {
    storm->next_flash += 2.0 + (title_storm_random(storm) % 3001) / 1000.0;
    storm->peak = 8 + title_storm_random(storm) % 7;
    storm->flashing = false;
}

static inline void title_storm_light(KiN64TitleStorm *storm, double now, unsigned tick) {
    static const unsigned decay[] = {5, 9, 7, 4, 2, 1};
    storm->glow = 0;
    while (now >= storm->next_flash + 0.15) {
        title_storm_schedule(storm);
    }
    if (now < storm->next_flash) {
        return;
    }
    const unsigned step = (unsigned)((now - storm->next_flash) * 40);
    if (step >= sizeof decay / sizeof *decay) {
        return;
    }
    if (!storm->flashing) {
        debugf("TITLE_STORM_FLASH tick=%u\n", tick);
        storm->flashing = true;
    }
    storm->glow = decay[step] * storm->peak;
    rdpq_set_prim_color(RGBA32(215, 235, 255, 255));
    rdpq_set_env_color(RGBA32(0, 0, 0, storm->glow));
    rdpq_mode_combiner(RDPQ_COMBINER1((PRIM, TEX0, ENV_ALPHA, TEX0), (0, 0, 0, 1)));
}

static inline void title_storm_bend(float mesh[TITLE_NY + 1][TITLE_NX + 1][5], float t) {
    for (int j = 0; j <= TITLE_NY; j++) {
        for (int i = 0; i <= TITLE_NX; i++) {
            float x = i * TITLE_DX, y = j * TITLE_DY;
            float u = x / 43.0f, v = y / 31.0f;
            float arc = sinf(u * .63f + v * .72f + t * .91f);
            float swirl = u + v * .65f + arc - t * 1.32f;
            float lower = y / TITLE_H;
            float *p = mesh[j][i];
            p[0] = x + (i && i < TITLE_NX
                            ? 0.5f * ((3 + lower * 5) * sinf(swirl) + 3 * cosf(v * 1.7f - t * .8f))
                            : 0);
            p[1] = y + (j && j < TITLE_NY
                            ? 0.5f * ((6 - lower * 2) * cosf(swirl) + 3 * sinf(u * .8f - v + t))
                            : 0);
            p[2] = x;
            p[3] = y;
            p[4] = 1;
        }
    }
}

static inline void title_storm_render(KiN64TitleStorm *storm, uint16_t *backdrop, unsigned tick) {
    const double seconds = (get_ticks() - storm->started) / (double)TICKS_PER_SECOND;
    float mesh[TITLE_NY + 1][TITLE_NX + 1][5];
    title_storm_bend(mesh, 0.64 * seconds);
    surface_t image = surface_make_linear(backdrop, FMT_RGBA16, TITLE_W, TITLE_H);
    rdpq_set_mode_standard();
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_dithering(DITHER_NONE_NONE);
    title_storm_light(storm, seconds, tick);
    for (int j = 0; j < TITLE_NY; ++j) {
        for (int i = 0; i < TITLE_NX; ++i) {
            int x = i * TITLE_DX, y = j * TITLE_DY;
            rdpq_tex_upload_sub(TILE0, &image, NULL, x ? x - 1 : 0, y ? y - 1 : 0,
                                i + 1 == TITLE_NX ? TITLE_W : x + TITLE_DX + 1,
                                j + 1 == TITLE_NY ? TITLE_H : y + TITLE_DY + 1);
            float *a = mesh[j][i], *b = mesh[j][i + 1];
            float *c = mesh[j + 1][i + 1], *d = mesh[j + 1][i];
            rdpq_triangle(&TRIFMT_TEX, a, b, c);
            rdpq_triangle(&TRIFMT_TEX, a, c, d);
        }
    }
}

/* Lightning caught by the logo, for one flash strength (glow, 0 to 126):
 * each RGBA 5551 pixel brightens in proportion to its own colour, so red
 * marble glows red, and its bright parts (chrome, highlights) also blend
 * toward the flash's bluish white, so they flare. Tables per frame keep the
 * per-pixel work to lookups. */
typedef struct {
    uint8_t diffuse[3][32]; /* channel value lit, per channel */
    uint8_t level[3][32];   /* a channel's share of the pixel's brightness */
    uint8_t shine[3][32];   /* toward the flash's colour, per brightness */
} TitleStormFlash;

static inline void title_storm_flash_tables(TitleStormFlash *t, unsigned glow) {
    static const unsigned bolt[3] = {215, 235, 255}, weight[3] = {5, 9, 2};
    const unsigned strength = glow * 2; /* of 256 */
    for (unsigned c = 0; c < 3; ++c) {
        for (unsigned v = 0; v < 32; ++v) {
            const unsigned lit = v + v * strength * bolt[c] / (255 * 256);
            t->diffuse[c][v] = (uint8_t)(lit > 31 ? 31 : lit);
            t->level[c][v] = (uint8_t)(v * weight[c] / 16);
            /* Brightness v (0 to 31): the flash's colour, in 5 bits, times
             * how much a pixel that bright shines (rising with the square). */
            t->shine[c][v] = (uint8_t)((bolt[c] >> 3) * strength * v * v / (256 * 31 * 31) / 2);
        }
    }
}

static inline uint16_t title_storm_flash(const TitleStormFlash *t, uint16_t pixel) {
    const unsigned r = pixel >> 11 & 31, g = pixel >> 6 & 31, b = pixel >> 1 & 31;
    const unsigned level = t->level[0][r] + t->level[1][g] + t->level[2][b];
    unsigned out[3] = {t->diffuse[0][r], t->diffuse[1][g], t->diffuse[2][b]};
    for (unsigned c = 0; c < 3; ++c) {
        out[c] += t->shine[c][level > 31 ? 31 : level];
        out[c] = out[c] > 31 ? 31 : out[c];
    }
    return (uint16_t)(out[0] << 11 | out[1] << 6 | out[2] << 1 | (pixel & 1));
}

/* Copies the logo from the still onto the storm; flash, if not NULL, is
 * the lightning it catches. */
static inline void title_storm_logo(const KiN64TitleStorm *storm, const uint16_t *still,
                                    uint16_t *pixels, const TitleStormFlash *flash) {
    const uint8_t *matte = storm->asset + TITLE_STORM_HEADER;
    for (unsigned i = 0, x = 0; i < storm->matte_bytes; ++i) {
        const unsigned run = (matte[i] & 127) + 1;
        if ((matte[i] & 128) && !flash) {
            memcpy(pixels + x, still + x, run * sizeof *pixels);
        } else if (matte[i] & 128) {
            for (unsigned j = x; j < x + run; ++j) {
                pixels[j] = title_storm_flash(flash, still[j]);
            }
        }
        x += run;
    }
}
