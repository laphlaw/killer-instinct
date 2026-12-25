/* Loads and draws the selection screen background, portraits, and logos. */
#include "selection_art.h"
#include <string.h>
#include "core/effects/hit_effects_render.h"
#include "core/platform_policy.h"
#include "runtime/selection_background.h"

enum { HEADER = 72, PIXELS = 320 * 240, ENTRIES = 14 };

static unsigned le16(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8;
}

static unsigned le32(const uint8_t *p) {
    return le16(p) | le16(p + 2) << 16;
}

int ki_selection_art_init(KiSelectionArt *a, const void *data, size_t size) {
    *a = (KiSelectionArt){0};
    const uint8_t *p = data;
    if (!p || size < HEADER + PIXELS * 2 || memcmp(p, "KISA", 4) || le32(p + 4) != 1 ||
        le32(p + 8) != size || le32(p + 12) != HEADER) {
        return 0;
    }
    size_t end = HEADER + PIXELS * 2;
    for (unsigned i = 0; i < ENTRIES; ++i) {
        unsigned off = le32(p + 16 + i * 4),
                 w = i < 12    ? 44
                     : i == 12 ? 25
                               : 320,
                 h = i < 12    ? 46
                     : i == 12 ? 32
                               : 35;
        if (off != end || end + 8 + (size_t)w * h * 2 > size || le16(p + off) != w ||
            le16(p + off + 2) != h || le32(p + off + 4)) {
            return 0;
        }
        end += 8 + w * h * 2;
    }
    if (end != size) {
        return 0;
    }
    *a = (KiSelectionArt){p, size};
    return 1;
}

typedef uint32_t BackgroundWord __attribute__((__may_alias__));

static inline uint32_t background_word(uint32_t c) {
    c = ((c & 0x00ff00ffu) << 8) | ((c >> 8) & 0x00ff00ffu);
    return c;
}

void ki_selection_art_background(const KiSelectionArt *a, uint16_t *p) {
    const uint8_t *r = a->bytes + HEADER;
    if (ki_selection_background(r, p)) {
        return;
    }
    if (KI_FAST_SELECTION && !(((uintptr_t)r | (uintptr_t)p) & 3)) {
        const BackgroundWord *src = (const BackgroundWord *)r;
        BackgroundWord *dst = (BackgroundWord *)p;
        for (unsigned i = 0; i < PIXELS / 2; i += 4) {
            dst[i] = background_word(src[i]);
            dst[i + 1] = background_word(src[i + 1]);
            dst[i + 2] = background_word(src[i + 2]);
            dst[i + 3] = background_word(src[i + 3]);
        }
        return;
    }
    for (unsigned i = 0; i < PIXELS; ++i) {
        p[i] = le16(r + i * 2);
    }
}

void ki_selection_art_portrait(const KiSelectionArt *a, uint16_t *p, unsigned index, int opaque,
                               int x, int y) {
    /* Source250f4..25674: fixed44x46, clipped on all edges. The dim path
     * truncates each operand separately before addition (not (src+dst)/2). */
    if (index >= 12 || x < -43 || x >= 320 || y < -45 || y >= 240) {
        return;
    }
    const uint8_t *r = a->bytes + le32(a->bytes + 16 + index * 4) + 8;
    int x0 = x < 0 ? -x : 0, x1 = x > 276 ? 320 - x : 44, y0 = y < 0 ? -y : 0,
        y1 = y > 194 ? 240 - y : 46;
    if (KI_FAST_SELECTION && x0 == 0 && x1 == 44 &&
        !(((uintptr_t)r | (uintptr_t)p | (unsigned)x * 2u) & 3u)) {
        for (int row = y0; row < y1; ++row) {
            const BackgroundWord *src = (const BackgroundWord *)(r + row * 88);
            BackgroundWord *dst = (BackgroundWord *)(p + (row + y) * 320 + x);
            if (opaque) {
                for (unsigned i = 0; i < 22; ++i) {
                    dst[i] = background_word(src[i]);
                }
            } else {
                for (unsigned i = 0; i < 22; ++i) {
                    dst[i] = ((background_word(src[i]) & 0x7bde7bdeu) >> 1) +
                             ((dst[i] & 0x7bde7bdeu) >> 1);
                }
            }
        }
        return;
    }
    for (int row = y0; row < y1; ++row) {
        for (int col = x0; col < x1; ++col) {
            unsigned src = le16(r + (row * 44 + col) * 2);
            uint16_t *dst = p + (row + y) * 320 + col + x;
            *dst = opaque ? src : ((src & 0x7bde) >> 1) + ((*dst & 0x7bde) >> 1);
        }
    }
}

static void selection_art_logo(const KiSelectionArt *a, uint16_t *p, int rgba) {
    const uint8_t *r = a->bytes + le32(a->bytes + 16 + 12 * 4) + 8;
    for (unsigned y = 0; y < 32; ++y) {
        for (unsigned x = 0; x < 25; ++x) {
            unsigned source = le16(r + (y * 25 + x) * 2);
            if (!source) {
                continue;
            }
            uint16_t *dest = p + (y + 188) * 320 + x + 20;
            unsigned color = 0;
            unsigned previous = *dest;
            if (rgba) {
                previous = ki_fx_rgba_to_bgr(previous);
            }
            for (unsigned shift = 0; shift <= 10; shift += 5) {
                unsigned component = ((source >> shift) & 31) + ((previous >> shift) & 31);
                color |= (component > 31 ? 31 : component) << shift;
            }
            if (rgba) {
                color = ki_fx_bgr_to_rgba(color);
            }
            *dest = (uint16_t)color;
        }
    }
}

void ki_selection_art_logo(const KiSelectionArt *a, uint16_t *p) {
    selection_art_logo(a, p, 0);
}

void ki_selection_art_logo_rgba(const KiSelectionArt *a, uint16_t *p) {
    selection_art_logo(a, p, 1);
}
