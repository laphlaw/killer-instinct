/* Exact optional panorama backend; platform-owned DMA/cache, portable host model.
 * No gameplay state. Shared painter owns clipping, order and scalar fallback. */
#include "render_panorama.h"
#include <string.h>
#ifdef N64
#include <libdragon.h>
#include "platform/n64/src/arenas/flat/stage_decode_rsp.h"
#endif
KiRenderPanoramaCounters ki_render_panorama;

static uintptr_t physical(const void *p) {
#ifdef N64
    return PhysicalAddr(p);
#else
    return (uintptr_t)p;
#endif
}

static int inside(uintptr_t p, size_t n, uintptr_t base, size_t bytes) {
    return p >= base && n <= bytes && p - base <= bytes - n;
}

static int apart(uintptr_t a, size_t na, uintptr_t b, size_t nb) {
    return a < b ? na <= b - a : nb <= a - b;
}

int ki_render_panorama_run(uint16_t *canvas, size_t capacity, const void *bank, size_t bytes,
                           const KiRenderPanoramaBand *b, unsigned count,
                           KiRenderPanoramaStats *stats) {
    if (!stats) {
        return 0;
    }
    memset(stats, 0, sizeof *stats);
    if (!count) {
        return 1;
    }
    if (!canvas || !bank || !b || count > 2 || capacity < 153600) {
        return 0;
    }
    uintptr_t dst = physical(canvas), src = physical(bank);
    if ((dst & 15) || !apart(dst, 153600, src, bytes)) {
        return 0;
    }
    for (unsigned i = 0; i < count; ++i) {
        uintptr_t p = physical(b[i].source), q = physical(b[i].destination);
        unsigned rows = b[i].rows;
        if (!b[i].source || !b[i].destination || !rows || rows > 240 || b[i].pan >= 960 ||
            !inside(p & ~(uintptr_t)7, (rows - 1) * 1928u + 1928u, src, bytes) ||
            !inside(q, rows * 640u, dst, 153600) || (q - dst) % 640) {
            return 0;
        }
        for (unsigned j = 0; j < i; ++j) {
            if (!apart(q, rows * 640u, physical(b[j].destination), b[j].rows * 640u)) {
                return 0;
            }
        }
    }
#ifdef N64
    uint64_t start = get_ticks();
    for (unsigned i = 0; i < count; ++i) {
        /* Source is allowed dirty; publish only exact aligned source windows. */
        uintptr_t base = (uintptr_t)CachedAddr(b[i].source);
        unsigned pan = b[i].pan;
        if (pan <= 640) {
            uintptr_t p = (base + pan * 2u) & ~(uintptr_t)7;
            for (unsigned y = 0; y < b[i].rows; ++y) {
                data_cache_hit_writeback((void *)(p + y * 1928u), 648);
            }
        } else {
            unsigned left = (960 - pan) * 2u, right = 640 - left;
            uintptr_t p = base + pan * 2u;
            unsigned lw = (left + (p & 7) + 7) & ~7u, rw = (right + (base & 7) + 7) & ~7u;
            for (unsigned y = 0; y < b[i].rows; ++y) {
                data_cache_hit_writeback((void *)((p & ~(uintptr_t)7) + y * 1928u), lw);
                data_cache_hit_writeback((void *)((base & ~(uintptr_t)7) + y * 1928u), rw);
            }
        }
        /* Complete rows share no16-byte cacheline with untouched rows. */
        data_cache_hit_writeback_invalidate(CachedAddr(b[i].destination), b[i].rows * 640u);
    }
    stats->cache_us = TIMER_MICROS(get_ticks() - start);
    start = get_ticks();
    for (unsigned i = 0; i < count; ++i) {
        stage_decode_rsp_panorama_queue(physical(b[i].source), physical(b[i].destination),
                                        b[i].rows, b[i].pan);
    }
    stage_decode_rsp_panorama_wait();
    stats->queue_us = TIMER_MICROS(get_ticks() - start);
#else
    /* Host admission/ordering model only. Native DMA/vector proof is separate. */
    for (unsigned i = 0; i < count; ++i) {
        for (unsigned y = 0; y < b[i].rows; ++y) {
            for (unsigned x = 0; x < 320; ++x) {
                const uint8_t *p = b[i].source + y * 1928u + ((b[i].pan + x) % 960u) * 2u;
                b[i].destination[y * 320u + x] = (uint16_t)(p[0] | (unsigned)p[1] << 8);
            }
        }
    }
#endif
    stats->bands = count;
    for (unsigned i = 0; i < count; ++i) {
        stats->rows += b[i].rows;
    }
    /* Exact rounded raw input lengths plus compact640 per output row. */
    for (unsigned i = 0; i < count; ++i) {
        uintptr_t p = physical(b[i].source);
        unsigned pan = b[i].pan;
        if (pan <= 640) {
            stats->dma_bytes += b[i].rows * 1288u;
        } else {
            unsigned left = (960 - pan) * 2u, right = 640 - left;
            unsigned lw = (left + ((p + pan * 2u) & 7) + 7) & ~7u, rw = (right + (p & 7) + 7) & ~7u;
            stats->dma_bytes += b[i].rows * (lw + rw + 640u);
        }
    }
    return 1;
}
