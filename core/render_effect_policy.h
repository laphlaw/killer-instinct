/* Hooks a platform can define to skip or watch individual kinds of effect
 * drawing. */

#pragma once
#include <stdint.h>

/* Drawing only. Without a platform policy every draw happens and the watch
 * hooks compile to nothing. No game state is read. */
enum {
    KI_RENDER_FX_FIGHTER_GLOW,
    KI_RENDER_FX_PROJECTILE_GLOW,
    KI_RENDER_FX_PROJECTILE_BODY,
    KI_RENDER_FX_PARTICLE,
    KI_RENDER_FX_RESOURCE,
    KI_RENDER_FX_TRANSIENT,
    KI_RENDER_FX_COUNT
};
#ifndef KI_RENDER_FX_ALLOW
#define KI_RENDER_FX_ALLOW(kind) 1
#endif
#ifndef KI_RENDER_FX_BEGIN
#define KI_RENDER_FX_BEGIN(kind, detail) ((uint64_t)0)
#define KI_RENDER_FX_END(kind, detail, start) ((void)(start))
#endif
