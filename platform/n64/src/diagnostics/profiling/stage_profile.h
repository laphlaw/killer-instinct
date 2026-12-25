#pragma once

/* Target-only observers; expressions and ordering are unchanged when disabled.
 * Graph-root costs can contain actors/world draws; report nested scopes plainly. */
enum {
    KI_SP_CLEAR,
    KI_SP_SKY,
    KI_SP_EDGE,
    KI_SP_BLEND,
    KI_SP_PANORAMA,
    KI_SP_CLOUDS,
    KI_SP_OBJECTS,
    KI_SP_GEOMETRY,
    KI_SP_BACK_FOREGROUND,
    KI_SP_FRONT_FOREGROUND,
    KI_SP_TO_RGBA,
    KI_SP_TO_BGR,
    KI_SP_ACTORS,
    KI_SP_SCREEN_BACKGROUND,
    KI_SP_SCREEN_OVERLAY,
    KI_SP_ROOT0,
    KI_SP_ROOT1,
    KI_SP_ROOT2,
    KI_SP_ROOT3,
    KI_SP_WORLD_OBJECTS,
    KI_SP_MIXED_ACTORS,
    KI_SP_FLASH,
    KI_SP_COUNT
};
#ifndef KI_N64_STAGE_PROFILE
#define KI_N64_STAGE_PROFILE 0
#endif
#if defined(N64) && KI_N64_STAGE_PROFILE
#include <libdragon.h>
void ki_n64_stage_profile_record(unsigned stage, unsigned kind, uint64_t ticks);
void ki_n64_stage_profile_frame(unsigned stage, unsigned tick);
#define KI_SP_VOID(stage, kind, expr)                                                              \
    do {                                                                                           \
        uint64_t sp_start = get_ticks();                                                           \
        expr;                                                                                      \
        ki_n64_stage_profile_record(stage, kind, get_ticks() - sp_start);                          \
    } while (0)
#define KI_SP_RECORD(stage, kind, start)                                                           \
    ki_n64_stage_profile_record(stage, kind, get_ticks() - (start))
#define KI_SP_FRAME(stage, tick) ki_n64_stage_profile_frame(stage, tick)
#define KI_SP_VALUE(stage, kind, expr)                                                             \
    ({                                                                                             \
        uint64_t sp_start = get_ticks();                                                           \
        __auto_type sp_result = (expr);                                                            \
        ki_n64_stage_profile_record(stage, kind, get_ticks() - sp_start);                          \
        sp_result;                                                                                 \
    })
#else
#define KI_SP_VOID(stage, kind, expr)                                                              \
    do {                                                                                           \
        expr;                                                                                      \
    } while (0)
#define KI_SP_VALUE(stage, kind, expr) (expr)
#define KI_SP_RECORD(stage, kind, start) ((void)(start))
#define KI_SP_FRAME(stage, tick) ((void)0)
#endif
