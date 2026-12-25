#include "chicago_rooftop_display.h"
#include "platform/n64/src/diagnostics/profiling/feedback_region.h"
#include "platform/n64/src/render/display/packed_color.h"
#include "core/stages.h"
#include <ki_platform.h>
#include <assert.h>
#include <string.h>
#ifdef N64
#include <libdragon.h>
#include "platform/n64/src/arenas/flat/stage_decode_rsp.h"
#endif
static uintptr_t address(const void *p) {
#ifdef N64
    return PhysicalAddr(p);
#else
    return (uintptr_t)p;
#endif
}

static int apart(const void *a, size_t na, const void *b, size_t nb) {
    uintptr_t x = address(a), y = address(b);
    return x < y ? na <= y - x : nb <= x - y;
}

static int inside(const void *p, size_t n, const void *bank, size_t bytes) {
    uintptr_t x = address(p), base = address(bank);
    return x >= base && n <= bytes && x - base <= bytes - n;
}

int ki_chicago_rooftop_display_bind(KiChicagoRooftopDisplay *d, KiChicagoRooftopAdapter *s,
                                    KiGame *k, const void *bank, size_t bytes) {
    if (!d || !s || !k || !bank || !s->ready || ((uintptr_t)d & 7) || ((uintptr_t)k & 7) ||
        !inside(d, sizeof *d, bank, bytes) || !inside(k, sizeof *k, bank, bytes) ||
        !apart(d, sizeof *d, k, sizeof *k)) {
        return 0;
    }
    memset(d, 0, sizeof *d);
    d->s = s;
    d->key = k;
    d->bank = bank;
    d->bank_bytes = bytes;
    return 1;
}

int ki_chicago_rooftop_display_allow(KiChicagoRooftopDisplay *d, uint16_t *p, size_t bytes) {
    if (!d || !d->s || !p || bytes < 153600 || ((uintptr_t)p & 15)) {
        return 0;
    }
    KiChicagoRooftopAdapter *s = d->s;
    if (!apart(p, 153600, d->bank, d->bank_bytes) || !apart(p, 153600, s->bgr, 153600) ||
        !apart(p, 153600, s->graph, 153600) || !apart(p, 153600, s->materials, 154112) ||
        !apart(p, 153600, s->asset, 19200)) {
        return 0;
    }
    for (unsigned i = 0; i < 3; ++i) {
        if (d->dest[i] == p) {
            return 1;
        }
    }
    for (unsigned i = 0; i < 3; ++i) {
        if (d->dest[i] && !apart(p, 153600, d->dest[i], 153600)) {
            return 0;
        }
    }
    for (unsigned i = 0; i < 3; ++i) {
        if (!d->dest[i]) {
            d->dest[i] = p;
            return 1;
        }
    }
    return 0;
}

static void prior_row(const uint16_t *in, uint16_t *out) {
    ki_pack4_copy(out + 239 * 320, in + 239 * 320, 320, 1);
}

void ki_chicago_rooftop_display_invalidate(KiChicagoRooftopDisplay *d) {
    if (d) {
        d->valid = 0;
    }
}

int ki_chicago_rooftop_display_tick_end(KiChicagoRooftopDisplay *d, KiGame *g,
                                        KiChicagoRooftopActorsDraw actors, void *ctx,
                                        uint64_t epoch) {
    if (!d || !d->s) {
        return 0;
    }
    d->valid = 0;
    KiChicagoRooftopAdapter *s = d->s;
    if (!s->ready || !g || !actors || !s->pending_tick ||
        g->simulation.tick != s->before_tick + 1) {
        return 0;
    }
    s->pending_tick = 0;
    if (g->simulation.stage != KI1_STAGE_CHICAGO_ROOFTOP ||
        g->simulation.stage_fall_scene.disabled) {
        return 1;
    }
    if (ki_feedback_region_mode || (g->projected_scene7.feedback_installed &&
                                    g->projected_scene7.feedback_tick == g->simulation.tick)) {
        return 0;
    }
    memcpy(d->row, s->tick_rgba + 239 * 320, sizeof d->row);
    KiChicagoRooftopConvert old = s->inverse;
    int shift = g->projected_scene7.screen.vertical_shift;
    if (shift >= -305 && shift <= 258) {
        s->inverse = prior_row;
    }
    int ok = ki_chicago_rooftop_compose(s, s->tick_rgba, g, actors, ctx);
    s->inverse = old;
    if (!ok) {
        return 0;
    }
    ki_projected_scene7_feedback_rgba(&g->projected_scene7, g->simulation.tick, s->tick_rgba);
    memcpy(d->key, g, sizeof *g);
    d->actors = actors;
    d->ctx = ctx;
    d->epoch = epoch;
    d->valid = 1;
    return 1;
}

int ki_chicago_rooftop_display_copy(KiChicagoRooftopDisplay *d, uint16_t *p, const KiGame *g,
                                    KiChicagoRooftopActorsDraw actors, void *ctx, uint64_t epoch) {
    if (!d || !d->s) {
        return 0;
    }
    KiChicagoRooftopAdapter *s = d->s;
    if (!d->valid || !s->ready || !g || !p || s->pending_tick || ki_feedback_region_mode ||
        g->simulation.stage != KI1_STAGE_CHICAGO_ROOFTOP ||
        g->simulation.stage_fall_scene.disabled || epoch != d->epoch || actors != d->actors ||
        ctx != d->ctx || (p != d->dest[0] && p != d->dest[1] && p != d->dest[2]) ||
        memcmp(g, d->key, sizeof *g)) {
        return 0;
    }
    int shift = g->projected_scene7.screen.vertical_shift;
    if (shift < -305 || shift > 258) {
        return 0;
    }
    if (shift > 254) {
        for (unsigned x = 0; x < 320; ++x) {
            if ((p[239 * 320 + x] & 0xfffe) != (d->row[x] & 0xfffe)) {
                return 0;
            }
        }
    }
#ifdef N64
    return stage_decode_rsp_copy_frame(s->tick_rgba, p);
#else
    memcpy(p, s->tick_rgba, 153600);
    ki_cpu_write_end(p, 153600);
    return 1;
#endif
}
