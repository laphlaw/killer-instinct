/* Replaces runtime/projected_draw/screen7_background.inc. */
#include <libdragon.h>
#include "platform/n64/src/arenas/layered/render_panorama.h"

static int background7_scalar(uint16_t pixels[76800], const KiProjectedScreen7Asset *a,
                              const KiProjectedScreen7 *s, unsigned frame, unsigned installed,
                              const uint32_t *feedback, unsigned feedback_installed) {
    if (!pixels || !a || !a->source || !s ||
        a->source->original_stage != KI1_STAGE_CHICAGO_ROOFTOP || frame >= 18 || installed > 1) {
        return 0;
    }
    uint32_t address, monitor = 0;
    if (installed && (!word(a->source, BASE + 0xa040 + frame * 4, &address) ||
                      !screen8_image(a->source, address, 50, 34, &monitor))) {
        return 0;
    }
    const int top[2] = {-15, 59}, height[2] = {74, 242};
    const unsigned offset[2] = {0, 142672};
    int first = top[0] + s->vertical_shift;
    if (first > 0) {
        for (unsigned y = 0; y < (first >= 240 ? 239u : (unsigned)first); ++y) {
            if (ki_feedback_region_row((int)y)) {
                memset(pixels + y * 320, 0, 640);
            }
        }
    }
    for (unsigned i = 0; i < 2; ++i) {
        int start = top[i] + s->vertical_shift, pan = s->pan[i] % 960;
        if (pan < 0) {
            pan += 960;
        }
        for (int y = start < 0 ? 0 : start; y < 240 && y < start + height[i]; ++y) {
            if (!ki_feedback_region_row(y)) {
                continue;
            }
            const uint8_t *row =
                a->source->bundle + a->background + offset[i] + (size_t)(y - start) * 964 * 2;
            for (unsigned x = 0; x < 320; ++x) {
                unsigned column = ((unsigned)pan + x) % 960;
                /*161ec targets the raw panorama header base, while background
                 * sampling starts8bytes later: x199 becomes pixel195. */
                unsigned source_y = offset[i] / (964 * 2) + (unsigned)(y - start);
                const uint8_t *sample = row + column * 2;
                if (installed && source_y >= 105 && source_y < 139 && column >= 195 &&
                    column < 245) {
                    sample =
                        a->source->bundle + monitor + ((source_y - 105) * 50 + column - 195) * 2;
                }
                pixels[y * 320 + x] = (uint16_t)(sample[0] | (unsigned)sample[1] << 8);
                /*1613c also writes relative to the raw header:587 ->583. */
                if (feedback_installed && feedback && source_y >= 90 && source_y < 129 &&
                    column >= 583 && column < 641) {
                    unsigned at = (source_y - 90) * 58 + column - 583;
                    pixels[y * 320 + x] = (uint16_t)(feedback[at / 2] >> ((at & 1) * 16));
                }
            }
        }
    }
    int solid = 301 + s->vertical_shift;
    if (solid < 0) {
        solid = 0;
    }
    for (int y = solid; y < 240; ++y) {
        if (ki_feedback_region_row(y)) {
            memset(pixels + y * 320, 0, 640);
        }
    }
    return 1;
}

/* Immutable stage bank and canvas are disjoint. Byte-pair swaps retain exact
 * LE16 source words without requiring either panorama span to be8-aligned. */
unsigned ki_background7_fast_calls, ki_background7_scalar_calls;

static void background7_clear(uint16_t *pixels, int first, int end) {
    if (ki_feedback_region_mode) {
        for (int y = first; y < end; ++y) {
            if (ki_feedback_region_row(y)) {
                memset(pixels + y * 320, 0, 640);
            }
        }
        return;
    }

    uint16_t *start = pixels + first * 320;
    const size_t bytes = (size_t)(end - first) * 640;
    /* Leave short clears on the CPU to avoid the hardware setup cost. */
    if (bytes >= 12 * 640) {
        sys_hw_memset(start, 0, bytes);
        return;
    }
    memset(start, 0, bytes);
}

static void background7_copy(uint16_t *out, const uint8_t *in, unsigned count) {
    unsigned x = 0;
    for (; x + 4 <= count; x += 4) {
        uint64_t v;
        memcpy(&v, in + x * 2, 8);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        v = ((v & UINT64_C(0x00ff00ff00ff00ff)) << 8) | ((v & UINT64_C(0xff00ff00ff00ff00)) >> 8);
#endif
        memcpy(out + x, &v, 8);
    }
    for (; x < count; ++x) {
        out[x] = (uint16_t)(in[x * 2] | (unsigned)in[x * 2 + 1] << 8);
    }
}

int ki_projected_screen7_feedback_background(uint16_t pixels[76800],
                                             const KiProjectedScreen7Asset *a,
                                             const KiProjectedScreen7 *s, unsigned frame,
                                             unsigned installed, const uint32_t *feedback,
                                             unsigned feedback_installed) {
    if (!pixels || !a || !a->source || !s ||
        a->source->original_stage != KI1_STAGE_CHICAGO_ROOFTOP || frame >= 18 || installed > 1) {
        return 0;
    }
    /* Keep sequential source semantics for overlaps and possible N64 segment aliases. */
    uintptr_t p = (uintptr_t)pixels, q = (uintptr_t)a->source->bundle;
    size_t bytes = a->source->bytes;
    if ((p >> 29) != (q >> 29) || (p >= q ? p - q < bytes : q - p < 153600)) {
        ++ki_background7_scalar_calls;
        return background7_scalar(pixels, a, s, frame, installed, feedback, feedback_installed);
    }
    ++ki_background7_fast_calls;
    uint32_t address, monitor = 0;
    if (installed && (!word(a->source, BASE + 0xa040 + frame * 4, &address) ||
                      !screen8_image(a->source, address, 50, 34, &monitor))) {
        return 0;
    }
    const int top[2] = {-15, 59}, height[2] = {74, 242};
    const unsigned offset[2] = {0, 142672};
    int first = top[0] + s->vertical_shift;
    /* A completely shifted panorama preserves the last row of history. */
    if (first > 0) {
        background7_clear(pixels, 0, first >= 240 ? 239 : first);
    }
    unsigned done[2] = {0, 0}, owner[2], nb = 0;
    KiRenderPanoramaBand bands[2];
    KiRenderPanoramaStats ps;
    ++ki_render_panorama.calls;
    for (unsigned i = 0; i < 2; ++i) {
        int start = top[i] + s->vertical_shift, first_row = start < 0 ? 0 : start,
            last = start + height[i];
        if (last > 240) {
            last = 240;
        }
        if (first_row >= last) {
            continue;
        }
        unsigned rows = (unsigned)(last - first_row);
        ki_render_panorama.visible_rows += rows;
        int pan = s->pan[i] % 960;
        if (pan < 0) {
            pan += 960;
        }
        if (ki_feedback_region_mode) {
            ki_render_panorama.mode_rows += rows;
            continue;
        }
        if (pan > 640) {
            ki_render_panorama.wrap_rows += rows;
        }
        bands[nb] = (KiRenderPanoramaBand){a->source->bundle + a->background + offset[i] +
                                               (size_t)(first_row - start) * 1928,
                                           pixels + first_row * 320, rows, (unsigned)pan};
        owner[nb++] = i;
    }
    if (nb) {
        if (ki_render_panorama_run(pixels, 153600, a->source->bundle, a->source->bytes, bands, nb,
                                   &ps)) {
            for (unsigned i = 0; i < nb; ++i) {
                done[owner[i]] = 1;
            }
            ki_render_panorama.commands += ps.bands;
            ki_render_panorama.rows += ps.rows;
            ki_render_panorama.dma_bytes += ps.dma_bytes;
        } else {
            ++ki_render_panorama.rejected;
        }
    }

    for (unsigned i = 0; i < 2; ++i) {
        int start = top[i] + s->vertical_shift, pan = s->pan[i] % 960;
        if (pan < 0) {
            pan += 960;
        }
        for (int y = start < 0 ? 0 : start; y < 240 && y < start + height[i]; ++y) {
            if (!ki_feedback_region_row(y)) {
                continue;
            }
            const uint8_t *row =
                a->source->bundle + a->background + offset[i] + (size_t)(y - start) * 964 * 2;
            unsigned sy = offset[i] / (964 * 2) + (unsigned)(y - start);
            for (unsigned x = 0, col = (unsigned)pan; x < 320;) {
                unsigned n = 960 - col;
                if (n > 320 - x) {
                    n = 320 - x;
                }
                uint16_t *out = pixels + y * 320 + x;
                if (!done[i]) {
                    background7_copy(out, row + col * 2, n);
                }
                if (installed && sy >= 105 && sy < 139) {
                    unsigned left = col > 195 ? col : 195, right = col + n < 245 ? col + n : 245;
                    if (left < right) {
                        background7_copy(out + left - col,
                                         a->source->bundle + monitor +
                                             ((sy - 105) * 50 + left - 195) * 2,
                                         right - left);
                    }
                }
                if (feedback_installed && feedback && sy >= 90 && sy < 129) {
                    unsigned left = col > 583 ? col : 583, right = col + n < 641 ? col + n : 641;
                    for (unsigned c = left; c < right; ++c) {
                        unsigned at = (sy - 90) * 58 + c - 583;
                        out[c - col] = (uint16_t)(feedback[at / 2] >> ((at & 1) * 16));
                    }
                }
                x += n;
                col = 0;
            }
        }
    }
    int solid = 301 + s->vertical_shift;
    if (solid < 0) {
        solid = 0;
    }
    if (solid < 240) {
        background7_clear(pixels, solid, 240);
    }
    return 1;
}
