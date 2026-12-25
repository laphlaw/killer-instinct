/* Exact N64 pitched-row backend; original CPU painter is the fallback. */
#include "runtime/layered_stage.h"
#include "platform/n64/src/render/display/pitched_copy.h"
#include <limits.h>
#ifndef KI_PITCH_CPU
#define KI_PITCH_CPU __real_ki_layered_panorama
#endif
void KI_PITCH_CPU(uint16_t[76800], const KiLayeredAsset *, const KiLayeredView *);

static uintptr_t address(const void *p) {
    uintptr_t a = (uintptr_t)p;
#ifdef N64
    if ((a & 0xc0000000u) == 0x80000000u) {
        a &= 0x1fffffffu;
    }
#endif
    return a;
}

static int apart(uintptr_t a, size_t na, uintptr_t b, size_t nb) {
    return a < b ? na <= b - a : nb <= a - b;
}

void ki_n64_layered_panorama(uint16_t *p, const KiLayeredAsset *a, const KiLayeredView *v) {
    if (!p || !a || !v || !a->bundle || a->bytes < 8) {
        goto cpu;
    }
    if (!apart(address(p), 153600, address(a), sizeof *a) ||
        !apart(address(p), 153600, address(v), sizeof *v)) {
        goto cpu;
    }
    const int16_t *d = a->fields;
    int stride = d[0], height = d[3];
    if (stride < 648 || stride > 4096 || (stride & 7) || height <= 0 || height > 240) {
        goto cpu;
    }
    int64_t shift = (int64_t)(stride >> 2) - v->origin_x;
    if (shift < INT32_MIN || shift > INT32_MAX) {
        goto cpu;
    }
    const uint8_t *raw = a->bundle + 4;
    uint32_t root =
        (uint32_t)raw[0] | (uint32_t)raw[1] << 8 | (uint32_t)raw[2] << 16 | (uint32_t)raw[3] << 24;
    int64_t offset = (int64_t)root - 0x88600000 + shift * 2 + (int64_t)d[1] * stride;
    uint64_t extent = (uint64_t)(height - 1) * stride + 640;
    if (offset < 0 || (uint64_t)offset > a->bytes || extent > a->bytes - (size_t)offset) {
        goto cpu;
    }
    int64_t top = (int64_t)d[2] + (v->shake >> 1), last = top + height;
    if (top >= 240 || last <= 0) {
        goto cpu;
    }
    unsigned skipped = top < 0 ? (unsigned)-top : 0, first = top < 0 ? 0 : (unsigned)top;
    unsigned rows = (unsigned)(last > 240 ? 240 : last) - first;
    if (ki_n64_pitched_copy(p, a->bundle, a->bytes,
                            a->bundle + (size_t)offset + (size_t)skipped * stride, first, rows,
                            (unsigned)stride)) {
        return;
    }
cpu:
    KI_PITCH_CPU(p, a, v);
}
