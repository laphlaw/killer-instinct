#include "projected_history.h"
#include "platform/n64/src/render/display/packed_color.h"
#include "core/stages.h"
#ifdef N64
#include <libdragon.h>
static unsigned reported;
#endif
static void full(const uint16_t *src, uint16_t *dst,
                 void (*fallback)(const uint16_t *, uint16_t *)) {
    if (fallback) {
        fallback(src, dst);
        return;
    }
    for (unsigned i = 0; i < 76800; ++i) {
        unsigned v = src[i];
        dst[i] = ((v >> 11) & 31) | ((v >> 1) & 992) | ((v & 62) << 9);
    }
}

unsigned ki_n64_projected_history(uint16_t *dst, const uint16_t *src, unsigned stage, int shift,
                                  unsigned flash, void (*fallback)(const uint16_t *, uint16_t *)) {
#ifdef N64
    /* Preserve the old inverse operation's device/CPU handoff even when none of
     * its pixels survive the immediately following original background paint. */
    rspq_wait();
#endif
    uintptr_t s = (uintptr_t)src, d = (uintptr_t)dst;
#ifdef N64
    s = PhysicalAddr(src);
    d = PhysicalAddr(dst);
#endif
    unsigned mode = 2;
    uintptr_t distance = s > d ? s - d : d - s;
    if ((stage != KI1_STAGE_DESERT_ROOFTOP && stage != KI1_STAGE_CASTLE_ROOFTOP) ||
        ((s | d) & 15) || distance < 153600) {
        full(src, dst, fallback);
        return mode;
    }
    /* Screen8: clear[0,top), image[top,top+240), solid[240+shift,240).
     * Screen6: clear[0,shift), image[shift,shift+204), solid[204+shift,240).
     * At/above the clear clamp only row239 survives. Flash10 overwrites all. */
    unsigned prior = stage == KI1_STAGE_DESERT_ROOFTOP ? shift >= 232 : shift >= 240 && flash != 10;
    mode = prior ? 1 : 0;
    if (prior) {
        const uint16_t *row = src + 239 * 320;
#ifdef N64
        data_cache_hit_writeback_invalidate(CachedAddr(row), 640);
        row = CachedAddr(row);
#endif
        uint16_t *target = dst + 239 * 320;
#ifdef N64
        target = CachedAddr(target);
#endif
        ki_pack4_copy(target, row, 320, 1);
#ifdef N64
        data_cache_hit_writeback(target, 640);
#endif
    }
#ifdef N64
    unsigned bit = 1u << (stage + mode * 10);
    if (!(reported & bit)) {
        reported |= bit;
        debugf("PROJECTED_HISTORY stage=%u mode=%u prior_pixels=%u source_retained=1\n", stage,
               mode, prior ? 320 : 0);
    }
#endif
    return mode;
}
