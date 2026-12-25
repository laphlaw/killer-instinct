#include "effect_options.h"
/* Full presentation is always the initial state. Attack bodies, hit flashes and
 * blood remain visible when decorative extras are disabled. */
#ifndef KI_N64_EXTRA_EFFECTS_DEFAULT
#define KI_N64_EXTRA_EFFECTS_DEFAULT 1
#endif
static unsigned extras = KI_N64_EXTRA_EFFECTS_DEFAULT;

unsigned ki_n64_effects_extras(void) {
    return extras;
}

void ki_n64_effects_set_extras(unsigned enabled) {
    extras = enabled != 0;
}

unsigned ki_n64_effects_allow(unsigned kind) {
    return extras || (kind != KI_RENDER_FX_FIGHTER_GLOW && kind != KI_RENDER_FX_PROJECTILE_GLOW &&
                      kind != KI_RENDER_FX_PARTICLE && kind != KI_RENDER_FX_RESOURCE);
}

/* Replaced by effect_profile.c in a profiling build. */
__attribute__((weak)) void ki_n64_effects_profile_frame(unsigned frame, unsigned tick,
                                                        unsigned stage) {
    (void)frame;
    (void)tick;
    (void)stage;
}
