#pragma once
#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>

#define KI_STAGE_LZMA UINT32_C(0x4b495333)  /* KIS3 */
#define KI_STAGE_PAGED UINT32_C(0x4b495334) /* KIS4 */

typedef struct KiStagePreload KiStagePreload;
/* borrowed reports possible writes to memory even when setup fails. */
KiStagePreload *ki_n64_stage_preload_begin(const char *path, void *memory, size_t bytes,
                                           bool *borrowed);
bool ki_n64_stage_preload_step(KiStagePreload *preload);
unsigned ki_n64_stage_preload_stop(KiStagePreload *preload);

bool ki_n64_cold_asset_load(FILE *file, unsigned length, void *buffer, unsigned capacity,
                            int *bytes, const KiStagePreload *preload);
