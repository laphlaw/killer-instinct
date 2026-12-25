#pragma once
#include "flat_stage.h"

enum {
    KI_BG_HALF_MODE,
    KI_BG_PIPELINE,
    KI_BG_RAW,
    KI_BG_DIRECT,
    KI_BG_SKULL_CHAMBER,
    KI_BG_OPTION_COUNT
};

enum { KI_BG_HALF_ORIGINAL27, KI_BG_HALF_DIRECT19, KI_BG_HALF_DOMAIN7 };

/* Requested switches; dependencies affect actual dispatch, never correctness guards. */
unsigned ki_n64_bg_controls_get(unsigned option);
void ki_n64_bg_controls_set(unsigned option, unsigned value);
bool ki_n64_bg_controls_try_set(unsigned option, unsigned value);
unsigned ki_n64_bg_controls_error(void);
bool ki_n64_bg_controls_raw_allocated(void);
void ki_n64_bg_controls_preset(unsigned recommended);
unsigned ki_n64_bg_controls_epoch(void);
/* Last actual decoder dispatch: half, pipeline, nearest, command, load sequence. */
unsigned ki_n64_bg_controls_actual(unsigned field);
void ki_n64_bg_controls_loaded(void);
void ki_n64_bg_controls_decode(unsigned nearest, unsigned half, unsigned pipeline,
                               unsigned command);
/* Paused/debug only. Waits and reports actual coarse/half hashes and exact-half errors. */
void ki_n64_bg_controls_audit(const KiStage *stage);

void ki_stage_nearest_enable(unsigned enabled);
unsigned ki_stage_nearest_active(void);
unsigned ki_stage_nearest_available(const KiStage *stage);
void ki_stage_nearest_stats(unsigned *out, unsigned count);
uint32_t ki_stage_nearest_validated_fingerprint(void);
