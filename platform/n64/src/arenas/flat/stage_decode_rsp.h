#ifndef KI_STAGE_DECODE_RSP_H
#define KI_STAGE_DECODE_RSP_H

#include <stdint.h>
#ifdef N64
#include <stdbool.h>
#include <rspq.h>
/* Pass NULL when the consumer reads the copy on the same RSP queue. */
bool stage_decode_rsp_queue_published_copy(const uint16_t *source, uint16_t *output,
                                           rspq_syncpoint_t *completion);
#endif

void stage_decode_rsp_init(void);
void stage_decode_rsp_credits_half(const uint16_t *source, uint16_t *output);

/* Enqueue a complete 320x240 coarse image and exact KI half-color image.
 * The 4,800 references are absolute pixel offsets into the raw RGBA5551 key
 * bank. Keep both inputs alive and unchanged until the RSP queue finishes.
 * Both output buffers must be 8-byte aligned and hold 76,800 pixels. The
 * caller owns image-border guards. Shared cacheline neighbors are preserved
 * for outputs aligned8but not16bytes. Earlier device users must be complete.
 * Subsequent RDP commands can consume the
 * outputs in queue order; CPU readers must wait and use an invalidated cache.
 */
void stage_decode_rsp_decode(const uint16_t *keys, const uint32_t *absolute_refs,
                             uint16_t *raw_output, uint16_t *half_output);

/* Synchronously convert one complete320x240 native-endian BGR555 frame to
 * RGBA5551, preserving the original color bits and setting alpha. Inputs must
 * be8-byte aligned and either identical (in place) or disjoint. Source bytes
 * remain unchanged when disjoint, including borrowed media-cache images.
 * Previous GPU users must be finished before this call; neither buffer may
 * be accessed while it runs. Cache ownership is handled here; on return both
 * CPU and display may read the output. Lazily registers the shared overlay.
 */
void stage_decode_rsp_to_rgba(const uint16_t *source, uint16_t *output);

/* Same complete-frame/cache/alignment/overlap contract, inverse channel map.
 * Alpha is discarded; BGR highbit15 is zero because source has15colorbits. */
void stage_decode_rsp_to_bgr(const uint16_t *source, uint16_t *output);
void stage_decode_rsp_close(void);

/* Aligned16, disjoint complete320x240buffers. Converts selected whole rows
 * synchronously; caller preserves dirty unselected rows before later actor
 * cache invalidation. Previous GPU users must have finished. */
/* Exact full RGBA byte copy including alpha. Complete16-byte-aligned, disjoint
 * buffers, previous GPU users finished. Returns0 on invalid alignment/physical
 * overlap without writes; handles dirty cached/uncached aliases before DMA. */
int stage_decode_rsp_copy_frame(const uint16_t *, uint16_t *);
/* The UI relinquishes the CPU data cache before replacing its full canvas. */
int stage_decode_rsp_copy_canvas(const uint16_t *, uint16_t *);

typedef struct {
    unsigned rows, commands, cache_us, queue_us;
} KiRspRowsStats;

void stage_decode_rsp_rows_rgba(const uint16_t *, uint16_t *, const uint8_t[240], KiRspRowsStats *);
/* Command5 low-level queue API, only for validated panorama backend requests.
 * One final wait after all bands returns ownership in painter order. */
void stage_decode_rsp_panorama_queue(uintptr_t, uintptr_t, unsigned, unsigned);
void stage_decode_rsp_panorama_wait(void);

#endif
