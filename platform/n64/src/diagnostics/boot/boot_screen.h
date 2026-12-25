#ifndef KI_N64_BOOT_SCREEN_H
#define KI_N64_BOOT_SCREEN_H
#include <libdragon.h>
#include <font.h>

/* Deliberately CPU-only, uncached diagnostic pixels. No RDP/RSP or SD needed. */
static void ki_boot_clear(surface_t *fb) {
    volatile uint16_t *p = (volatile uint16_t *)UncachedAddr(fb->buffer);
    for (unsigned y = 0; y < fb->height; ++y) {
        for (unsigned x = 0; x < fb->width; ++x) {
            p[y * (fb->stride / 2) + x] = 0x088b;
        }
    }
}

static void ki_boot_text(surface_t *fb, int x, int y, const char *text) {
    volatile uint16_t *p = (volatile uint16_t *)UncachedAddr(fb->buffer);
    int left = x;
    for (; *text; ++text) {
        unsigned char ch = (unsigned char)*text;
        if (ch == '\n') {
            x = left;
            y += 12;
            continue;
        }
        for (unsigned row = 0; row < 8; ++row) {
            for (unsigned col = 0; col < 8; ++col) {
                if ((__font_data[ch * 8 + row] & (0x80 >> col)) &&
                    (unsigned)(x + (int)col) < fb->width && (unsigned)(y + (int)row) < fb->height) {
                    p[(y + row) * (fb->stride / 2) + x + col] = 0xffff;
                }
            }
        }
        x += 8;
    }
}
#endif
