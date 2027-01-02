#pragma once
#include "castle_combat.h"
#include "core/combat/threat.h"
#include "core/generated/hit_effects_data.h"

/* State at 2088, after script motion but before camera clipping. The other
 * fighter has already moved when slot 1 runs. Positions use arcade Q8. */
typedef struct {
    int32_t x, y, height;
    int speed, override_radius, facing;
    int32_t screen_x;
    unsigned base_group, flags, notice, life, protection, boundary;
    unsigned radius;
} KiClockBody;

/* 21AC through the return from 5914. This includes the self iteration,
 * which skips the pair calculation. Use the original signed X/Z axes. */
static unsigned castle_separation_work(unsigned slot, int axis, int depth, int distance,
                                       KiClockBody f, KiClockBody other) {
    unsigned work = 5 + 16 + 3 + 6 + 4 + 2;
    if (f.protection) {
        work += 3;
        if (!other.boundary) {
            work += 3;
            if (!other.height) {
                work += 3;
                if (!other.protection) {
                    return work - 4;
                }
            }
        }
    }
    unsigned crouch = f.flags & 1, low = other.flags & 1;
    work += 4 + 3 * !other.life + 6;
    int shift = 10 + !other.life + 2 * crouch;
    if (!other.height) {
        work += 2;
        if (crouch) {
            work += 4;
            shift = 10;
            if (!f.speed) {
                work += 3;
                if (!other.speed) {
                    work += 4;
                    if (!low) {
                        return work;
                    }
                    ++work;
                    shift = 12;
                }
            }
        }
    }
    work += 4;
    if (!(other.protection & 1)) {
        int dy = (f.y - other.y) >> 8;
        work += 6;
        if (dy < 0) {
            work += 3;
            if (dy < -48) {
                return work;
            }
            work += 2;
        } else {
            work += 8 - low;
            if (dy >= (low ? 32 : 48)) {
                return work;
            }
        }
    }
    work += 9 + crouch + 3 + 5;
    /* 5A74..5AD8 selects either the signed E5 override or the ordinary
     * stance table. A negative override needs a jump and its delay slot. */
    if (other.override_radius) {
        work += 7;
        if (ki_push_radius_applies(f.screen_x, other.screen_x, other.facing)) {
            work += 2 + 2 * (other.override_radius < 0);
            other.radius = abs(other.override_radius);
        } else {
            work += 9 + 2 * low;
        }
    } else {
        work += 9 + 2 * low;
    }
    if (f.speed >= 6) {
        shift -= 1 + (f.speed >= 9) + (f.speed >= 12);
        work += 5 + 3 * (f.speed >= 9) + (f.speed >= 12) + (shift < 8);
        if (shift < 8) {
            shift = 8;
        }
    }
    work += 6;
    int overlap = (int)(f.radius + other.radius) * 256 - distance;
    if (overlap < 0) {
        return work;
    }
    /* 5B2C negates the first slot's overlap before multiplication.
     * The measured interval includes both multiply/result pairs. */
    int amount = slot ? overlap : -overlap;
    int push = (amount * axis) >> shift;
    int z = (amount * depth) >> shift;
    work += 2 + !slot + 10 + (push < 0) + 10 + (z < 0) + 4 + 3 + (abs(push) >= abs(z)) + 3;
    if (abs(push) >= 128 || abs(z) >= 128) {
        work += 4 + 2 * (f.notice < 8);
    }
    return work;
}

/* Timing for the 8794 paths reached by the active opening routes. */
static unsigned clock_roof_limits(KiCastleClock *profile, const KiSimulation *s, unsigned slot,
                                  unsigned flags) {
    const KiFighter *f = &s->fighters[slot];
    int bound = s->stage == KI1_STAGE_CASTLE_ROOFTOP    ? 143360
                : s->stage == KI1_STAGE_CHICAGO_ROOFTOP ? 131072
                                                        : 102400;
    int corner = s->stage == KI1_STAGE_DESERT_ROOFTOP ? 98304 : 114688;
    int x = f->x_q8, z = f->depth_q8;
    int limit = bound - (abs(x) > corner ? abs(x) - corner : 0);
    if (s->stage_fall_ticks || s->stage_fall_eligible || abs(z) >= limit || abs(z) >= corner ||
        x >= bound) {
        profile->failed = true;
        return 0;
    }
    unsigned cost = 104;
    if (x <= -bound) {
        cost += 3;
        if (x < -bound) {
            /* 8A40 intersects the previous X segment, then tests the carry. */
            if (abs(s->axis_x) * 3 < abs(s->axis_z)) {
                profile->failed = true;
                return 0;
            }
            cost += 46 + (s->axis_x > 0) + (s->axis_z > 0);
            if (flags & 24) {
                cost += 6;
                if (s->separation_distance_q8 <= 0x9200) {
                    cost += 12 + !slot + 2 * !!(flags & 8);
                }
            }
        }
    }
    return cost;
}

static KiClockMovement castle_movement_work(KiCastleClock *profile, const KiSimulation *s,
                                            unsigned slot, unsigned result, KiClockBody f,
                                            KiClockBody other) {
    int distance = s->separation_distance_q8;
    int axis = s->axis_x, depth = s->axis_z;
    bool roof = s->stage >= KI1_STAGE_CASTLE_ROOFTOP && s->stage <= KI1_STAGE_DESERT_ROOFTOP;
    bool canyon = s->stage == KI1_STAGE_CANYON;
    bool layered = canyon || s->stage == KI1_STAGE_COLISEUM;
    if (slot >= 2 || distance < 0 || (!roof && (depth || (axis != 256 && axis != -256))) ||
        s->stage == KI1_STAGE_SKY_PLATFORM) {
        profile->failed = true;
        return (KiClockMovement){0};
    }
    unsigned clip, world;
    if (roof) {
        clip = 22 - 5 * !!result;
        world = clock_roof_limits(profile, s, slot, f.flags);
        axis = -axis;
        if (s->mirror_depth || s->stage == KI1_STAGE_DESERT_ROOFTOP) {
            depth = -depth;
        }
    } else if (layered) {
        clip = 20 - 5 * !!result;
        if (abs(f.x) >= 147456) {
            profile->failed = true;
        }
        int node = (f.x + 0x26a4c) / 0x193c;
        world = canyon ? 181 + (node < 2 || node >= 48) : 66;
    } else {
        int x = f.x - s->target_x_q8 + 0xa000;
        clip = 45 - 5 * !!result + (x <= 8192) + 3 * (x >= 73728) + 2 * (x < 8192 || x > 73728);
        if (f.flags & 24) {
            clip += 6;
            if (distance <= 0x9200) {
                clip += 9 + !slot + !!(f.flags & 8);
            }
        }
        world = 48;
    }
    unsigned face = f.height > 8192 ? 8 : 12;
    if (f.height <= 8192 && f.base_group < 2) {
        face += 8 + !slot + 5 * (other.height >= 4096);
        if (other.height < 4096 || distance >= 2816) {
            face += 13;
        }
    }
    return (KiClockMovement){
        clip, world,
        s->body_push_disabled ? 16 : castle_separation_work(slot, axis, depth, distance, f, other),
        face};
}

static KiClockBody castle_native_movement_body(KiCastleClock *profile, const KiFighter *f,
                                               unsigned base, unsigned flags) {
    if (f->character >= KI_CHARACTER_COUNT) {
        profile->failed = true;
        return (KiClockBody){0};
    }
    if (f->push_radius_override < -128 || f->push_radius_override > 127) {
        profile->failed = true;
        return (KiClockBody){0};
    }
    return (KiClockBody){.x = f->x_q8,
                         .screen_x = f->screen_x_q16,
                         .facing = f->facing,
                         .override_radius = f->push_radius_override,
                         .y = f->elevation_q8,
                         .height = f->shadow_height_q8,
                         .speed = (int8_t)((f->velocity_x_q8 * f->facing) >> 8),
                         .base_group = base,
                         .flags = (flags & ~1u) | f->crouching,
                         .notice = f->push_notice,
                         .life = !f->zero_life,
                         .protection = f->recovery_protection,
                         .boundary = f->boundary_hold,
                         .radius = ki_fighter_standing_radius(f->character) -
                                   (f->character == KI_CHARACTER_FULGORE ? 12 : 3) * f->crouching};
}

static void castle_movement(void *context, const KiSimulation *s, unsigned p, unsigned flags) {
    KiCastleClock *profile = context;
    if (s->fighters[p].frozen) {
        return;
    }

    const KiGame *g = profile->game;
    if (s != &g->simulation) {
        profile->failed = true;
        return;
    }
    const KiCombatRuntime *r = &g->combat;
    if (s->planar_world.pair_limit_q8 || s->planar_world.radius_q8 ||
        s->planar_world.unlimited_separation) {
        profile->failed = true;
        return;
    }
    if (!r->round_6229 && r->round_ticks > 32) {
        profile->failed = true;
        return;
    }
    KiClockBody self =
        castle_native_movement_body(profile, &s->fighters[p], r->base_group[p], flags);
    unsigned q = 1 - p;
    KiClockBody other =
        castle_native_movement_body(profile, p ? &s->fighters[q] : &s->prior_fighters[q],
                                    r->base_group[q], r->players[q].flags);
    KiClockMovement w = castle_movement_work(profile, s, p, r->round_6229, self, other);
    profile->movement[p] = w;
    if (s->stage == KI1_STAGE_CASTLE_INTERIOR && r->round_6229) {
        profile->work.fighters[p].face = w.face;
    }
    profile->work.fighters[p].movement = w.clip + w.world + w.separate + w.face;
    if (p) {
        if (profile->next != (unsigned)(s->fighters[p].character == KI_CHARACTER_SABREWULF)) {
            profile->failed = true;
            return;
        }
        profile->next = 2;
    }
}

/* 06314 returns early if the actor is already at the destination.
 * Otherwise it removes one ID, inserts it and copies the full array. */
static unsigned castle_reorder(KiCastleClock *profile, uint8_t order[32], unsigned id,
                               unsigned position) {
    if (!position || position > 32) {
        profile->failed = true;
        return 0;
    }
    if (order[position - 1] == id) {
        return 0;
    }
    unsigned i = 0;
    while (i < 32 && order[i] != id) {
        ++i;
    }
    if (i >= 32) {
        profile->failed = true;
        return 0;
    }
    memmove(order + i, order + i + 1, 31 - i);
    memmove(order + position, order + position - 1, 32 - position);
    order[position - 1] = id;
    return 331;
}

static unsigned castle_special_bat_work(KiCastleClock *profile, const KiGame *g, unsigned slot,
                                        uint8_t *order, unsigned *next_free) {
    const KiEffect *e = &g->effects.actors[slot];
    if (e->owner != 1 || (e->kind != 21 && e->timer >= 256)) {
        profile->failed = true;
        return 0;
    }
    unsigned op = e->timer >= 256 || castle_script_byte(profile, e->pc)
                      ? 0
                      : castle_script_byte(profile, e->pc + 1);
    bool in_range = ki_combat_threat_in_range(&g->simulation, 0, (uint32_t)e->x,
                                               (uint32_t)e->z, 200);
    if (e->kind == 21) {
        /* 50FC..512C selected bat ascends to the target. The script
         * changes group at selection and installs an attack before flight. */
        if (e->select_ticks <= 1 || (op != 0 && op != 1)) {
            profile->failed = true;
            return 0;
        }
        unsigned q = (uint16_t)(e->orbit_phase + e->orbit_delta) >> 14;
        bool close = e->scale > (int32_t)g->simulation.fighters[e->owner].projection_scale;
        unsigned script = 0;
        if (op == 1) {
            unsigned field = castle_script_byte(profile, e->pc + 2);
            if (field != 0x34 && field != 0xb8) {
                profile->failed = true;
                return 0;
            }
            /* The B8 store continues through the attack record and
             * the same radius-200 threat test as the flight loop. */
            if (field == 0xb8 && (castle_script_byte(profile, e->pc + 21) != 8 ||
                                  castle_script_byte(profile, e->pc + 22) != 200)) {
                profile->failed = true;
                return 0;
            }
            script = field == 0x34 ? 51 : 168 + 16 * in_range;
        }
        return 311 - 50 * (e->timer >= 256) + castle_reorder(profile, order, slot, close ? 1 : 30) +
               !close + 4 * (q == 1) - (q == 3) + script;
    }
    if (e->kind != 22) {
        profile->failed = true;
        return 0;
    }
    if (e->flags & 64) {
        /* 4748 allocates clash effects and returns to the orbit handler. */
        if (!(e->flags & 128) || e->return_speed || g->combat.round_ticks >= 33) {
            profile->failed = true;
            return 0;
        }
        /* A96C calls 53F4. Each occupied slot from slot two adds
         * six cycles. Reserve this allocation for later bats. */
        while (*next_free < 31 && g->effects.actors[*next_free].type) {
            ++*next_free;
        }
        if (*next_free >= 31) {
            profile->failed = true;
            return 0;
        }
        unsigned scan = 6 * ((*next_free)++ - 2);
        return 795 + scan + castle_reorder(profile, order, slot, 1);
    }
    if (e->speed + 16 > e->launch_limit || e->flight_ticks) {
        profile->failed = true;
        return 0;
    }
    unsigned work = 586 + castle_reorder(profile, order, slot, 1);
    int gap = e->shadow_height - (int)e->select_height * 256;
    if (gap < -768) {
        profile->failed = true;
        return 0;
    }
    if (gap > 768) {
        work -= 2 - (e->vy - 192 <= -640);
    }
    if (op == 8) {
        if (castle_script_byte(profile, e->pc + 2) != 200) {
            profile->failed = true;
            return 0;
        }
    }
    if (op == 45) {
        /* Direct sound followed by another threat test. */
        if (castle_script_byte(profile, e->pc + 5) != 8 ||
            castle_script_byte(profile, e->pc + 6) != 200) {
            profile->failed = true;
            return 0;
        }
        work += 10282;
        if (castle_script_byte(profile, e->pc + 4)) {
            profile->failed = true;
            return 0;
        }
        op = castle_script_byte(profile, e->pc + 5);
    } else if (op == 7) {
        /* The backward branch resumes at opcode 8. */
        uint32_t word = ((e->pc + 8) & ~3u) - 4;
        uint32_t next = 0;
        for (unsigned i = 0; i < 4; i++) {
            next |= (uint32_t)castle_script_byte(profile, word + i) << (8 * i);
        }
        if (castle_script_byte(profile, next) || castle_script_byte(profile, next + 1) != 8 ||
            castle_script_byte(profile, next + 2) != 200) {
            profile->failed = true;
            return 0;
        }
        work += 16;
        op = 8;
    }
    /* The selected bat can start flying before its timed entry installs
     * the attack. Same +B8, +8E, attack and radius test as during ascent. */
    if (op == 1 && castle_script_byte(profile, e->pc + 2) == 0xb8 &&
        castle_script_byte(profile, e->pc + 5) == 18 &&
        castle_script_byte(profile, e->pc + 6) == 0x8e &&
        castle_script_byte(profile, e->pc + 9) == 4 &&
        castle_script_byte(profile, e->pc + 21) == 8 &&
        castle_script_byte(profile, e->pc + 22) == 200) {
        return work + 168 + 16 * in_range;
    }
    if (op && op != 8) {
        profile->failed = true;
        return 0;
    }
    if (op == 8) {
        work += in_range ? 90 : 74;
    }
    return work;
}

/* Elapsed cycles from dispatch of each Castle object to the next.
 * A frozen fighter never reaches 0399C. Its caller supplies the original
 * order, while the ordinary path applies the idle priority change first. */

static unsigned castle_object_cost(KiCastleClock *profile, const KiGame *g, uint8_t order[32],
                                   unsigned intervals[9]) {
    unsigned elapsed = 0;
    for (unsigned i = 2; i < 6; i++) {
        unsigned before = elapsed;
        const KiEffect *e = &g->effects.actors[i];
        int x = e->sx >> 16;
        if (e->variant == 1 && order[0] != i) {
            unsigned removed = 1;
            while (removed < 32 && order[removed] != i) {
                ++removed;
            }
            /* 04EEC and 04F0C return from the same reorder call.
             * The short dispatch skips the screen position work. */
            profile->work.front_start[i - 2] = e->type == 24 ? 25 : 36;
            profile->work.front_remove[i - 2] = removed;
        }
        /* Non-front moves use the unchanged prefix of the same
         * nine-cycle copy loop as the position-28 actor path. */
        if (e->variant > 1 && e->variant <= 32 && order[e->variant - 1] != i) {
            unsigned prefix = 0;
            while (prefix < (unsigned)e->variant - 1 && order[prefix] != i) {
                ++prefix;
            }
            profile->work.scan[i] = prefix;
        }
        elapsed += castle_reorder(profile, order, i, e->variant);
        elapsed += e->type == 24 ? 36 : 46 + (x < 0 || x >= 319);
        intervals[i] = elapsed - before;
    }
    const KiFighter *owner = &g->simulation.fighters[1];
    unsigned bats = g->combat.commands[1].orbit_count;
    if (bats > 3) {
        profile->failed = true;
        return 0;
    }
    unsigned next_free = 2;
    for (unsigned i = 6; i < 6 + bats; i++) {
        unsigned before = elapsed;
        const KiEffect *e = &g->effects.actors[i];
        if ((e->kind == 21 || e->kind == 22)) {
            intervals[i] = castle_special_bat_work(profile, g, i, order, &next_free);
            elapsed += intervals[i];
            continue;
        }
        bool close = e->scale > (int32_t)owner->projection_scale;
        unsigned removed = 0;
        while (removed < 32 && order[removed] != i) {
            ++removed;
        }
        elapsed += castle_reorder(profile, order, i, close ? 1 : 30) + !close;
        /* 6670 pose load including the script loop at the final frame. */
        if (e->timer < 256) {
            elapsed += 50 + (e->frame == 20 ? 64 : 0);
        }
        /* 51CC, 8474, 51EC, then the two 53C4 target clamps. */
        bool returning = e->return_ticks != 0;
        bool resuming = returning && e->return_ticks < 26;
        if (resuming) {
            if (e->kind != 20 || e->return_speed) {
                profile->failed = true;
                return 0;
            }
            /* 51B4 raises the target, then 525C returns to the orbit
             * clamps. 5294 clears the speed on the last update. */
            /* 5204 takes one extra instruction when shrinking. */
            elapsed += 7 + (e->return_ticks == 1) + (e->stretch_x > 2048);
        } else if (returning) {
            if (e->kind != 20 || e->return_speed || e->return_ticks < 26) {
                profile->failed = true;
                return 0;
            }
        }
        bool rise = e->y <= e->orbit_height + (returning ? 0x3000 : 0);
        int vy = e->vy + (rise ? 96 : -96);
        elapsed += rise + (vy >= 768 || vy <= -768) + 6 * (e->stretch_x != 2048);
        if (returning && !resuming) {
            /* 525C falls through after decrement. With zero return speed,
             * 5268 jumps to 53AC before the clamps and orbit update. */
            elapsed += 181;
            intervals[i] = elapsed - before;
            continue;
        }
        /* 53CC and 53DC each execute one extra LI on saturation.
         * The negative clamp is taken at exactly -2048 as well. */
        int dx = (owner->x_q8 - e->saved_x) >> 4;
        int dz = (68608 + owner->depth_q8 - e->saved_z) >> 4;
        elapsed += (dx <= -2048 || dx >= 2048) + (dz <= -2048 || dz >= 2048);
        /* 51DC enters 8474 before the priority edit. A steady
         * close orbit with neither clamp saturated then makes both
         * calls to 53C4. The 331-cycle move to the front is included. */
        if (close && !returning && e->timer >= 256 && e->stretch_x == 2048 &&
            elapsed - before == 331 + (unsigned)rise && vy > -768 && vy < 768 &&
            dx > -2048 && dx < 2048 && dz > -2048 && dz < 2048) {
            profile->work.orbit_load[i - 6] = 91 + rise;
        }
        /* A far orbit inserts at position 30. Until that insertion,
         * each copy takes nine cycles, and removing the old slot
         * branches back to 6338 in four. */
        if (!returning && e->timer >= 256 && e->stretch_x == 2048 &&
            elapsed - before >= 331 && vy > -768 && vy < 768) {
            profile->work.orbit_skip[i - 6] = 1;
            if (!close && removed < 29) {
                profile->work.scan[i] = removed;
                profile->work.orbit_skip[i - 6] = 126 + rise + 9 * removed + 4;
            }
        }
        unsigned quadrant = (uint16_t)(e->orbit_phase + e->orbit_delta) >> 14;
        elapsed += 287 + (quadrant == 1 ? 4 : 0) - (quadrant == 3);
        intervals[i] = elapsed - before;
    }
    return elapsed;
}

/* The two Fulgore bolts in the Industrial Warehouse opening share a VM and the
 * 04D0C impact path. Account for allocation before the particle draws.
 * AD60 skips occupied particles in eight cycles. The color branch
 * contributes two more cycles at run time in castle_record_draw. */
static unsigned clock_bolt(KiCastleClock *profile, unsigned i, const uint8_t *bank) {
    const KiEffectsState *pool = &profile->game->effects;
    const KiEffect *e = &pool->actors[i];
    KiClockWork *w = &profile->work;
    if (profile->game->simulation.stage != KI1_STAGE_INDUSTRIAL_WAREHOUSE || !bank ||
        e->character != KI_CHARACTER_FULGORE || e->owner != 1 ||
        (e->script != 60 && e->script != 65) || e->variant || e->speed != 1360 ||
        profile->game->combat.announcer.suppression) {
        profile->failed = true;
        return 0;
    }
    if (e->type == 19) {
        if (pool->order[0] == i) {
            profile->failed = true;
        }
        return 1052;
    }
    if (e->kind != 1 || (e->flags != 4 && e->flags != 196)) {
        profile->failed = true;
        return 0;
    }
    if (!(e->flags & 64)) {
        if (e->frame != 1 && e->frame != 3 && e->frame != 5) {
            profile->failed = true;
        }
        return 457 + 331 * (pool->order[0] != i) + 50 * (e->timer < 256);
    }
    if (w->burst.slot || (e->style != 144 && e->style != 176)) {
        profile->failed = true;
        return 0;
    }
    const uint8_t *d = bank + KI_FX_PARTICLE_DEFS + 6 * (e->style >> 3);
    /* Direct impact command, dispatch to AD60, then first Count. */
    unsigned left = d[3], at = 10465;
    if (!left) {
        profile->failed = true;
        return 0;
    }
    bool life = d[5] == 20;
    w->burst.slot = i;
    w->burst.stride = 3 + life;
    for (unsigned j = 0; j < KI_PARTICLES; j++) {
        if (pool->particles[j].type) {
            at += 8;
            continue;
        }
        if (life) {
            w->burst.offsets[w->burst.count++] = at;
            at += 18;
        }
        w->burst.offsets[w->burst.count++] = at;
        w->burst.offsets[w->burst.count++] = at + 26;
        w->burst.offsets[w->burst.count++] = at + 48;
        at += 89;
        if (!--left) {
            return at + 698 - 2 * (j + 1 == KI_PARTICLES);
        }
    }
    return at + 696;
}

static unsigned castle_slot_work(KiCastleClock *profile, const KiSimulation *s, unsigned i,
                                 const uint8_t *bank, const int32_t *prior, unsigned ra,
                                 unsigned intervals[9]) {

    const KiGame *g = profile->game;
    if (s != &g->simulation) {
        profile->failed = true;
        return 0;
    }
    const KiEffect *e = &g->effects.actors[i];
    if (s->stage == KI1_STAGE_CASTLE_INTERIOR && i == 2) {
        uint8_t order[32];
        memcpy(order, g->effects.order, 32);
        castle_object_cost(profile, g, order, intervals);
    }
    bool advance = e->timer < 256;
    switch (e->type) {
    case 0:
        return 8;
    case 23:
    case 24:
    case 18:
        if (e->type == 18 && e->character == KI_CHARACTER_FULGORE &&
            s->stage != KI1_STAGE_CASTLE_INTERIOR) {
            return clock_bolt(profile, i, bank);
        }
        if (s->stage != KI1_STAGE_CASTLE_INTERIOR || i >= 9) {
            profile->failed = true;
            return 0;
        }
        return intervals[i];
    case 19:
        return clock_bolt(profile, i, bank);
    case 20:
        if (e->script < 3 || e->script > 7) {
            profile->failed = true;
            return 0;
        }
        return 189 + 331 * (g->effects.order[1] != i);
    case 21:
        return 44 + 50 * advance + 157 * (advance && e->frame == 11);
    case 16: {
        /* 5400 searches occupied slots. 424C can skip angular spread.
         * The last emission also retires its source. */
        unsigned available = 2;
        while (available < 32 && g->effects.actors[available].type) {
            available++;
        }
        if (available >= 32) {
            profile->failed = true;
            return 0;
        }
        int a = e->angle_min + (((int)e->angle_max - e->angle_min) * (int)ra >> 8);
        if (e->victim >= 2) {
            profile->failed = true;
            return 0;
        }
        bool flip = s->fighters[e->victim].facing < 0;
        unsigned quadrant = ((flip ? -a : a) & 255) >> 6;

        return 630 + 6 * (available - 2) + flip + 7 * (e->angle_max != e->angle_min) +
               (quadrant == 1   ? 4
                : quadrant == 3 ? -1
                                : 0) +
               2 * (e->offset_y >= 208) - 2 * !e->vy - 198 * (e->count > 1);
    }
    case 22:
        if (e->script == 10 || e->script == 11) {
            return 489 + 4 * (e->y <= 0) - 331 * (g->effects.order[0] == i);
        }
        if (e->script || !bank || e->pc > 1516) {
            profile->failed = true;
            return 0;
        }
        return 76 + 4 * (e->y <= 0) + 50 * advance +
               160 * (advance && !bank[e->pc] && bank[e->pc + 1] == 20);
    case 26:
    case 17:
    case 29:
        break;
    default:
        profile->failed = true;
        return 0;
    }
    /* Trail initialization moves twice. A negative speed reverses the
     * axis, and zero speed skips the multiply on the second move. */
    int floor_x = e->x;
    if (e->type == 29 && s->stage == KI1_STAGE_CASTLE_INTERIOR) {
        /* 04D90 calls 4188 before 85F4. The stair test and the
         * subsequent script height use the first move only. */
        int amount = (uint16_t)(e->impulse ? e->impulse : e->speed);
        floor_x += (amount * e->dx) >> 8;
    }
    unsigned stairs = s->stage == KI1_STAGE_CASTLE_INTERIOR ? castle_stairs(floor_x) : 0;
    if (e->type == 29 && !e->pc) {
        return 590 + 8 * (e->speed < 0) - 27 * !e->speed + stairs;
    }
    if (!bank || e->pc > 1516) {
        profile->failed = true;
        return 0;
    }
    const uint8_t *r = bank + e->pc;
    unsigned op = advance && !r[0] ? r[1] : 0;
    if (e->type == 26) {
        if (!e->frame) {
            return 520 - 3 * !!e->impulse + !e->speed;
        }
        return 107 + 50 * advance - 28 * !e->speed + 160 * (op == 20);
    }
    int vy = e->vy - e->gravity;
    int ground = ki_simulation_ground_at(s, floor_x, e->z, 0);
    bool layered = s->stage == KI1_STAGE_CANYON || s->stage == KI1_STAGE_COLISEUM;
    bool roof = s->stage >= KI1_STAGE_CASTLE_ROOFTOP && s->stage <= KI1_STAGE_SKY_PLATFORM;
    int height = layered ? 8192 : e->y + vy - ground;
    unsigned vm = 50 * advance;
    if (op == 11) {
        if (vy >= 0) {
            profile->failed = true;
            return 0;
        }
        vm += height > r[3] * 256 ? 20 : 25;
    }
    if (op == 20) {
        vm += e->type == 17 ? 157 : 160;
    }
    if (e->type == 29) {
        if (e->impulse) {
            profile->failed = true;
            return 0;
        }
        if (!e->speed && s->stage == KI1_STAGE_CASTLE_INTERIOR) {
            profile->work.stopped_trails |= 1u << i;
        }
        return vm + 180 + stairs + 4 * (height <= 0) - 27 * !e->shadow_height - 28 * !e->speed -
               28 * (!e->speed && e->shadow_height);
    }
    int mean = (s->prior_fighters[0].projection_scale + s->prior_fighters[1].projection_scale) >> 1;
    bool front = e->scale >= (roof ? mean + (mean >> 4) : 4352);
    int delta = layered ? -30 : roof ? 22 : s->stage == KI1_STAGE_CASTLE_INTERIOR ? 0 : -4;
    delta += stairs;
    if (op == 16 && (!r[2] || r[2] > 32)) {
        profile->failed = true;
        return 0;
    }
    if (!e->scale) {
        return 168 + delta + vm + 4 * (vy >= 0) - 28 * !e->speed +
               (op == 16 ? 32 + 331 * (g->effects.order[r[2] - 1] != i) : 0);
    }
    if (op == 16) {
        vm += 32 + 331 * (r[2] != (front ? 1 : 28));
    }
    /* The scale test uses the old projection, even if the source
     * is a bat which already advanced earlier in this pass. */
    if (e->victim >= i) {
        profile->failed = true;
        return 0;
    }
    int32_t source = e->victim < 2 ? g->effects.previous_fighter_x[e->victim] : prior[e->victim];
    unsigned order = 331 * (g->effects.order[front ? 0 : 27] != i);
    /* 4470 passes the old priority array to 6314. Before either
     * the removal or insertion, 6338 copies each entry unchanged. */
    if (order && !front && s->stage == KI1_STAGE_CASTLE_INTERIOR) {
        unsigned prefix = 0;
        while (prefix < 27 && g->effects.order[prefix] != i) {
            ++prefix;
        }
        profile->work.scan[i] = prefix;
    }
    /* 4510 drops offscreen actors before gravity or the VM. */
    if ((e->sy >> 16) >= 291) {
        return 262 + order - front + (e->sx < source);
    }
    return 163 + delta + order - front + vm + 28 * !!e->speed + (e->speed && e->speed <= e->decay) +
           4 * (vy >= 0) + 4 * (height <= 0) + (e->sx < source);
}

/* After the final actor, step the particle pool including this tick's
 * new allocations. The base loop charges all two hundred empty visits. */
static unsigned clock_particle_work(KiCastleClock *profile, const KiSimulation *s) {
    unsigned cost = 0;
    for (unsigned i = 0; i < KI_PARTICLES; i++) {
        const KiParticle *p = &profile->game->effects.particles[i];
        if (!p->type) {
            continue;
        }
        if (!p->life) {
            cost += 34;
            continue;
        }
        int vy = p->vy - p->gravity;
        int height = p->y + vy;
        if (p->type == 2 && s->stage == KI1_STAGE_DESERT_ROOFTOP && height >= 0) {
            cost += 81;
        } else if (p->type == 1 && s->stage == KI1_STAGE_INDUSTRIAL_WAREHOUSE) {
            cost += 69;
            int vz = p->vz;
            if (height < 0) {
                if (height < -0x40000) {
                    profile->failed = true;
                    return 0;
                }
                cost += 22 + ((-vy >> 1) < 385 ? 4 + 2 * (p->life > 12) : 0);
                vz >>= 1;
            }
            cost += p->z + vz >= 0x18000;
        } else {
            profile->failed = true;
            return 0;
        }
    }
    return cost;
}

static void castle_effect(void *context, const KiSimulation *s, unsigned i, const uint8_t *bank,
                          const int32_t *prior, unsigned spread) {
    KiCastleClock *profile = context;
    if (i < 2 || i >= 32 || profile->work.slot[i]) {
        profile->failed = true;
        return;
    }
    if (profile->next) {
        if (i != profile->next) {
            profile->failed = true;
            return;
        }
        ++profile->next;
    }
    if (i == 31) {
        /* Only a bolt in the last slot could still allocate particles. */
        if (profile->game->effects.actors[i].type == 18 && s->stage != KI1_STAGE_CASTLE_INTERIOR) {
            profile->failed = true;
            return;
        }
        profile->work.particles = clock_particle_work(profile, s);
    }
    if (profile->game->effects.actors[i].type == 16) {
        profile->work.spread |= 1u << i;
    }
    unsigned cycles = castle_slot_work(profile, s, i, bank, prior, spread, profile->intervals);
    if (cycles > UINT16_MAX) {
        profile->failed = true;
        return;
    }
    profile->work.slot[i] = cycles;
}

static inline KiActorWorkHooks ki_castle_actor_hooks(KiCastleClock *profile) {
    return (KiActorWorkHooks){profile, castle_movement, castle_effect};
}
