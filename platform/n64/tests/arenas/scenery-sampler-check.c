/* Experimental exact GPU sampler prerequisite, not linked by the game.
 * Greedy intervals choose representable5fraction-bit origins for the original
 * DDA's source-index map and fixed10fraction-bit RDP step. Split at the first
 * unrepresentable interval. Original raw painter remains the pixel oracle.
 * Floor-like scales/phases, two axes, combined sampling and holes only;
 * no arcade edge reconstruction, stage caching or speed claim.
 */
#include <libdragon.h>
#include <malloc.h>
#include <string.h>
#define KI_FX_BGR_SURFACE 1
#include "core/effects/hit_effects_render.h"

typedef struct {
    int start, count, coord, step;
} Segment;

static unsigned segments(const uint8_t *map, unsigned n, int step, Segment *out) {
    unsigned start = 0, count = 0;
    while (start < n) {
        int lo = map[start] * 1024, hi = lo + 1023, good_lo = lo;
        unsigned end = start;
        for (unsigned j = start; j < n; ++j) {
            int a = map[j] * 1024 - (int)(j - start) * step, b = a + 1023;
            if (a > lo) {
                lo = a;
            }
            if (b < hi) {
                hi = b;
            }
            if (((lo + 31) / 32) * 32 > hi) {
                break;
            }
            good_lo = lo;
            end = j + 1;
        }
        assert(end > start);
        out[count++] = (Segment){start, (int)(end - start), (good_lo + 31) / 32, step};
        start = end;
    }
    return count;
}

static _Alignas(64) uint32_t tex[256];
static uint16_t palette[128];
static uint8_t raw[512];

static void hardware(uint16_t *p, const Segment *s, unsigned n, int vertical, unsigned pixels) {
    surface_t fb = surface_make(p, FMT_RGBA16, 320, 240, 640),
              image = surface_make(tex, FMT_RGBA32, vertical ? 2 : 64, vertical ? 64 : 2,
                                   vertical ? 8 : 256);
    data_cache_hit_writeback(tex, sizeof tex);
    data_cache_hit_writeback_invalidate(p, 153600);
    rdpq_attach(&fb, NULL);
    rdpq_set_mode_standard();
    rdpq_set_blend_color(RGBA32(0, 0, 0, 1));
    rdpq_tex_upload(TILE0, &image, NULL);
    rdpq_set_other_modes_raw(SOM_TF0_RGB | SOM_TF1_RGB | SOM_RGBDITHER_NONE | SOM_ALPHADITHER_NONE |
                             SOM_ALPHACOMPARE_THRESHOLD | SOM_COVERAGE_DEST_CLAMP | (1ull << 12));
    for (unsigned i = 0; i < n; ++i) {
        if (!vertical) {
            __rdpq_texture_rectangle_raw_fx(TILE0, (32 + s[i].start) * 4, 100 * 4,
                                            (32 + s[i].start + s[i].count) * 4, 101 * 4, s[i].coord,
                                            0, s[i].step, 0);
        } else {
            int y = 101 - (int)pixels + s[i].start;
            __rdpq_texture_rectangle_raw_fx(TILE0, 100 * 4, y * 4, 101 * 4, (y + s[i].count) * 4, 0,
                                            s[i].coord, 0, s[i].step);
        }
    }
    rdpq_detach_wait();
    data_cache_hit_invalidate(p, 153600);
}

static void hardware_2d(uint16_t *p, const Segment *xs, unsigned nx, const Segment *ys, unsigned ny,
                        unsigned rows) {
    surface_t fb = surface_make(p, FMT_RGBA16, 320, 240, 640),
              image = surface_make(tex, FMT_RGBA32, 16, 16, 64);
    data_cache_hit_writeback(tex, sizeof tex);
    data_cache_hit_writeback_invalidate(p, 153600);
    rdpq_attach(&fb, NULL);
    rdpq_set_mode_standard();
    rdpq_set_blend_color(RGBA32(0, 0, 0, 1));
    rdpq_tex_upload(TILE0, &image, NULL);
    rdpq_set_other_modes_raw(SOM_TF0_RGB | SOM_TF1_RGB | SOM_RGBDITHER_NONE | SOM_ALPHADITHER_NONE |
                             SOM_ALPHACOMPARE_THRESHOLD | SOM_COVERAGE_DEST_CLAMP | (1ull << 12));
    for (unsigned y = 0; y < ny; ++y) {
        for (unsigned x = 0; x < nx; ++x) {
            int top = 101 - (int)rows + ys[y].start;
            __rdpq_texture_rectangle_raw_fx(
                TILE0, (32 + xs[x].start) * 4, top * 4, (32 + xs[x].start + xs[x].count) * 4,
                (top + ys[y].count) * 4, xs[x].coord, ys[y].coord, xs[x].step, ys[y].step);
        }
    }
    rdpq_detach_wait();
    data_cache_hit_invalidate(p, 153600);
}

int main(void) {
    debug_init_isviewer();
    timer_init();
    rdpq_init();
    assert_memory_expanded();
    uint16_t *a = memalign(64, 153728), *b = memalign(64, 153728);
    assert(a && b);
    uint16_t *cpu = a + 32, *gpu = b + 32;
    unsigned cases = 0, total = 0, max_segments = 0;
    for (unsigned i = 0; i < 128; ++i) {
        palette[i] = (uint16_t)(i * 997);
    }
    const unsigned phases[] = {0, 16, 1024, 2048, 3072, 4080};
    for (unsigned axis = 0; axis < 2; ++axis) {
        for (unsigned si = 0; si < (axis ? 64 : 66); ++si) {
            for (unsigned pi = 0; pi < 6; ++pi) {
                unsigned scale = si < 64    ? 372 + (3293 - 372) * si / 63
                                 : si == 64 ? 4096
                                            : 8192,
                         phase = phases[pi];
                uint8_t map[256];
                unsigned count = 0;
                memset(raw, 0, sizeof raw);
                if (!axis) {
                    raw[4] = 55;
                    raw[6] = 1;
                    raw[8] = 59;
                    raw[11] = 55;
                    for (unsigned i = 0; i < 55; ++i) {
                        raw[12 + i] = i * 2;
                    }
                    unsigned p = phase;
                    for (unsigned src = 0; src < 55; ++src) {
                        p += scale;
                        unsigned n = p >> 12;
                        p &= 4095;
                        while (n--) {
                            map[count++] = src;
                        }
                    }
                } else {
                    raw[4] = 1;
                    raw[6] = 41;
                    for (unsigned y = 0; y < 41; ++y) {
                        unsigned at = 8 + y * 5;
                        raw[at] = 5;
                        raw[at + 3] = 1;
                        raw[at + 4] = y * 2;
                    }
                    unsigned p = (phase ^ 4095) + 4096, next = 0, src = 0;
                    count = 41 * scale >> 12;
                    for (unsigned output = 0; output < count; ++output) {
                        p -= 4096;
                        if (p <= 4095) {
                            do {
                                src = next++;
                                p += scale;
                            } while (p <= 4095);
                        }
                        assert(src < 41);
                        map[output] = src;
                    }
                    for (unsigned i = 0; i < count / 2; ++i) {
                        unsigned q = map[i];
                        map[i] = map[count - 1 - i];
                        map[count - 1 - i] = q;
                    }
                }
                assert(count && count <= 256);
                Segment plan[256];
                int step = (4194304 + scale / 2) / scale;
                if (axis) {
                    step = -step;
                }
                assert(step >= -32768 && step <= 32767);
                unsigned pieces = segments(map, count, step, plan);
                total += pieces;
                if (pieces > max_segments) {
                    max_segments = pieces;
                }
                for (unsigned i = 0; i < 128; ++i) {
                    unsigned word = palette[axis ? i / 2 : i % 64];
                    tex[i] = (((word >> 11) & 31) << 27) | (((word >> 6) & 31) << 19) |
                             (((word >> 1) & 31) << 11) | ((word & 1) ? 192 : 64);
                }
                for (unsigned i = 0; i < 76864; ++i) {
                    a[i] = b[i] = i < 32 || i >= 76832 ? 0xa55a : (uint16_t)(i * 73 + cases * 4051);
                }
                KiHitEffectVisual v = {!axis ? (int32_t)((32 * 4096 + (int)phase - 2048) * 16)
                                             : (100 * 4096 + 4080 - 2048) * 16,
                                       !axis ? (100 * 4096 - 2048) * 16
                                             : (int32_t)((100 * 4096 + (int)phase - 2048) * 16),
                                       scale,
                                       axis ? scale : 4096,
                                       1,
                                       0};
                ki_hit_effect_draw_raw(cpu, &v, raw, palette);
                hardware(gpu, plan, pieces, axis, count);
                for (unsigned i = 0; i < 76800; ++i) {
                    assertf(cpu[i] == gpu[i],
                            "SAMPLER axis%u scale%u phase%u case%u word%u cpu%04x gpu%04x", axis,
                            scale, phase, cases, i, cpu[i], gpu[i]);
                }
                for (unsigned i = 0; i < 32; ++i) {
                    assert(a[i] == 0xa55a && a[76832 + i] == 0xa55a && b[i] == 0xa55a &&
                           b[76832 + i] == 0xa55a);
                }
                ++cases;
            }
        }
    }
    unsigned max_rectangles = 0;
    for (unsigned si = 0; si < 66; ++si) {
        for (unsigned pi = 0; pi < 6; ++pi) {
            unsigned scale = si < 64    ? 372 + (3293 - 372) * si / 63
                             : si == 64 ? 4096
                                        : 8192,
                     px = phases[pi], py = phases[(pi + si + 3) % 6];
            uint8_t mx[256], my[256];
            unsigned nx = 0, ny = 16 * scale >> 12, p = px;
            for (unsigned src = 0; src < 16; ++src) {
                p += scale;
                unsigned count = p >> 12;
                p &= 4095;
                while (count--) {
                    mx[nx++] = src;
                }
            }
            p = (py ^ 4095) + 4096;
            unsigned next = 0, src = 0;
            for (unsigned output = 0; output < ny; ++output) {
                p -= 4096;
                if (p <= 4095) {
                    do {
                        src = next++;
                        p += scale;
                    } while (p <= (scale < 4096 ? 4095 : 2));
                }
                assert(src < 16);
                my[output] = src;
            }
            for (unsigned j = 0; j < ny / 2; ++j) {
                unsigned t = my[j];
                my[j] = my[ny - 1 - j];
                my[ny - 1 - j] = t;
            }
            Segment xs[256], ys[256];
            int step = (4194304 + scale / 2) / scale;
            unsigned cx = segments(mx, nx, step, xs), cy = segments(my, ny, -step, ys);
            if (cx * cy > max_rectangles) {
                max_rectangles = cx * cy;
            }
            memset(raw, 0, sizeof raw);
            raw[4] = 16;
            raw[6] = 16;
            unsigned at = 8;
            for (unsigned y = 0; y < 16; ++y) {
                unsigned row = at++, last = 0, x = 0;
                while (x < 16) {
                    while (x < 16 && (x + y) % 5 == 0) {
                        ++x;
                    }
                    if (x == 16) {
                        break;
                    }
                    unsigned first = x;
                    while (x < 16 && (x + y) % 5 != 0) {
                        ++x;
                    }
                    unsigned n = x - first;
                    raw[at++] = 0;
                    raw[at++] = first - last;
                    raw[at++] = n;
                    for (unsigned j = first; j < x; ++j) {
                        raw[at++] = ((y * 7 + j * 3) & 127) * 2;
                    }
                    last = x;
                }
                raw[row] = at - row;
                for (unsigned x = 0; x < 16; ++x) {
                    unsigned w = palette[(y * 7 + x * 3) & 127],
                             alpha = (x + y) % 5 ? ((w & 1) ? 192 : 64) : 0;
                    tex[y * 16 + x] = (((w >> 11) & 31) << 27) | (((w >> 6) & 31) << 19) |
                                      (((w >> 1) & 31) << 11) | alpha;
                }
            }
            assert(at <= sizeof raw);
            for (unsigned j = 0; j < 76864; ++j) {
                a[j] = b[j] = j < 32 || j >= 76832 ? 0xa55a : (uint16_t)(j * 997 + cases * 4051);
            }
            KiHitEffectVisual v = {(int32_t)((32 * 4096 + (int)px - 2048) * 16),
                                   (int32_t)((100 * 4096 + (int)py - 2048) * 16),
                                   scale,
                                   scale,
                                   1,
                                   0};
            ki_hit_effect_draw_raw(cpu, &v, raw, palette);
            hardware_2d(gpu, xs, cx, ys, cy, ny);
            for (unsigned j = 0; j < 76800; ++j) {
                assertf(cpu[j] == gpu[j],
                        "SAMPLER_2D scale%u px%u py%u case%u word%u cpu%04x gpu%04x", scale, px, py,
                        cases, j, cpu[j], gpu[j]);
            }
            for (unsigned j = 0; j < 32; ++j) {
                assert(a[j] == 0xa55a && a[76832 + j] == 0xa55a && b[j] == 0xa55a &&
                       b[76832 + j] == 0xa55a);
            }
            ++cases;
        }
    }
    debugf("SCENERY_SAMPLER_COMPLETE buffers=%u axis_cases=780 combined_cases=396 segments=%u "
           "max_segments=%u max_rectangles=%u original_primitive=1 exact=1 guards=1\n",
           cases, total, max_segments, max_rectangles);
    for (;;) {
    }
}
