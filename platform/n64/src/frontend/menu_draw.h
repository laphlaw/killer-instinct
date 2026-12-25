#pragma once

#include <libdragon.h>
#include "runtime/selection.h"
#include "core/effects/hit_effects_render.h"

enum { KI_N64_MENU_GLYPH_WIDTH = 8, KI_N64_MENU_ARROW_GAP = 10 };

static inline void ki_n64_menu_text(surface_t *fb, const char *text, int x, int y, uint16_t ink) {
    graphics_set_color(ink, 0);
    graphics_draw_text(fb, x, y, text);
}

/* Center the arrow vertically on the 8-pixel menu font. */
static inline void ki_n64_menu_arrow(surface_t *fb, int x, int y, uint16_t ink) {
    for (int row = 0; row < 7; ++row) {
        uint16_t *line = (uint16_t *)((uint8_t *)fb->buffer + (y + row + 1) * fb->stride);
        const int width = row < 4 ? row + 1 : 7 - row;
        for (int col = 0; col < width; ++col) {
            line[x + col] = ink;
        }
    }
}

static inline void ki_n64_arcade_menu_text(KiSelection *selection, uint16_t *pixels,
                                           const char *text, int x, int y, unsigned font,
                                           bool centered, bool rgba) {
    /* The arcade font only has uppercase letters. */
    char uppercase[40];
    unsigned i = 0;
    for (; i + 1 < sizeof uppercase && text[i]; ++i) {
        const char c = text[i];
        uppercase[i] = c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
    }
    uppercase[i] = '\0';
    if (centered) {
        if (rgba) {
            ki_selection_text_color_rgba(selection, pixels, uppercase, x, y, font, 0x7fff);
        } else {
            ki_selection_text(selection, pixels, uppercase, x, y, font, 0);
        }
    } else if (rgba) {
        ki_selection_text_left_rgba(selection, pixels, uppercase, x, y, font, 0);
    } else {
        ki_selection_text_left(selection, pixels, uppercase, x, y, font, 0);
    }
}

static inline surface_t ki_n64_menu_pixels(uint16_t *pixels) {
    return surface_make_linear(pixels, FMT_RGBA16, 320, 240);
}

static inline uint16_t ki_n64_menu_arrow_ink(bool rgba) {
    return rgba ? 0xfd01 : 0x029f;
}

enum { KI_N64_MENU_Z_BUTTON_WIDTH = 16 };

/* A controller button beside a menu action. */
static inline void ki_n64_menu_button(uint16_t *pixels, unsigned x, unsigned y, char button,
                                      bool rgba) {
    static const uint8_t face_insets[] = {4, 2, 1, 1, 0, 0, 0, 0, 1, 1, 2, 4};
    static const uint8_t trigger_insets[] = {4, 2, 1, 0, 0, 1, 1, 1, 2, 2, 3, 4};
    static const uint8_t a_glyph[] = {6, 9, 9, 15, 9, 9};
    static const uint8_t b_glyph[] = {14, 9, 14, 9, 9, 14};
    static const uint8_t z_glyph[] = {31, 1, 2, 4, 8, 31};
    const bool trigger = button == 'Z';
    const uint8_t *insets = trigger ? trigger_insets : face_insets;
    const uint8_t *glyph = trigger ? z_glyph : button == 'A' ? a_glyph : b_glyph;
    const unsigned width = trigger ? KI_N64_MENU_Z_BUTTON_WIDTH : 12;
    const unsigned glyph_width = trigger ? 5 : 4;
    /* BGR555 face and bevel colors for blue A, green B and the gray Z trigger. */
    uint16_t face = trigger ? 0x4210 : button == 'A' ? 0x64a4 : 0x1da4;
    uint16_t light = trigger ? 0x6318 : button == 'A' ? 0x7ed2 : 0x3eee;
    uint16_t dark = trigger ? 0x294a : button == 'A' ? 0x3882 : 0x0cc1;
    if (rgba) {
        face = ki_fx_bgr_to_rgba(face);
        light = ki_fx_bgr_to_rgba(light);
        dark = ki_fx_bgr_to_rgba(dark);
    }

    for (unsigned row = 0; row < sizeof face_insets; ++row) {
        uint16_t *line = pixels + (y + row) * 320 + x;
        for (unsigned col = insets[row]; col < width - insets[row]; ++col) {
            line[col] = row < 2 ? light : row >= 10 ? dark : face;
        }
    }
    for (unsigned row = 0; row < sizeof a_glyph; ++row) {
        uint16_t *line = pixels + (y + 3 + row) * 320 + x + (width - glyph_width) / 2;
        for (unsigned col = 0; col < glyph_width; ++col) {
            if (glyph[row] & (1u << (glyph_width - 1 - col))) {
                line[col] = rgba ? 0xffff : 0x7fff;
            }
        }
    }
}
