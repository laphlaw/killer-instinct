/* Optional exact platform panorama backend; reuse qualified Chicago Rooftop command5.
 * CPU fallback is the frozen accepted 3376 row implementation. */
#include "runtime/projected_draw.h"
#include "render_panorama.h"
#include "core/render_rows.h"
#include "core/stages.h"
#include <libdragon.h>
#include <string.h>
int ki_panorama_cpu_screen8_background(uint16_t *, const KiProjectedScreen8Asset *,
                                       const KiProjectedScreen8 *);
int ki_panorama_cpu_screen6_background(uint16_t *, const KiProjectedScreen6Asset *,
                                       const KiProjectedScreen6 *);
static unsigned reported;

static int run(unsigned stage, uint16_t *p, const KiProjectedAsset *a, KiRenderPanoramaBand *b,
               unsigned count) {
    KiRenderPanoramaStats stats;
    ++ki_render_panorama.calls;
    for (unsigned i = 0; i < count; ++i) {
        ki_render_panorama.visible_rows += b[i].rows;
        if (b[i].pan > 640) {
            ki_render_panorama.wrap_rows += b[i].rows;
        }
    }
    if (ki_feedback_region_mode) {
        ++ki_render_panorama.mode_rows;
        return 0;
    }
    if (!ki_render_panorama_run(p, 153600, a->bundle, a->bytes, b, count, &stats)) {
        ++ki_render_panorama.rejected;
        return 0;
    }
    ki_render_panorama.commands += stats.bands;
    ki_render_panorama.rows += stats.rows;
    ki_render_panorama.dma_bytes += stats.dma_bytes;
    if (stats.rows && !(reported & (1u << stage))) {
        reported |= 1u << stage;
        debugf("PANORAMA_RSP_ADMITTED stage=%u rows=%u bands=%u cache_us=%u queue_us=%u exact=1\n",
               stage, stats.rows, stats.bands, stats.cache_us, stats.queue_us);
    }
    return 1;
}

int __wrap_ki_projected_screen8_background(uint16_t *p, const KiProjectedScreen8Asset *a,
                                           const KiProjectedScreen8 *s) {
    if (!p || !a || !a->source || !s || a->source->original_stage != KI1_STAGE_DESERT_ROOFTOP) {
        return 0;
    }
    int top = 8 + s->vertical_shift, pan = s->pan % 960;
    if (pan < 0) {
        pan += 960;
    }
    int first = top < 0 ? 0 : top, last = top + 240;
    if (last > 240) {
        last = 240;
    }
    KiRenderPanoramaBand bands[1];
    unsigned count = 0;
    if (first < last) {
        bands[count++] =
            (KiRenderPanoramaBand){a->source->bundle + a->background + (size_t)(first - top) * 1928,
                                   p + first * 320, (unsigned)(last - first), (unsigned)pan};
    }
    if (!run(8, p, a->source, bands, count)) {
        return ki_panorama_cpu_screen8_background(p, a, s);
    }
    if (top > 0) {
        memset(p, 0, (top >= 240 ? 239u : (unsigned)top) * 640);
    }
    int solid = 240 + s->vertical_shift;
    if (solid < 0) {
        solid = 0;
    }
    for (int y = solid; y < 240; ++y) {
        for (unsigned x = 0; x < 320; ++x) {
            p[y * 320 + x] = 32;
        }
    }
    return 1;
}

int __wrap_ki_projected_screen6_background(uint16_t *p, const KiProjectedScreen6Asset *a,
                                           const KiProjectedScreen6 *s) {
    if (!p || !a || !a->source || !s || a->source->original_stage != KI1_STAGE_CASTLE_ROOFTOP) {
        return 0;
    }
    const int top[2] = {0, 100}, height[2] = {100, 104};
    const unsigned offset[2] = {0, 192800};
    KiRenderPanoramaBand bands[2];
    unsigned count = 0;
    for (unsigned i = 0; i < 2; ++i) {
        int start = top[i] + s->vertical_shift, pan = s->pan[i] % 960;
        if (pan < 0) {
            pan += 960;
        }
        int first = start < 0 ? 0 : start, last = start + height[i];
        if (last > 240) {
            last = 240;
        }
        if (first < last) {
            bands[count++] = (KiRenderPanoramaBand){
                a->source->bundle + a->background + offset[i] + (size_t)(first - start) * 1928,
                p + first * 320, (unsigned)(last - first), (unsigned)pan};
        }
    }
    if (!run(6, p, a->source, bands, count)) {
        return ki_panorama_cpu_screen6_background(p, a, s);
    }
    int first = s->vertical_shift;
    if (first > 0) {
        memset(p, 0, (first >= 240 ? 239u : (unsigned)first) * 640);
    }
    int solid = 204 + s->vertical_shift;
    if (solid < 0) {
        solid = 0;
    }
    for (int y = solid; y < 240; ++y) {
        memset(p + y * 320, 0, 640);
    }
    return 1;
}
