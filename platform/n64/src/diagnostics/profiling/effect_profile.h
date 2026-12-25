#pragma once
#include <stdint.h>
/* Other builds use the empty definitions in render_effect_policy.h. */
#ifndef KI_N64_EFFECT_PROFILE
#define KI_N64_EFFECT_PROFILE 0
#endif
#if KI_N64_EFFECT_PROFILE
uint64_t ki_n64_effects_profile_begin(void);
void ki_n64_effects_profile_end(unsigned kind, unsigned detail, uint64_t start);
#define KI_RENDER_FX_BEGIN(kind, detail) ki_n64_effects_profile_begin()
#define KI_RENDER_FX_END(kind, detail, start) ki_n64_effects_profile_end(kind, detail, start)
#endif
#include "core/render_effect_policy.h"
