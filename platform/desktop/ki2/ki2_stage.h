#pragma once
#include <stddef.h>
#include <stdint.h>

/* Immutable relocated KI2 asset bytes. The address is the original load address,
 * not a host pointer. A compact stage bundle normally starts at 88618000. */
typedef struct {
    const uint8_t *data;
    size_t bytes;
    uint32_t address;
    uint8_t key_thresholds[8];
} Ki2StageAsset;

typedef struct {
    unsigned source_slot, source_mode, camera_divisor;
} Ki2StageMetadata;

/* KI2S v1 is a64-byte little-endian header followed by the unchanged relocated
 * 3808-sector main bundle. The opened view borrows the cache buffer. */
int ki2_stage_asset_open(Ki2StageAsset *asset, const uint8_t *cache, size_t bytes,
                         unsigned *source_slot, unsigned *source_mode, unsigned *camera_divisor);

/* All animation ownership lives here, independently of drawing frequency.
 * This plain-data state is suitable for an explicit host scene serializer. */
typedef struct {
    uint32_t draw_counter;
    uint8_t animation_kind, mode3, mode4, animation_phase;
} Ki2StageState;

void ki2_stage_state_init(Ki2StageState *state, unsigned source_mode);
/* Source BGR555 framebuffer, little-endian pixel words. Updates owned state once
 * per original background call. vertical is the caller's -7..7 row offset;
 * source_shake is signed887f56f4, used separately by mode4. Returns0 on invalid
 * source data/domain. No emulator, global state, or runtime code translation. */
int ki2_stage_draw(const Ki2StageAsset *asset, Ki2StageState *state, unsigned scroll, int vertical,
                   int source_shake, uint8_t framebuffer[320 * 240 * 2]);
