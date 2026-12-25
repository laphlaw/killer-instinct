#ifndef KI_NATIVE_FRAME_CHECK_H
#define KI_NATIVE_FRAME_CHECK_H
#include <libdragon.h>
#include "core/simulation/simulation.h"
#include "core/render/fighters.h"

/* Optional diagnostic after ki_fighters_draw and before display_show.
 * Trigger only on demand: hashing is excluded from performance runs. */
static void ki_native_frame_check(surface_t *fb, const KiSimulation *sim, unsigned render_scroll) {
    const uint8_t *pixels = CachedAddr(fb->buffer);
    data_cache_hit_invalidate((void *)pixels, 320 * 240 * 2);
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < 320 * 240 * 2; ++i) {
        hash = (hash ^ pixels[i]) * 16777619u;
    }
    debugf("KI_FRAME_CHECK tick=%u scroll=%u a0=%ld,%ld,%ld,%d,%u,%u a1=%ld,%ld,%ld,%d,%u,%u "
           "fnv=%08lx bytes=153600\n",
           (unsigned)sim->tick, render_scroll, (long)sim->fighters[0].x_q8,
           (long)(int32_t)(sim->fighters[0].screen_x * 65536.0f),
           (long)(int32_t)(sim->fighters[0].screen_y * 65536.0f), sim->fighters[0].facing,
           ki_fighter_group(0), ki_fighter_frame(0), (long)sim->fighters[1].x_q8,
           (long)(int32_t)(sim->fighters[1].screen_x * 65536.0f),
           (long)(int32_t)(sim->fighters[1].screen_y * 65536.0f), sim->fighters[1].facing,
           ki_fighter_group(1), ki_fighter_frame(1), (unsigned long)hash);
}
#endif
