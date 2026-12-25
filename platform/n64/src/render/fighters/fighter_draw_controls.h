#pragma once
#include <stdbool.h>

enum { KI_FIGHTER_DRAW_ORIGINAL, KI_FIGHTER_DRAW_FAST_FULL, KI_FIGHTER_DRAW_FAST_HALF };

unsigned ki_n64_fighter_draw_mode_get(void);
bool ki_resolution_cache_match(unsigned);
bool ki_resolution_prepared_half(unsigned);
bool ki_fighter_draw_boundary_admit(unsigned, int, int, int, unsigned);
