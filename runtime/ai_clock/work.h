#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "core/effects/effects.h"

/* Transient observations from one native actor pass. A new provisional
 * pass discards the previous record, including any tentative effects. */
typedef struct {
    unsigned address, frame, code, flags, x, y;
    int height, vy;
    unsigned life, danger, bar, extra;
} KiClockOp;

typedef struct {
    unsigned entry, active;
    int timer;
    unsigned on;
    int animation_timer;
    unsigned flags, animation;
    int motion_timer;
    unsigned index, frame, group;
    int phase;
    unsigned down, returning, variant;
} KiClockScript;

typedef struct {
    unsigned animation;
    int remaining;
    unsigned index, frame, group;
    int phase;
} KiClockPrior;

typedef struct {
    unsigned reaction_sample, jump_sample, character, opponent;
    bool redirect, victory_read;
    uint16_t result_load; /* 3100, before the finishing-state tests. */
    unsigned admit, before_land, after_land, match, action, action_draw, motion, tail, movement,
        frozen;
    bool landed, landing_recorded, short_landing;
    uint8_t face; /* Movement tail starting at 21C0. */
    unsigned air_flags, idle, ambient, ambient_draws;
    bool frost_branch;
    KiClockPrior prior;
    KiClockScript script;
    KiClockOp ops[64];
    unsigned n;
} KiClockFighter;

typedef struct {
    unsigned projectile, previous, fall, skip, clear, retain, scale_cost, finish, underflow, hits;
    bool knockdown, launch, stunned, protected_hit;
    unsigned negative, forward, spread, occupied, shake, victim, attacker, bonus;
    unsigned victim_character, attacker_character, recoil, lift;
    bool flash, turning, hold_count, projectile_status;
    unsigned axis, velocity;
} KiClockImpact;

typedef struct {
    unsigned owner, life;
    int orient, facing, defender_facing;
    bool allowed, unequal, protected_target;
    uint8_t reject, priority;
    int polygons[16];
    unsigned vertices;
    KiClockImpact impact;
} KiClockContact;

typedef struct {
    KiClockFighter fighters[2];

    struct {
        unsigned slot, count, cursor, stride, delay;
        uint16_t offsets[4 * KI_PARTICLES];
    } burst;
    unsigned player, trail, allocation;
    /* Display follows the completed actor measurement. */
    union {
        struct {
            uint16_t orbit_skip[3]; /* 6338 after removal, or one for 51B8 alone. */
            uint8_t orbit_load[3]; /* 84C0 in the ordinary unscaled orbit. */
            uint8_t front_start[4], front_remove[4]; /* Castle slots 2..5 at 6338. */
            uint32_t stopped_trails; /* 04D90 takes the short 4188 return. */
            uint16_t slot[32];
            uint8_t scan[32]; /* Unchanged entries before the first priority edit. */
        };
        unsigned color_work[32];
    };
    unsigned spread;
    unsigned particles, turn, world, background, display, hud;
    unsigned intro, scores;
    uint16_t order_cycles, last_projected;
    struct {
        uint16_t start, length;
    } shade[6]; /* The two fighters and effect slots 6..9. */
    KiClockContact contact;
} KiClockWork;
