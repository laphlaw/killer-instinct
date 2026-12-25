#pragma once
#include <stdint.h>
/* Opt-in trial. Call only after producers have relinquished CPU ownership of
 * DMA destinations, as in the existing renderer protocol. */
void ki_n64_frame_acquire(volatile const void *pixels, unsigned long bytes);
extern uint64_t ki_n64_acquire_ticks;
extern unsigned ki_n64_acquire_calls;
