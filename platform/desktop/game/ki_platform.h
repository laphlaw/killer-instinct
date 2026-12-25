#pragma once
/* Modern software-renderer/host contract. No OS headers or device APIs.
 * Platform adapters supply the monotonic microsecond clock and audio device.
 * N64 uses its own KiSurface contract and explicit KI1-only build. */
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <assert.h>
#include <stdio.h>
struct KiFighter;

typedef struct {
    void *buffer;
    unsigned bgr;
    int projection_offset_x;
    /* Optional presentation projection for imported stages. Canonical KI1
     * simulation and callers without this adapter retain their normal path. */
    void (*project_point)(void *, int32_t, int32_t, int32_t, int32_t[3]);
    void *project_context;
    /* Optional ground-sprite pass over the borrowed current body art/palette.
     * A handled result suppresses the ordinary KI1 shadow for this surface. */
    int (*fighter_ground)(void *, uint16_t *, const struct KiFighter *, const uint8_t *, size_t,
                          const uint16_t *);
    void *fighter_ground_context;
    unsigned fighter_ground_reverse;
} KiSurface;

#define KI_SURFACE_PROJECT_POINT(s, x, y, z, out)                                                  \
    ((s)->project_point ? ((s)->project_point((s)->project_context, (x), (y), (z), (out)), 1) : 0)
#define KI_SURFACE_HAS_FIGHTER_GROUND(s) ((s)->fighter_ground != NULL)
#define KI_SURFACE_FIGHTER_GROUND(s, p, f, r, n, c)                                                \
    ((s)->fighter_ground((s)->fighter_ground_context, (p), (f), (r), (n), (c)))
#define KI_SURFACE_FIGHTER_GROUND_REVERSE(s) ((s)->fighter_ground_reverse)
#define KI_SURFACE_X_OFFSET(s) ((s)->projection_offset_x)
#define KI_SURFACE_BGR(s) ((s)->bgr)
#define KI_SURFACE_SET_BGR(s, v) ((s)->bgr = (v))
#define ki_cpu_address(p) (p)
#define ki_assert(condition, ...) assert(condition)
#define ki_ticks_to_us(ticks) (ticks)
uint64_t ki_ticks(void);

static inline void ki_cpu_read_begin(void *p, size_t n) {
    (void)p;
    (void)n;
}

static inline void ki_cpu_write_end(void *p, size_t n) {
    (void)p;
    (void)n;
}

void ki_asset_root(const char *root);
void *ki_asset_load(const char *path, int *size);
int ki_asset_open(const char *path);
/* Whether an asset is in the bundle; optional content packs may be absent. */
int ki_asset_exists(const char *path);
int ki_asset_seek(int handle, int offset, int origin);
int ki_asset_read(void *data, int size, int count, int handle);
