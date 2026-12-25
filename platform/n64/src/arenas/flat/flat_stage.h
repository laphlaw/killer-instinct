#pragma once
#include <libdragon.h>
#include "platform/n64/src/arenas/arena_catalog.h"

/* Native arcade stage only: no reference game's characters or atmosphere. */
typedef struct {
    uint32_t load_us, references_us, rsp_enqueue_us, rsp_completed_us;
    uint32_t warp_cpu_us, warp_completed_us, prior_gpu_wait_us;
    uint32_t decodes, warps;
} KiStageMetrics;

/* Production retains these existing render allocations across UI/audio phases;
 * diagnostic/default callers keep the original owned allocation lifetime. */
enum { KI_STAGE_MEDIA_SCRATCH_BYTES = 320 * 240 * 2 + 1024 };

typedef struct {
    surface_t image, interpolated;
    uint16_t *half_pixels;
    uint32_t *references;
} KiStageWorkspace;

typedef struct {
    unsigned arena;
    KiStageWorkspace *workspace;
    uint8_t *cache;
    int cache_bytes;
    uint16_t *half_pixels;
    uint32_t *references;
    rspq_block_t *warp_commands;
    int frame, scroll, vertical_offset;
    const int8_t *motion;
    surface_t image, interpolated;
    bool serial_profile, borrowed_cache;
    KiStageMetrics metrics;
} KiStage;

void ki_stage_init(KiStage *stage);
/* Borrow an already loaded exact KIGC bank; caller retains storage on close. */
void ki_stage_init_arena_buffer(KiStage *, unsigned arena, void *bank, int bytes);
/* Adopt the first live renderer allocations; workspace must initially be zero. */
void ki_stage_retain_workspace(KiStage *, KiStageWorkspace *);
void ki_stage_init_arena_buffer_workspace(KiStage *, unsigned arena, void *bank, int bytes,
                                          KiStageWorkspace *);
/* Caller closes the old arena first; exactly one lossless bank stays resident. */
void ki_stage_init_arena(KiStage *stage, unsigned arena);
unsigned ki_stage_camera_scroll(unsigned arena, int32_t camera_x_q8);
/* prepare must run outside a framebuffer attach; draw inside one. */
void ki_stage_prepare(KiStage *stage, unsigned scroll);
void ki_stage_draw(const KiStage *stage);
/* The playable decoder can expose a completed plane for the direct-copy path. */
bool ki_n64_stage_copy_source_ready(const KiStage *stage);
void ki_stage_close(KiStage *stage);
/* Phase isolation deliberately changes scheduling. Use separately from FPS. */
void ki_stage_set_serial_profile(KiStage *stage, bool enabled);
