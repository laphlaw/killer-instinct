#pragma once

#include "core/render/projected_texture.h"

/* Triangles a platform draws in hardware. Zero leaves the triangle to software, which
 * first waits for the hardware and asks for its colors. N64 builds use
 * platform/n64/src/policy/game/runtime/projected_draw/hardware.h instead. */
static inline int ki_hardware_textured_triangle(uint16_t *pixels, unsigned bank, int palette,
                                                const KiTexturedVertex v[3]) {
    (void)pixels;
    (void)bank;
    (void)palette;
    (void)v;
    return 0;
}

static inline int ki_hardware_solid_triangle(uint16_t *pixels, uint16_t color,
                                             const KiShadedVertex v[3]) {
    (void)pixels;
    (void)color;
    (void)v;
    return 0;
}

static inline int ki_hardware_shaded_triangle(uint16_t *pixels, const uint16_t *palette,
                                              size_t colors, int first, int index,
                                              const KiShadedVertex v[3]) {
    (void)pixels;
    (void)palette;
    (void)colors;
    (void)first;
    (void)index;
    (void)v;
    return 0;
}

static inline void ki_hardware_flush(void) {}

#define ki_hardware_fallback_texture(pixels, texture, bank, palette) (texture)
#define ki_hardware_fallback_color(pixels, color) (color)
#define ki_hardware_fallback_palette(pixels, palette, colors) (palette)
