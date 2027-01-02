#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { KI_BODY_STAGE_BYTES = 24576, KI_BODY_STAGE_PAD = 272 };
uint8_t *ki_n64_body_staging(unsigned player);
void ki_n64_retire_staged_body(unsigned player);

enum { KI_FIGHTER_DRAW_ORIGINAL, KI_FIGHTER_DRAW_FAST_FULL, KI_FIGHTER_DRAW_FAST_HALF };

unsigned ki_n64_fighter_draw_mode_get(void);
bool ki_resolution_cache_match(unsigned);
bool ki_resolution_prepared_half(unsigned);
bool ki_fighter_draw_boundary_admit(unsigned, int, int, int, unsigned);
