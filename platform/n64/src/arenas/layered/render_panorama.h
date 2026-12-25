#ifndef KI_RENDER_PANORAMA_H
#define KI_RENDER_PANORAMA_H
/* RSP copy of the Chicago Rooftop panorama. */
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const uint8_t *source;
    uint16_t *destination;
    unsigned rows, pan;
} KiRenderPanoramaBand;

typedef struct {
    unsigned bands, rows, dma_bytes, cache_us, queue_us;
} KiRenderPanoramaStats;

typedef struct {
    unsigned calls, visible_rows, wrap_rows, mode_rows, rejected, commands, rows, dma_bytes;
} KiRenderPanoramaCounters;

extern KiRenderPanoramaCounters ki_render_panorama;
/* Synchronous optional exact LE16 panorama copy. Source is rowbase, pitch1928,
 * wrapwidth960; pan0..959. Complete640B destination rows lie in a disjoint
 * complete16-aligned153600B canvas; stable source bank bounds include all
 * rounded DMA windows. Validate ALL bands before writes; zero bands succeeds
 * without accessing buffers. Rejection leaves pixels unchanged for scalar
 * fallback. Previous GPU users must be finished; no CPU buffer access until
 * return. Platform implementation owns cache/DMA and the final batch wait. */
int ki_render_panorama_run(uint16_t *, size_t, const void *, size_t, const KiRenderPanoramaBand *,
                           unsigned, KiRenderPanoramaStats *);
#endif
