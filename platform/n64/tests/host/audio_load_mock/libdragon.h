#pragma once
#include <assert.h>
#include <stdint.h>

#define assertf(condition, ...) assert(condition)
#define TICKS_PER_SECOND 1000000u
#define TICKS_FROM_MS(ms) (1000u * (ms))
#define TIMER_MICROS(ticks) (ticks)
#define PhysicalAddr(buffer) ((uintptr_t)(buffer))

typedef struct {
    void *buffer;
} surface_t;

uint64_t get_ticks(void);
int audio_get_queued_buffers(void);
int audio_get_buffer_length(void);
int audio_get_frequency(void);
surface_t display_get_current_framebuffer(void);
void debugf(const char *, ...);
