#pragma once
#include "cpu_render_controls.h"
/* Private applied-frame state: only commit writes it. Never mutate from a pixel loop. */
extern unsigned ki_cpu_hud_fast_applied;
extern unsigned ki_cpu_render_counts_raw[6];
void ki_n64_cpu_frame_publish(volatile const void *pixels, unsigned long bytes);
