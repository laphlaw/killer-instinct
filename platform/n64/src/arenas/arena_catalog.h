#pragma once
#include "core/stages.h"
#include <stddef.h>
#include <stdint.h>

/* Original IDs, not menu indices. Only explicitly retained flat arenas. */
typedef struct {
    unsigned id;
    const char *label, *path;
    unsigned divisor, frames, maps;
    uint8_t music[4];
    unsigned wrap, guard_last_view;
} KiArenaSpec;

/* Standalone component ROMs include this header without the game renderer.
 * Keep one read-only catalog across all linked consumers in the game. */
extern const KiArenaSpec ki_flat_arenas[];
__attribute__((weak)) const KiArenaSpec ki_flat_arenas[] = {
    {KI1_STAGE_BOXING_GYM, "Gym", "/gym/cache.bin", 380, 100, 99, {10, 11, 11, 12}, 0, 0},
    {KI1_STAGE_MOUNTAIN_TEMPLE, "Glacius", "/glacius/cache.bin", 280, 100, 99, {1, 2, 2, 3}, 0, 0},
    {KI1_STAGE_INDUSTRIAL_WAREHOUSE,
     "Catwalk",
     "/catwalk/cache.bin",
     310,
     100,
     99,
     {70, 71, 71, 73},
     0,
     0},
    {KI1_STAGE_TIGER_SHRINE, "Temple", "/temple/cache.bin", 220, 100, 99, {30, 31, 31, 32}, 0, 0},
    {KI1_STAGE_ALTAR, "Factory", "/factory/cache.bin", 160, 100, 99, {18, 19, 19, 29}, 0, 0},
    {KI1_STAGE_LAVA_BRIDGE, "Lava", "/lava/cache.bin", 230, 100, 99, {24, 25, 25, 26}, 0, 0},
    {KI1_STAGE_CASTLE_INTERIOR,
     "Castle",
     "/castle/cache.bin",
     220,
     100,
     99,
     {39, 40, 40, 43},
     0,
     0},
    {KI1_STAGE_MOUNTAIN_SHRINE,
     "Statue",
     "/statue/cache.bin",
     400,
     100,
     99,
     {30, 31, 31, 32},
     0,
     0},
    {KI1_STAGE_CASTLE_ENTRANCE, "Ruins", "/ruins/cache.bin", 360, 91, 89, {39, 40, 40, 43}, 0, 0},
    {KI1_STAGE_SKULL_CHAMBER, "Skull", "/skull/cache.bin", 350, 20, 20, {24, 25, 25, 26}, 1, 0},
    {KI1_STAGE_CHICAGO_ALLEY,
     "Street",
     "/street/cache.bin",
     240,
     100,
     100,
     {15, 16, 16, 17},
     0,
     1}};

enum { KI_N64_FLAT_STAGE_COUNT = sizeof ki_flat_arenas / sizeof *ki_flat_arenas };

static inline const KiArenaSpec *ki_arena_spec(unsigned id) {
    for (unsigned i = 0; i < KI_N64_FLAT_STAGE_COUNT; ++i) {
        if (ki_flat_arenas[i].id == id) {
            return &ki_flat_arenas[i];
        }
    }
    return NULL;
}

/* Full reserved region, not every loaded bank's logical byte length. Root
 * must allocate this capacity before persistent audio/UI allocations. */
enum { KI_ARENA_BANK_CAPACITY = 2344064 };

static inline unsigned ki_arena_normalize(const KiArenaSpec *arena, unsigned scroll) {
    unsigned limit = arena->maps * 8;
    if (arena->wrap) {
        return scroll % limit;
    }
    /* Chicago Alley original inclusive800 is not a valid descriptor. This is the
     * existing explicit Mac MVP last-valid-view guard, not original parity. */
    if (arena->guard_last_view) {
        --limit;
    }
    return scroll > limit ? limit : scroll;
}

static inline unsigned ki_arena_scroll(const KiArenaSpec *arena, int32_t camera_x_q8) {
    int32_t scroll = camera_x_q8 / (int32_t)arena->divisor;
    /* Original Skull Chamber signed divide followed by uint32 divu modulo. Retain
     * negative quotients as their unsigned32 bit patterns before modulo. */
    return arena->wrap  ? ki_arena_normalize(arena, (uint32_t)scroll)
           : scroll < 0 ? 0
                        : ki_arena_normalize(arena, (uint32_t)scroll);
}
