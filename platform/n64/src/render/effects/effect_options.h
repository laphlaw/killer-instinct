#pragma once
#include <stdbool.h>
#include <stdint.h>
void ki_n64_ember_density_mode(unsigned half);
void ki_n64_ember_density_stats(unsigned out[8]);
unsigned ki_n64_effects_extras(void);
void ki_n64_effects_set_extras(unsigned enabled);
unsigned ki_n64_effects_allow(unsigned kind);
void ki_n64_effects_profile_frame(unsigned frame, unsigned tick, unsigned stage);
#define KI_RENDER_FX_ALLOW(kind) ki_n64_effects_allow(kind)
#include "platform/n64/src/diagnostics/profiling/effect_profile.h"
