#include "ui_canvas.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "third_party/stb/stb_truetype.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

enum { FIRST = 32, LAST = 126, GLYPHS = LAST - FIRST + 1, SIZES = 6 };

typedef struct {
    unsigned char *bitmap;
    int width, height, x, y;
    bool ready;
} Glyph;

/* Glyph bitmaps for the printable ASCII range, kept per pixel size. */
typedef struct {
    float capPixels, scale;
    unsigned uses;
    Glyph glyphs[GLYPHS];
} Size;

static unsigned char *fontData;
static stbtt_fontinfo font;
static int capUnits;
static Size sizes[SIZES];
static unsigned clock;

bool ki_canvas_font(const void *ttf, size_t size) {
    unsigned char *copy = malloc(size);
    if (!copy) {
        return false;
    }
    memcpy(copy, ttf, size);
    stbtt_fontinfo info;
    int x0, y0, x1, y1;
    if (!stbtt_InitFont(&info, copy, stbtt_GetFontOffsetForIndex(copy, 0)) ||
        !stbtt_GetCodepointBox(&info, 'H', &x0, &y0, &x1, &y1) || y1 <= 0) {
        free(copy);
        return false;
    }
    for (unsigned s = 0; s < SIZES; ++s) {
        for (unsigned g = 0; g < GLYPHS; ++g) {
            free(sizes[s].glyphs[g].bitmap);
        }
    }
    memset(sizes, 0, sizeof sizes);
    free(fontData);
    fontData = copy;
    font = info;
    capUnits = y1;
    return true;
}

void ki_canvas_begin(KiCanvas *c, uint8_t *rgba, unsigned width, unsigned height) {
    c->rgba = rgba;
    c->width = width;
    c->height = height;
    c->scale = (float)height / 240.0f;
    c->left = ((float)width - 320.0f * c->scale) / 2.0f;
    c->top = 0;
    memset(rgba, 0, (size_t)width * height * 4);
}

/* Composites a premultiplied color with coverage 0 to 255 over one pixel. */
static void blend(uint8_t *pixel, unsigned rgb, unsigned alpha) {
    unsigned keep = 255 - alpha;
    pixel[0] = (uint8_t)((((rgb >> 16) & 255) * alpha + pixel[0] * keep + 127) / 255);
    pixel[1] = (uint8_t)((((rgb >> 8) & 255) * alpha + pixel[1] * keep + 127) / 255);
    pixel[2] = (uint8_t)(((rgb & 255) * alpha + pixel[2] * keep + 127) / 255);
    pixel[3] = (uint8_t)((255 * alpha + pixel[3] * keep + 127) / 255);
}

/* Which side of the edge from a to b the point p is on. */
static float edge(float ax, float ay, float bx, float by, float px, float py) {
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}

void ki_canvas_triangle(KiCanvas *c, const float x[3], const float y[3], unsigned rgb) {
    enum { SAMPLES = 4 };

    float px[3], py[3];
    for (unsigned i = 0; i < 3; ++i) {
        px[i] = c->left + x[i] * c->scale;
        py[i] = c->top + y[i] * c->scale;
    }
    const float area = edge(px[0], py[0], px[1], py[1], px[2], py[2]);
    if (area == 0) {
        return;
    }
    int x0 = (int)floorf(fminf(px[0], fminf(px[1], px[2])));
    int x1 = (int)ceilf(fmaxf(px[0], fmaxf(px[1], px[2])));
    int y0 = (int)floorf(fminf(py[0], fminf(py[1], py[2])));
    int y1 = (int)ceilf(fmaxf(py[0], fmaxf(py[1], py[2])));
    x0 = x0 < 0 ? 0 : x0;
    y0 = y0 < 0 ? 0 : y0;
    x1 = x1 > (int)c->width ? (int)c->width : x1;
    y1 = y1 > (int)c->height ? (int)c->height : y1;
    for (int row = y0; row < y1; ++row) {
        for (int column = x0; column < x1; ++column) {
            /* Coverage from a grid of samples inside the pixel. */
            unsigned inside = 0;
            for (unsigned sy = 0; sy < SAMPLES; ++sy) {
                for (unsigned sx = 0; sx < SAMPLES; ++sx) {
                    const float sampleX = column + (sx + 0.5f) / SAMPLES;
                    const float sampleY = row + (sy + 0.5f) / SAMPLES;
                    bool in = true;
                    for (unsigned e = 0; e < 3 && in; ++e) {
                        const unsigned n = (e + 1) % 3;
                        in = edge(px[e], py[e], px[n], py[n], sampleX, sampleY) * area >= 0;
                    }
                    inside += in;
                }
            }
            if (inside) {
                blend(c->rgba + ((size_t)row * c->width + (size_t)column) * 4, rgb,
                      inside * 255 / (SAMPLES * SAMPLES));
            }
        }
    }
}

void ki_canvas_fill(KiCanvas *c, float x, float y, float w, float h, unsigned rgb, unsigned alpha) {
    int x0 = (int)lroundf(c->left + x * c->scale), y0 = (int)lroundf(c->top + y * c->scale);
    int x1 = (int)lroundf(c->left + (x + w) * c->scale);
    int y1 = (int)lroundf(c->top + (y + h) * c->scale);
    if (x1 <= x0 && w > 0) {
        x1 = x0 + 1;
    }
    if (y1 <= y0 && h > 0) {
        y1 = y0 + 1;
    }
    x0 = x0 < 0 ? 0 : x0;
    y0 = y0 < 0 ? 0 : y0;
    x1 = x1 > (int)c->width ? (int)c->width : x1;
    y1 = y1 > (int)c->height ? (int)c->height : y1;
    for (int py = y0; py < y1; ++py) {
        uint8_t *row = c->rgba + ((size_t)py * c->width + (size_t)x0) * 4;
        for (int px = x0; px < x1; ++px, row += 4) {
            blend(row, rgb, alpha);
        }
    }
}

static Size *sizeFor(float capPixels) {
    capPixels = roundf(capPixels * 4.0f) / 4.0f;
    Size *oldest = &sizes[0];
    ++clock;
    for (unsigned s = 0; s < SIZES; ++s) {
        if (sizes[s].capPixels == capPixels) {
            sizes[s].uses = clock;
            return &sizes[s];
        }
        if (sizes[s].uses < oldest->uses) {
            oldest = &sizes[s];
        }
    }
    for (unsigned g = 0; g < GLYPHS; ++g) {
        free(oldest->glyphs[g].bitmap);
    }
    memset(oldest, 0, sizeof *oldest);
    oldest->capPixels = capPixels;
    oldest->scale = capPixels / (float)capUnits;
    oldest->uses = clock;
    return oldest;
}

/* Reads one UTF-8 code point and advances; bad bytes read as '?'. */
static int nextCodepoint(const unsigned char **p) {
    const unsigned char *s = *p;
    int cp = '?', n = 0;
    if (s[0] < 0x80) {
        cp = s[0];
    } else if ((s[0] & 0xe0) == 0xc0 && (s[1] & 0xc0) == 0x80) {
        cp = ((s[0] & 0x1f) << 6) | (s[1] & 0x3f), n = 1;
    } else if ((s[0] & 0xf0) == 0xe0 && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80) {
        cp = ((s[0] & 0x0f) << 12) | ((s[1] & 0x3f) << 6) | (s[2] & 0x3f), n = 2;
    }
    *p = s + 1 + n;
    return cp;
}

static float widthPixels(const char *text, float scale) {
    const unsigned char *p = (const unsigned char *)text;
    float width = 0;
    int previous = 0;
    while (*p) {
        int cp = nextCodepoint(&p), advance, bearing;
        stbtt_GetCodepointHMetrics(&font, cp, &advance, &bearing);
        if (previous) {
            width += (float)stbtt_GetCodepointKernAdvance(&font, previous, cp) * scale;
        }
        width += (float)advance * scale;
        previous = cp;
    }
    return width;
}

float ki_canvas_text_width(const KiCanvas *c, const char *text, float size) {
    if (!fontData) {
        return 0;
    }
    return widthPixels(text, size * c->scale / (float)capUnits) / c->scale;
}

static void drawGlyph(KiCanvas *c, const unsigned char *bitmap, int width, int height, int x, int y,
                      unsigned rgb) {
    for (int row = 0; row < height; ++row) {
        int py = y + row;
        if (py < 0 || py >= (int)c->height) {
            continue;
        }
        for (int col = 0; col < width; ++col) {
            int px = x + col;
            unsigned coverage = bitmap[row * width + col];
            if (coverage && px >= 0 && px < (int)c->width) {
                blend(c->rgba + ((size_t)py * c->width + (size_t)px) * 4, rgb, coverage);
            }
        }
    }
}

float ki_canvas_text(KiCanvas *c, const char *text, float x, float y, float size, unsigned rgb,
                     KiAlign align) {
    if (!fontData || !*text) {
        return 0;
    }
    Size *s = sizeFor(size * c->scale);
    float width = widthPixels(text, s->scale);
    float pen = c->left + x * c->scale;
    pen -= align == KI_ALIGN_CENTER ? width / 2 : align == KI_ALIGN_RIGHT ? width : 0;
    int baseline = (int)lroundf(c->top + y * c->scale + s->capPixels);
    const unsigned char *p = (const unsigned char *)text;
    int previous = 0;
    while (*p) {
        int cp = nextCodepoint(&p), advance, bearing;
        if (previous) {
            pen += (float)stbtt_GetCodepointKernAdvance(&font, previous, cp) * s->scale;
        }
        int origin = (int)lroundf(pen);
        if (cp >= FIRST && cp <= LAST) {
            Glyph *g = &s->glyphs[cp - FIRST];
            if (!g->ready) {
                g->bitmap = stbtt_GetCodepointBitmap(&font, s->scale, s->scale, cp, &g->width,
                                                     &g->height, &g->x, &g->y);
                g->ready = true;
            }
            if (g->bitmap) {
                drawGlyph(c, g->bitmap, g->width, g->height, origin + g->x, baseline + g->y, rgb);
            }
        } else {
            int w, h, gx, gy;
            unsigned char *bitmap =
                stbtt_GetCodepointBitmap(&font, s->scale, s->scale, cp, &w, &h, &gx, &gy);
            if (bitmap) {
                drawGlyph(c, bitmap, w, h, origin + gx, baseline + gy, rgb);
                stbtt_FreeBitmap(bitmap, NULL);
            }
        }
        stbtt_GetCodepointHMetrics(&font, cp, &advance, &bearing);
        pen += (float)advance * s->scale;
        previous = cp;
    }
    return width / c->scale;
}
