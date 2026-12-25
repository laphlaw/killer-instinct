#pragma once
/* Shared CPU compositor boundary. Hardware/cache/DFS types stay in this adapter. */
#include <libdragon.h>
#include "platform/n64/src/io/assets.h"
/* Component ROMs draw without the game's optional-effect policy. */
#ifndef KI_EFFECT_OPTIONS
#define KI_EFFECT_OPTIONS 0
#endif
#if KI_EFFECT_OPTIONS
#include "platform/n64/src/render/effects/effect_options.h"
#endif
/* Lossless groups stream from cartridge; the full roster remains addressable. */
#ifndef KI_FIGHTER_EFFECT_CACHE_SLOTS
#define KI_FIGHTER_EFFECT_CACHE_SLOTS 3
#endif
typedef surface_t KiSurface;
#include "platform/n64/src/render/display/surface_format.h"
#include "platform/n64/src/render/fighters/fighter_palette_policy.h"
#define ki_cpu_address CachedAddr
#define ki_assert assertf
#define ki_ticks_to_us TIMER_MICROS
#define ki_ticks get_ticks
#define ki_cpu_read_begin data_cache_hit_invalidate
#define ki_cpu_write_end data_cache_hit_writeback
#define ki_asset_load ki_n64_asset_load
#define ki_asset_open ki_n64_asset_open
#define ki_asset_seek ki_n64_asset_seek
#define ki_asset_read ki_n64_asset_read
