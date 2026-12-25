#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>
#include "platform/n64/src/render/display/pitched_copy.h"
#include "platform/n64/src/render/display/frame_normalize.h"
#ifdef N64
#include <libdragon.h>
#include <malloc.h>
#include "platform/n64/src/diagnostics/rsp_overlay_slots.h"

bool ki_n64_rsp_overlay_slot_available(void) {
    return true;
}

#define say debugf

static uint64_t stamp(void) {
    return get_ticks();
}
#else
#define memalign(a, b) aligned_alloc(a, b)
#define say printf
#define assertf(c, ...) assert(c)

static uint64_t stamp(void) {
    return 0;
}
#endif
static void scalar(uint16_t *p, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        p[i] &= 0x7fff;
    }
}

int main(void) {
#ifdef N64
    debug_init_isviewer();
    timer_init();
    assert_memory_expanded();
#endif
    uint16_t *a = memalign(16, 153664), *b = memalign(16, 153664), *c = memalign(16, 153664);
    assert(a && b && c);
    const size_t sizes[] = {0, 1, 3, 4, 7, 2048, 76800};
    uint64_t old_time = 0, cpu_time = 0, rsp_time = 0;
    unsigned cases = 0;
    for (unsigned pattern = 0; pattern < 3; ++pattern) {
        for (unsigned offset = 0; offset < 8; ++offset) {
            for (unsigned size = 0; size < 7; ++size) {
                size_t n = sizes[size];
                for (unsigned i = 0; i < 76832; ++i) {
                    a[i] = b[i] = c[i] = i < 16 || i >= 76816 ? 0xa55a
                                         : pattern == 0       ? (uint16_t)(i * 4051 + offset * 997)
                                         : pattern == 1       ? 0xffff
                                                              : 0x8000;
                }
                uint16_t *pa = a + 8 + offset, *pb = b + 8 + offset, *pc = c + 8 + offset;
                uint64_t t = stamp();
                scalar(pa, n);
                old_time += stamp() - t;
                t = stamp();
                ki_n64_normalize_bgr15_cpu(pc, n);
                cpu_time += stamp() - t;
                if (n) {
                    pa[0] = pc[0] = 0x7fff;
                    pa[n - 1] = pc[n - 1] = 0;
                    /* Dirty target cachelines immediately before the DMA admission call.
                     * A missing writeback must not be hidden by the preceding whole-frame scans. */
                    pb[0] = 0xffff;
                    pb[n - 1] = 0x8000;
                }
                t = stamp();
                ki_n64_pitched_bgr15_normalize(pb, n);
                rsp_time += stamp() - t;
                for (unsigned i = 0; i < 76832; ++i) {
                    assertf(a[i] == b[i] && a[i] == c[i],
                            "Mask case%u word%u old%04x actual%04x cpu%04x", cases, i, a[i], b[i],
                            c[i]);
                }
                assert(ki_n64_pitched_bgr15_valid(pb, n));
                ++cases;
            }
        }
    }
    ki_n64_pitched_bgr15_normalize(NULL, 0);
#ifdef N64
    for (unsigned i = 0; i < 76832; ++i) {
        a[i] = b[i] = (uint16_t)(i * 997u);
    }
    scalar(a + 8, 76800);
    data_cache_hit_writeback_invalidate(b, 153664);
    ki_n64_pitched_bgr15_normalize(UncachedAddr(b + 8), 76800);
    for (unsigned i = 0; i < 76832; ++i) {
        assert(a[i] == b[i]);
    }
    ++cases;
#endif
    say("BGR_MASK_COMPLETE cases=%u exact=1 all16bit=1 dirty_source=1 guards=1 old_ticks=%llu "
        "cpu_ticks=%llu target_ticks=%llu\n",
        cases, (unsigned long long)old_time, (unsigned long long)cpu_time,
        (unsigned long long)rsp_time);
#ifdef N64
    for (;;) {
    }
#else
    free(a);
    free(b);
    free(c);
#endif
}
