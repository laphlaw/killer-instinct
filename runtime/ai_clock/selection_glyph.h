#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    unsigned elapsed, due, end;
} KiGlyphClock;

static inline void glyph_group(KiGlyphClock *c, unsigned n) {
    c->elapsed += n;
    if (!c->end && c->due < c->elapsed) {
        c->end = c->elapsed;
    }
}

/* 22A7C directly stores fully covered pixels. Other positive values
 * select up to three contributions to the blend at 22B4C. */
static inline void glyph_pixels(KiGlyphClock *c, unsigned n, unsigned opacity) {
    if (opacity == 8) {
        glyph_group(c, 2);
        for (unsigned i = 0; i < n; i++) {
            glyph_group(c, 1);
            glyph_group(c, 5);
            glyph_group(c, 1);
            glyph_group(c, 2);
        }
    } else {
        for (unsigned i = 0; i < n; i++) {
            glyph_group(c, i ? 1 : 3);
            glyph_group(c, 2);
            glyph_group(c, 4);
            glyph_group(c, 4 + 6 * (opacity & 1));
            glyph_group(c, 3 + 6 * ((opacity >> 1) & 1));
            glyph_group(c, 3 + 6 * ((opacity >> 2) & 1));
            glyph_group(c, 3);
            glyph_group(c, i + 1 < n ? 3 : 5);
        }
    }
}

/* Both the private selection RAM and KISU store this bank at the
 * same source addresses. The UI path borrows its existing buffer. */
typedef struct {
    const uint8_t *bank;
    size_t size;
} KiSelectionFonts;

static inline KiSelectionFonts ki_selection_ram_fonts(const uint8_t *ram, size_t size) {
    if (!ram || size < 0x5a0000) {
        return (KiSelectionFonts){0};
    }
    return (KiSelectionFonts){ram + 0x5a0000, size - 0x5a0000};
}

/* From 227B8 to return. Full-height unscaled cabinet text only, with
 * normal shadow and no special symbols. Fade is the raw value at F27C.
 * Exclude service from cost and return the interrupted group's end. */
static inline unsigned ki_selection_bank_glyph(KiSelectionFonts fonts, unsigned font,
                                               unsigned glyph, unsigned fade, unsigned due,
                                               unsigned *boundary) {
    if (boundary) {
        *boundary = 0;
    }
    const uint8_t *bank = fonts.bank;
    size_t size = fonts.size;
    if (!bank || size < 0xc4 || font > 3 || glyph >= 41 || fade > 63) {
        return 0;
    }
    const uint8_t *slot = bank + 0xb4 + 4 * font;
    size_t base = slot[0] | slot[1] << 8 | slot[2] << 16;
    if (slot[3] != 0x88 || base < 0x5a0000 || base - 0x5a0000 > size - 16 - 4 * glyph) {
        return 0;
    }
    base -= 0x5a0000;
    const uint8_t *entry = bank + base + 12 + 4 * glyph;
    size_t offset = (uint32_t)entry[0] << 24 | entry[1] << 16 | entry[2] << 8 | entry[3];
    if (offset > size - base - 4) {
        return 0;
    }
    const uint8_t *data = bank + base + offset;
    unsigned width = data[0] | data[1] << 8, height = data[2] | data[3] << 8;
    if (!width || width > 320 || !height || height > 240) {
        return 0;
    }
    data += 4;
    /* Save through 22830, select the normal shadow and baseline,
     * then resolve the big-endian glyph offset at 2291C. */
    KiGlyphClock c = {.due = due};
    glyph_group(&c, 3);
    for (unsigned i = 0; i < 28; ++i) {
        glyph_group(&c, 1);
    }
    static const uint8_t header[] = {2, 3, 2, 2, 5, 2, 6, 6, 2, 2, 3, 5,
                                     1, 4, 1, 3, 3, 3, 4, 2, 7, 2, 6, 10};
    for (unsigned i = 0; i < sizeof header; i++) {
        glyph_group(&c, header[i]);
    }
    for (unsigned y = 0; y < height; y++) {
        glyph_group(&c, 2);
        unsigned x = 0;
        for (;;) {
            if (data >= bank + size) {
                return 0;
            }
            unsigned code = *data++;
            glyph_group(&c, 1);
            if (code == 255) {
                glyph_group(&c, 10);
                glyph_group(&c, y + 1 < height ? 3 : 5);
                break;
            }
            unsigned n = 1, opacity = code;
            if (code > 127) {
                if (data >= bank + size) {
                    return 0;
                }
                n = 256 - code;
                opacity = *data++;
                glyph_group(&c, 11);
                c.elapsed += 1;
            } else {
                glyph_group(&c, code ? 6 : 4);
            }
            x += n;
            if (x > width || opacity > 8) {
                return 0;
            }
            /* 22A4C falls through to 22A54 until the load at
             * 22A5C or the taken branch to the opaque loop. */
            if (code) {
                c.elapsed += 3;
            }
            if (opacity > fade / 4) {
                glyph_pixels(&c, n, opacity - fade / 4);
            } else if (code) {
                glyph_group(&c, 0);
            }
            glyph_group(&c, 3);
        }
    }
    for (unsigned i = 0; i < 30; i++) {
        glyph_group(&c, 1);
    }
    glyph_group(&c, 2);
    if (boundary) {
        *boundary = c.end;
    }
    return c.elapsed;
}

static inline unsigned ki_selection_glyph(const uint8_t *ram, size_t size, unsigned font,
                                          unsigned glyph, unsigned fade, unsigned due,
                                          unsigned *boundary) {
    return ki_selection_bank_glyph(ki_selection_ram_fonts(ram, size), font, glyph, fade, due,
                                   boundary);
}

/* Font 2 labels are always unfaded. Keep the cost of the validated
 * glyph for the lifetime of this replay's immutable font bank. A
 * Compare inside the glyph still needs the original instruction walk. */
typedef struct {
    KiSelectionFonts fonts;
    unsigned cycles[41];
} KiLabelCosts;

static inline unsigned ki_selection_label_glyph(KiLabelCosts *cache, KiSelectionFonts fonts,
                                                unsigned glyph, unsigned due, unsigned *end) {
    if (!cache || glyph >= 41) {
        return ki_selection_bank_glyph(fonts, 2, glyph, 0, due, end);
    }
    if (cache->fonts.bank != fonts.bank || cache->fonts.size != fonts.size) {
        *cache = (KiLabelCosts){.fonts = fonts};
    }
    if (cache->cycles[glyph] && due >= cache->cycles[glyph]) {
        *end = 0;
        return cache->cycles[glyph];
    }
    unsigned cost = ki_selection_bank_glyph(fonts, 2, glyph, 0, due, end);
    cache->cycles[glyph] = cost;
    return cost;
}
