#include "selection_background.h"
#include "platform/n64/src/diagnostics/rsp_overlay_slots.h"
#include <libdragon.h>

DEFINE_RSP_UCODE(rsp_selection_background);
static uint32_t overlay;

int ki_n64_selection_background(const uint8_t *source, uint16_t *output) {
    enum { BYTES = 320 * 240 * 2 };

    if (!source || !output) {
        return 0;
    }
    uintptr_t src = PhysicalAddr(source), dst = PhysicalAddr(output);
    uintptr_t distance = src > dst ? src - dst : dst - src;
    if ((src & 7) || (dst & 15) || distance < BYTES) {
        return 0;
    }
    if (!overlay) {
        if (!ki_n64_rsp_overlay_slot_available()) {
            return 0;
        }
        rspq_init();
        overlay = rspq_overlay_register(&rsp_selection_background);
    }
    /* Source may be dirty, or supplied via its uncached alias. Complete output
     * cachelines are relinquished before DMA; no stale eviction can undo it. */
    data_cache_hit_writeback(CachedAddr(source), BYTES);
    data_cache_hit_writeback_invalidate(CachedAddr(output), BYTES);
    rspq_write(overlay, 0, src, dst);
    rspq_wait();
    return 1;
}

void ki_n64_selection_background_release(void) {
    if (!overlay) {
        return;
    }
    rspq_wait();
    rspq_overlay_unregister(overlay);
    overlay = 0;
}
