#ifndef KI_NATIVE_FRAME_HOST_LIBDRAGON_H
#define KI_NATIVE_FRAME_HOST_LIBDRAGON_H
/* Host-only ABI adapter for actual core/fighters.c. Rendering code is unmodified.
 * RDRAM cache management and cartridge I/O are not exercised by this harness. */
#include <stdint.h>
#include <stddef.h>
#include <assert.h>

typedef struct {
    void *buffer;
} KiSurface;

#define ki_cpu_address(p) (p)
#define ki_assert(condition, ...) assert(condition)
#define ki_ticks_to_us(ticks) (ticks)

static inline uint64_t ki_ticks(void) {
    return 0;
}

static inline void ki_cpu_read_begin(void *p, size_t bytes) {
    (void)p;
    (void)bytes;
}

static inline void ki_cpu_write_end(void *p, size_t bytes) {
    (void)p;
    (void)bytes;
}

void *ki_asset_load(const char *path, int *size);
#endif
