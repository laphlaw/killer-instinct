#pragma once
/* A premultiplied RGBA overlay that desktop menus draw on at the window's
 * resolution. Callers use the 320x240 menu coordinates; the canvas scales them
 * to pixels and draws text with the TrueType menu font. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t *rgba;
    unsigned width, height;
    /* Pixels per menu unit, and where menu (0, 0) lands. */
    float scale, left, top;
} KiCanvas;

typedef enum { KI_ALIGN_LEFT, KI_ALIGN_CENTER, KI_ALIGN_RIGHT } KiAlign;

/* Copies the font. Returns false when it is not a font stb_truetype reads. */
bool ki_canvas_font(const void *ttf, size_t size);

/* Maps the 320x240 menu space to the full height and middle width of a
 * width x height overlay laid over the game image, and clears it. */
void ki_canvas_begin(KiCanvas *, uint8_t *rgba, unsigned width, unsigned height);

/* Fills a rectangle in menu units with an RGB color at alpha 0 to 255. */
void ki_canvas_fill(KiCanvas *, float x, float y, float w, float h, unsigned rgb, unsigned alpha);

/* Fills a smoothed triangle with corners in menu units, such as an arrow the
 * menu font has no glyph for. */
void ki_canvas_triangle(KiCanvas *, const float x[3], const float y[3], unsigned rgb);

/* Draws UTF-8 text whose cap height is size menu units, with y the top of the
 * capitals. Returns the width in menu units. */
float ki_canvas_text(KiCanvas *, const char *text, float x, float y, float size, unsigned rgb,
                     KiAlign align);
float ki_canvas_text_width(const KiCanvas *, const char *text, float size);
