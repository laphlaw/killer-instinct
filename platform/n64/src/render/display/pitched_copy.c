#include "pitched_copy.h"
#include "platform/n64/src/arenas/layered/layered_validate.h"
#include "frame_normalize.h"
#include <string.h>
#ifdef N64
#include <libdragon.h>
#include "platform/n64/src/diagnostics/rsp_overlay_slots.h"
DEFINE_RSP_UCODE(rsp_pitched_copy);
static uint32_t overlay_id;
#endif
static unsigned stats[4]; /* calls, admitted, rows, rejected */

bool ki_n64_pitched_copy_init(void) {
#ifdef N64
    if (!overlay_id) {
        rspq_init();
        if (!ki_n64_rsp_overlay_slot_available()) {
            return false;
        }
        overlay_id = rspq_overlay_register(&rsp_pitched_copy);
    }
#endif
    return true;
}

void ki_n64_pitched_copy_release(void) {
#ifdef N64
    if (!overlay_id) {
        return;
    }
    rspq_wait();
    rspq_overlay_unregister(overlay_id);
    overlay_id = 0;
#endif
}

void ki_n64_pitched_copy_stats(unsigned out[4]) {
    memcpy(out, stats, sizeof stats);
}

static uintptr_t address(const void *p) {
    uintptr_t a = (uintptr_t)p;
#ifdef N64
    if ((a & 0xc0000000u) == 0x80000000u) {
        a &= 0x1fffffffu;
    }
#endif
    return a;
}

static int inside(uintptr_t p, size_t n, uintptr_t base, size_t bytes) {
    return p >= base && n <= bytes && p - base <= bytes - n;
}

static int apart(uintptr_t a, size_t na, uintptr_t b, size_t nb) {
    return a < b ? na <= b - a : nb <= a - b;
}

int ki_n64_pitched_copy(uint16_t *canvas, const uint8_t *bank, size_t bytes, const uint8_t *source,
                        unsigned first, unsigned rows, unsigned pitch) {
    ++stats[0];
    if (!rows) {
        return 1;
    }
    if (!canvas || !bank || !source || ((uintptr_t)canvas & 15) || first >= 240 ||
        rows > 240 - first || pitch < 648 || pitch > 4096 || (pitch & 7)) {
        goto rejected;
    }
#ifdef N64
    /* Uncached aliases deliberately use original CPU fallback. Cached source and
     * frame owners are published once with whole8KiBWBInv, not per-row walks. */
    if ((((uintptr_t)canvas & 0xe0000000u) != 0x80000000u) ||
        (((uintptr_t)bank & 0xe0000000u) != 0x80000000u) ||
        (((uintptr_t)source & 0xe0000000u) != 0x80000000u)) {
        goto rejected;
    }
#endif
    uintptr_t dst = address(canvas), src = address(bank), p = address(source),
              rounded = p & ~(uintptr_t)7;
    if (!apart(dst, 153600, src, bytes) ||
        !inside(rounded, (rows - 1) * (size_t)pitch + 648, src, bytes)) {
        goto rejected;
    }
#ifdef N64
    if (!inside(dst, 153600, 0, 8388608) || !inside(src, bytes, 0, 8388608)) {
        goto rejected;
    }
    if (!ki_n64_pitched_copy_init()) {
        goto rejected;
    }
    data_cache_writeback_invalidate_all();
    rspq_write(overlay_id, 0, p, dst + first * 640, rows, pitch);
    rspq_wait();
#else
    for (unsigned y = 0; y < rows; ++y) {
        for (unsigned x = 0; x < 320; ++x) {
            const uint8_t *q = source + y * pitch + x * 2;
            canvas[(first + y) * 320 + x] = (uint16_t)(q[0] | (unsigned)q[1] << 8);
        }
    }
#endif
    ++stats[1];
    stats[2] += rows;
    return 1;
rejected:
    ++stats[3];
    return 0;
}

static _Alignas(16) uint16_t validate_result[8];
static unsigned validate_counts[2]; /* RSP admitted, original CPU fallback */

void ki_n64_pitched_validation_stats(unsigned out[2]) {
    memcpy(out, validate_counts, sizeof validate_counts);
}

int ki_n64_pitched_bgr15_valid(const uint16_t *p, size_t words) {
#ifdef N64
    uintptr_t src = address(p), dst = address(validate_result);
    if (p && words == 76800 && !((uintptr_t)p & 15) &&
        (((uintptr_t)p & 0xe0000000u) == 0x80000000u) && inside(src, 153600, 0, 8388608) &&
        apart(src, 153600, dst, sizeof validate_result) && ki_n64_pitched_copy_init()) {
        data_cache_writeback_invalidate_all();
        rspq_write(overlay_id, 1, src, dst);
        rspq_wait();
        data_cache_hit_invalidate(validate_result, sizeof validate_result);
        unsigned bits = 0;
        for (unsigned i = 0; i < 8; ++i) {
            bits |= validate_result[i];
        }
        ++validate_counts[0];
        return !(bits & 0x8000);
    }
#endif
    ++validate_counts[1];
    return ki_n64_bgr15_valid(p, words);
}

void ki_n64_pitched_bgr15_normalize(uint16_t *p, size_t words) {
#ifdef N64
    uintptr_t src = address(p);
    if (p && words == 76800 && !((uintptr_t)p & 15) &&
        (((uintptr_t)p & 0xe0000000u) == 0x80000000u) && inside(src, 153600, 0, 8388608) &&
        ki_n64_pitched_copy_init()) {
        data_cache_writeback_invalidate_all();
        rspq_write(overlay_id, 2, src);
        rspq_wait();
        return;
    }
#endif
    ki_n64_normalize_bgr15_cpu(p, words);
}

bool ki_n64_copy_state(void *dst, const void *src, size_t first, size_t after, size_t bytes) {
#ifdef N64
    uintptr_t d = address(dst), s = address(src);
    if (first < 4096 || first > after || after > bytes || bytes - after < 32 || ((s | d) & 7) ||
        ((uintptr_t)src & 0xe0000000u) != 0x80000000u ||
        ((uintptr_t)dst & 0xe0000000u) != 0x80000000u || !inside(s, bytes, 0, 8388608) ||
        !inside(d, bytes, 0, 8388608) || !apart(d, bytes, s, bytes) ||
        !ki_n64_pitched_copy_init()) {
        return false;
    }
    /* DMA owns only whole destination cache lines. Flush both game
     * buffers once. Finish the unaligned edges after both transfers,
     * leaving the intervening projected worlds untouched. */
    size_t head = d & 8;
    size_t end = first - ((d + first) & 15u);
    size_t tail = after + ((0u - d - after) & 15u);
    size_t limit = bytes - ((d + bytes) & 15u);
    data_cache_writeback_invalidate_all();
    rspq_write(overlay_id, 3, s + head, d + head, end - head);
    rspq_write(overlay_id, 3, s + tail, d + tail, limit - tail);
    /* The RSP command waits for its final output DMA. No RDP command
     * accesses these buffers. Let the CPU finish the disjoint edge
     * lines while the RSP works, then wait for this copy alone. */
    rspq_syncpoint_t copied = rspq_syncpoint_new();
    rspq_flush();
    memcpy(dst, src, head);
    memcpy((uint8_t *)dst + end, (const uint8_t *)src + end, first - end);
    memcpy((uint8_t *)dst + after, (const uint8_t *)src + after, tail - after);
    memcpy((uint8_t *)dst + limit, (const uint8_t *)src + limit, bytes - limit);
    rspq_syncpoint_wait(copied);
    return true;
#else
    (void)dst;
    (void)src;
    (void)first;
    (void)after;
    (void)bytes;
    return false;
#endif
}
