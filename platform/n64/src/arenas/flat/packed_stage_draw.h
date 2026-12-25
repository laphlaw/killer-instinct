#pragma once
#include "flat_stage.h"
#include "core/game/game.h"

/* Prepare a Warehouse fight frame at zero vertical offset, with no tint or
 * alternative consumer of the half plane. The ordinary prepare keeps a
 * materialized source available for other callers. */
void ki_n64_stage_prepare_warehouse(KiStage *stage, unsigned scroll);
void ki_n64_stage_prepare_shaking_warehouse(KiStage *stage, unsigned scroll);
void ki_n64_stage_forecast_warehouse(KiStage *stage, bool eligible);
/* On success the viewport is attached, and the caller must finish and fence
 * the draw before accessing the framebuffer or preparing another view. */
bool ki_n64_stage_queue_warehouse_warp(KiStage *stage, surface_t *fb);
bool ki_n64_stage_has_direct_warp(const KiStage *stage);

bool ki_n64_stage_materialize_stable(KiStage *stage, bool eligible);
void ki_stage_danger_prefetch(KiStage *stage, unsigned scroll, int vertical_offset,
                              unsigned danger);
bool ki_stage_danger_back(KiStage *stage, surface_t *frame, int vertical_offset, unsigned danger,
                          const KiGame *game,
                          bool (*copy)(const uint16_t *, surface_t *, const KiGame *),
                          void (*prepare)(surface_t *, const KiGame *), bool *fighters_prepared);
bool ki_stage_finisher_back(KiStage *stage, surface_t *frame, int vertical_offset,
                            const KiGame *game,
                            bool (*copy)(const uint16_t *, surface_t *, const KiGame *));
bool ki_stage_zero_danger_alpha(const KiStage *stage, surface_t *frame, unsigned danger);
