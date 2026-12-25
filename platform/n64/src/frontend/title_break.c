#include "title_break.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum {
    SCREEN_W = 320,
    SCREEN_H = 240,
    TILE_W = 40,
    TILE_H = 30,
    TILE_PIXELS = TILE_W * TILE_H,
    TILES_ACROSS = 4,
};

/* The mask divides the outgoing picture itself. Every uncovered pixel belongs
 * to one of the eight wedges, including the cutouts in the digits. */
static const uint8_t masks[2][14] = {
    {
        0x3c,
        0x7e,
        0xfc,
        0xe0,
        0xe0,
        0xe0,
        0xfc,
        0xfe,
        0xe7,
        0xe7,
        0xe7,
        0xe7,
        0x7e,
        0x3c,
    },
    {
        0x1c,
        0x3c,
        0x3c,
        0x7c,
        0x6c,
        0xcc,
        0xcc,
        0xff,
        0xff,
        0x0c,
        0x0c,
        0x0c,
        0x0c,
        0x0c,
    },
};

static unsigned title_piece(int x, int y) {
    if ((unsigned)(y - 50) < 140) {
        unsigned digit = x >= 160;
        unsigned column = (unsigned)(x - (digit ? 168 : 72));
        if (column < 80 && (masks[digit][(y - 50) / 10] & (0x80u >> (column / 10)))) {
            return digit;
        }
    }
    /* Clockwise from the upper left edge. The 4:3 diagonals meet at center. */
    int dx = x - SCREEN_W / 2, dy = y - SCREEN_H / 2;
    if (3 * abs(dx) > 4 * abs(dy)) {
        if (dx >= 0) {
            return dy < 0 ? 4 : 5;
        }
        return dy < 0 ? 9 : 8;
    }
    if (dy < 0) {
        return dx < 0 ? 2 : 3;
    }
    return dx < 0 ? 7 : 6;
}

void ki_n64_title_break_prepare(KiN64TitleBreak *effect, const uint16_t *title,
                                uint16_t *textures) {
    /* Pack only occupied TMEM tiles into the borrowed arena image. In each
     * tile, transparent texels leave room for the neighbouring moving piece. */
    unsigned used = 0;
    memset(effect->tiles, 0, sizeof effect->tiles);
    for (unsigned i = 0; i < KI_N64_TITLE_TILES; ++i) {
        int x0 = (i % TILES_ACROSS) * TILE_W * 2, y0 = (i / TILES_ACROSS) * TILE_H * 2;
        for (int y = 0; y < TILE_H; ++y) {
            for (int x = 0; x < TILE_W; ++x) {
                int sx = x0 + 2 * x, sy = y0 + 2 * y;
                uint8_t *slot = &effect->tiles[title_piece(sx, sy)][i];
                if (!*slot) {
                    assertf(used < SCREEN_W * SCREEN_H / TILE_PIXELS,
                            "Title break texture plane exhausted");
                    memset(textures + used * TILE_PIXELS, 0, TILE_PIXELS * sizeof *textures);
                    *slot = ++used;
                }
                textures[(*slot - 1) * TILE_PIXELS + y * TILE_W + x] = title[sy * SCREEN_W + sx];
            }
        }
    }
    data_cache_hit_writeback(textures, used * TILE_PIXELS * sizeof *textures);
    effect->ready = true;
}

static const int pivots[KI_N64_TITLE_PIECES][2] = {
    {112, 120}, {208, 120}, {95, 49},  {216, 49}, {260, 77},
    {258, 167}, {217, 193}, {95, 191}, {54, 170}, {54, 74},
};

static void draw_piece(const uint8_t *tiles, unsigned piece, uint16_t *textures, float progress) {
    /* Center Burst sets the wedges in motion first. The 64 stays legible
     * for the first 12 percent of the transition, then rolls forward. */
    bool digit = piece < 2;
    float px = pivots[piece][0], py = pivots[piece][1];
    float side = (piece & 1) ? 1.0f : -1.0f;
    float dx, dy, roll, sx, sy;
    if (digit) {
        float t = fmaxf(0, (progress - .12f) / .88f);
        dx = side * 205.0f * t;
        dy = -side * 83.0f * t;
        roll = side * 2.3f * t;
        sx = 1.0f - .58f * t;
        sy = (1.0f - .48f * t) * cosf(1.05f * t);
    } else {
        unsigned wedge = piece - 2;
        dx = (px - 160.0f) * 3.2f * progress;
        dy = (py - 120.0f) * 3.4f * progress;
        roll = -side * (1.45f + .23f * (wedge % 3)) * progress;
        sx = 1.0f - .58f * progress * (2.0f - progress);
        sy = sx * cosf(1.2f * progress);
    }
    float c = cosf(roll), s = sinf(roll);
    float ax = TILE_W * 2 * c * sx, ay = TILE_W * 2 * s * sx;
    float bx = -TILE_H * 2 * s * sy, by = TILE_H * 2 * c * sy;
    float ox = px + dx - px * c * sx + py * s * sy;
    float oy = py + dy - px * s * sx - py * c * sy;
    float min_x = fminf(ax, 0) + fminf(bx, 0), max_x = fmaxf(ax, 0) + fmaxf(bx, 0);
    float min_y = fminf(ay, 0) + fminf(by, 0), max_y = fmaxf(ay, 0) + fmaxf(by, 0);
    for (unsigned i = 0; i < KI_N64_TITLE_TILES; ++i) {
        if (!tiles[i]) {
            continue;
        }
        float column = i % TILES_ACROSS, row = i / TILES_ACROSS;
        float x = ox + column * ax + row * bx;
        float y = oy + column * ay + row * by;
        if (x + min_x >= SCREEN_W || x + max_x <= 0 || y + min_y >= SCREEN_H || y + max_y <= 0) {
            continue;
        }

        float corners[4][5] = {
            {x, y, 0, 0, 1},
            {x + ax, y + ay, TILE_W, 0, 1},
            {x + ax + bx, y + ay + by, TILE_W, TILE_H, 1},
            {x + bx, y + by, 0, TILE_H, 1},
        };
        surface_t tile = surface_make_linear(textures + (tiles[i] - 1) * TILE_PIXELS, FMT_RGBA16,
                                             TILE_W, TILE_H);
        rdpq_tex_upload(TILE0, &tile, NULL);
        rdpq_triangle(&TRIFMT_TEX, corners[0], corners[1], corners[2]);
        rdpq_triangle(&TRIFMT_TEX, corners[0], corners[2], corners[3]);
    }
}

void ki_n64_title_break_draw(const KiN64TitleBreak *effect, surface_t *display, uint16_t *canvas,
                             uint16_t *textures, unsigned tick) {
    surface_t background = surface_make_linear(canvas, FMT_RGBA16, SCREEN_W, SCREEN_H);
    rdpq_attach(display, NULL);
    rdpq_set_mode_copy(false);
    rdpq_tex_blit(&background, 0, 0, NULL);
    rdpq_set_mode_standard();
    rdpq_mode_persp(false);
    rdpq_mode_alphacompare(1);
    float progress = (float)tick / (KI_N64_TITLE_BREAK_TICKS - 1);
    for (unsigned i = 2; i < KI_N64_TITLE_PIECES; ++i) {
        draw_piece(effect->tiles[i], i, textures, progress);
    }
    for (unsigned i = 0; i < 2; ++i) {
        draw_piece(effect->tiles[i], i, textures, progress);
    }
    rdpq_detach_wait();

    /* UI diagnostics and notices read the same framebuffer on the CPU. */
    data_cache_hit_invalidate(CachedAddr(display->buffer), SCREEN_W * SCREEN_H * sizeof *canvas);
}
