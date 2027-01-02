#pragma once
#include "castle_cost.h"
#include "roof_projection.h"
#include "core/ai/cpu_ai_data.h"
#include "core/stages.h"
#include "core/simulation/flat_effect_projection.h"
#include "core/combat/work.h"
#include "core/combat/threat.h"
#include "build/generated/cpu_ai_clock_data.h"
#include <string.h>

/* MAME 0.289 ATA at 100 MHz. 2DB58 encodes 14 heads x 40 sectors.
 * Each command begins with a seven-cycle Cause poll. The device
 * deadline continues during service, even when the CPU stops polling. */
static inline unsigned castle_start_wait(unsigned delta, unsigned paused) {
    if (!delta) {
        return 39;
    }
    unsigned numerator = (130000 - 6 - paused) * 419 + 1300000 * delta;
    return paused + 4 + 7 * ((numerator + 7 * 419 - 1) / (7 * 419));
}

typedef struct {
    unsigned clip, world, separate, face;
} KiClockMovement;

/* Caller-owned scratch for one speculative pass. Hooks may reject an
 * unsupported path without disrupting the game running on the trial copy. */
typedef struct {
    const KiGame *game;
    const uint8_t *trails;
    KiClockWork work;
    KiClockMovement movement[2];
    unsigned jump_test[2], front[2];
    int prior_center, prior_zoom;
    bool extra_pass;
    bool pending_stun, pending_jump, pending_hint, pending_reaction;
    unsigned frame_clock, ambient_player;
    unsigned prior_notice[2], intervals[9], next;
    bool failed;
} KiCastleClock;

static unsigned castle_script_byte(KiCastleClock *profile, uint32_t address) {
    uint8_t value;
    if (!ki_combat_resident_script_byte(address, &value)) {
        profile->failed = true;
        return 0;
    }
    return value;
}

static unsigned castle_word(const uint8_t *p) {
    return p[0] + (p[1] << 8) + (p[2] << 16) + ((unsigned)p[3] << 24);
}

/* Clock observer for the Castle pair, from 2060 through 33E0. The game
 * chooses the working input. No reference gates are injected here. */
static unsigned castle_input_cost(KiCastleClock *profile, const KiWorkingInputSelection *s) {
    switch (s->decision_address) {
    case 0x880028b8:
        return 39;
    case 0x8800290c:
        return 44;
    case 0x88002938:
        return 52;
    case 0x88002948:
        return 59;
    case 0x88002958:
        return 63;
    case 0x88002970:
        return 69;
    case 0x8800297c:
    case 0x88002984:
        /* The round winner backs away at 2978. Direction skips 2990.
         * Boss death reaches the same branch through 28FC. */
        if (!profile->game->combat.boss_death_ticks) {
            return 71 + (s->decision_address == 0x88002984);
        }
        profile->failed = true;
        return 0;
    default:
        profile->failed = true;
        return 0;
    }
}

/* 8658..867C includes the DIVU stall on the left stairs. */
static unsigned castle_stairs(int32_t x) {
    return x <= -0x6600 ? 41 + (x <= -0x9200) : 0;
}

static unsigned castle_counter_cost(const KiCombatRuntime *r, const KiFighter *f, unsigned p) {
    const KiActorCommands *c = &r->commands[p];
    unsigned cycles = 47 + 2 * !!r->floor_refresh[p] + !!c->invulnerability;
    cycles -= f->recovery_protection >= 2;
    if (c->finish) {
        cycles -= 3;
    } else if (c->stun_cooldown) {
        cycles += 2;
    }
    cycles += 2 * (!!f->boundary_hold + !!r->jump_gate[p] + !!r->reaction_ticks[p]);
    cycles += 5 * !!c->ultra_score_ticks;
    if (r->players[p].flags & 32) {
        /* Deferred reaction scans all 32 attack records at 5430. */
        cycles += 208;
        for (unsigned i = 0; i < 32; ++i) {
            if (r->attacks[i].owner == p) {
                cycles += 3 + 2 * !!r->attacks[i].life;
            }
        }
    }
    return cycles;
}

/* 271C..27C4 streams the winning fighter's pose before input.
 * The first read follows the right fighter load. Later reads start
 * on the cylinder containing the previous sector. */
static unsigned castle_victory_read(KiCastleClock *profile, unsigned p) {
    const KiGame *g = profile->game;
    const KiCinematicState *v = &g->combat.finishing.cinematic[p];
    if (!v->remaining) {
        return 0;
    }
    if (!p || g->combat.finishing.result_owner != 8 || v->index || v->first > 1 ||
        g->simulation.stage != KI1_STAGE_CASTLE_INTERIOR ||
        g->simulation.fighters[p].character != KI_CHARACTER_SABREWULF ||
        (v->rate != 30 && v->rate != 60) || !v->sector ||
        v->sector > 419 * 560u - v->remaining || g->combat.freeze_ticks) {
        profile->failed = true;
        return 0;
    }
    const uint32_t *load = ki_castle_transfers;
    unsigned previous = v->first ? load[7] + load[8] - 1 : v->sector - 1;
    unsigned delta = abs((int)(v->sector / 560) - (int)(previous / 560));
    unsigned n = v->remaining < v->rate ? v->remaining : v->rate;
    unsigned disk = 4114 + castle_start_wait(delta, 0) + 1295 * n + 34 * (n - 1) + 6;
    /* 2738 replaces the final short count. The first block calls
     * 125D4 twice and installs the body group after the read. */
    return 19 + 2 * (v->remaining < v->rate) + disk + v->first * (2586 + 14);
}

/* 03004 through the score return. At 03028 a small combo earns
 * the per-hit bonus. 03080 skips the record check on a shorter combo.
 * Updating P1's amount also jumps past the P2 path at 030B0. */
static inline unsigned castle_combo_score_cost(const KiCombatRuntime *r, unsigned attacker) {
    const KiActorCommands *command = &r->commands[attacker];
    unsigned hits = command->hits;
    if (hits < 3 || hits > 9) {
        return 0;
    }
    unsigned amount = r->vitals[attacker].score - command->combo_score_base;
    bool award = (int32_t)amount < 15000;
    amount += award ? hits * 1000 : 0;
    unsigned cost = 24 + 14 * award;
    if (hits >= command->best_combo) {
        cost += 10;
        if (amount > r->announcer.best_combo_amount[attacker]) {
            cost += attacker ? 1 : 2;
        }
    }
    return cost;
}

static void castle_observe_entry(KiCastleClock *profile, const KiSimulation *s,
                                 const KiCombatRuntime *r, unsigned p,
                                 const KiWorkingInputSelection *selection, unsigned clock) {
    const KiFighter *f = &s->fighters[p];
    const KiActorCommands *c = &r->commands[p];
    const KiVitalState *v = &r->vitals[p];
    unsigned flags = r->players[p].flags;
    KiClockFighter *work = &profile->work.fighters[p];
    /* Read 622D before finalize_opening decrements the turn cooldown. */
    profile->work.turn = 3 * !!s->stage_turn_ticks;
    profile->frame_clock = clock;
    work->character = f->character;
    work->opponent = s->fighters[1 - p].character;
    profile->front[p] = profile->game->effects.order[0];
    /* A zero life value still reaches 28C0 with a danger byte.
     * This path executes the three extra instructions at 28B4. */
    unsigned input_extra = 3 * (!v->life_q8 && v->danger);
    unsigned stream = castle_victory_read(profile, p);
    if (stream) {
        work->victory_read = true;
        input_extra += stream;
    }
    unsigned warning = 4;
    if (v->life_q8 <= 0x2000) {
        warning = 7;
        if (!(r->announcer.music_flags & (1u << p))) {
            warning = r->announcer.suppression ? 27 : 10282;
            if (v->second_bar) {
                /* 29C0 selects the second notice. At 29E0 the stage
                 * cue follows after nine more instructions, long enough
                 * for the device to accept it without a poll retry.
                 * Suppression skips only the notice (10282 - 27). */
                warning += 5;
                if (!(r->announcer.music_flags & 4)) {
                    warning += 13 + 10249;
                }
            }
        }
    }
    if (c->glow_phase && c->glow_phase != 0xc0) {
        profile->failed = true;
        return;
    }
    unsigned fade = !c->glow_phase ? 7 : (clock & 1) ? 12 : 18;
    if (r->freeze_ticks) {
        /* 2A74 branches directly to 21C8. Include the five-cycle slot advance. */
        profile->work.fighters[p].frozen =
            castle_input_cost(profile, selection) + input_extra + warning + fade + 7;
        return;
    }
    /* 2B38 tests the live identity on either side. */
    bool orbiting = f->character == KI_CHARACTER_SABREWULF;
    if (c->afterimage || c->morph_character || (orbiting && c->orbit_count != 3)) {
        profile->failed = true;
        return;
    }
    unsigned orbit = orbiting ? 12 + 4 * !(clock & 31) : 4;
    unsigned reaction = 9, store = 0, timer = v->danger_ticks;
    if (flags & 16) {
        reaction = 7 + 3 * !!c->received_metadata;
    } else if (timer) {
        unsigned extra = 0;
        if (c->finish) {
            if ((r->input.pressed[p] & 1023) || timer <= 71 + !!v->danger) {
                profile->failed = true;
                return;
            }
            if (v->danger) {
                if (r->finishing.type || r->announcer.ultra_mode) {
                    profile->failed = true;
                    return;
                }
                /* 2DA0..2E38 skips the button loop and subtracts two. */
                extra = 21;
                --timer;
            } else {
                extra = 70; /* Ten iterations of the empty button scan. */
            }
        }
        store = 13 + extra;
        reaction = store + 3 + 2 * (timer == 1);
        --timer;
    }
    bool empty = !p && !v->life_q8 && !v->defeated && !r->players[p].active &&
                 !(flags & 20) && !r->finishing.type && f->character == KI_CHARACTER_COMBO &&
                 !(r->players[p].command_gate & 64);
    bool first_bar = empty && !v->second_bar;
    bool danger = empty && v->second_bar && !v->danger && !r->announcer.ultra_mode;
    unsigned combo = 2;
    if (c->previous_reaction) {
        combo = 4;
        if (!(flags & 16)) {
            if (p || (!v->life_q8 && !first_bar && !danger)) {
                profile->failed = true;
                return;
            }
            unsigned hits = r->commands[1].hits;
            if (hits >= 3) {
                /* 2EE8 calls 2F74 before clearing the count. A shorter
                 * chain skips the record update inside 3004. */
                unsigned score = castle_combo_score_cost(r, 1);
                if (!score) {
                    profile->failed = true;
                    return;
                }
                combo = 69 + score + (timer >= 300) - 4 * !v->life_q8;
            } else {
                combo = empty ? 26 : 30 + 3 * (timer >= 340);
            }
        }
    }
    unsigned prefix = castle_input_cost(profile, selection) + input_extra + warning + fade + 24 + orbit + 3 +
                      castle_counter_cost(r, f, p) + reaction + combo;
    bool stun = v->life_q8 && c->previous_reaction && !(flags & 16) && r->commands[1 - p].hits < 3 &&
                timer >= 340 && !c->finish;
    if (stun) {
        /* 2F50 branches before 30EC. Count is read inside 7284.
         * Only Combo's P1 reaction 46 with the ordinary mask clear
         * is covered here. The random return selects the remaining work. */
        if (p || f->character != KI_CHARACTER_COMBO || v->danger ||
            (r->players[p].command_gate & 64) || s->fighters[1].character == KI_CHARACTER_EYEDOL) {
            profile->failed = true;
            return;
        }
        profile->work.fighters[p].reaction_sample = prefix + 16;
        profile->pending_stun = true;
        /* From 5BF0: six cycles to 72AC, short hint path, call, then
         * 54 instructions plus four skipped script words and 2F6C. */
        prefix = prefix + 16 + 6 + 22 + 2 + 54 + 16 + 2;
    }
    if (danger) {
        /* 3134 clamps distance and waits for DIVU before 31CC
         * dispatches 5518. 3244 calls 7284, then 328C installs
         * reaction 46 through the same four script words as stun. */
        unsigned distance = (uint32_t)s->separation_distance_q8 >> 8;
        unsigned setup = 35 + (distance < 192 || distance >= 320) + 30;
        unsigned sample = prefix + 11 + 2 + 17 + 2 + setup + 2 + 10263 + 7 + 2 + 15;
        work->reaction_sample = sample;
        profile->pending_stun = true;
        prefix = sample + 6 + 22 + 2 + 2 + 54 + 16;
    }
    if (first_bar) {
        /* 312C jumps to 31F8, 3208 skips danger and 325C installs
         * reaction 36. Combo has seven leading script command words. */
        prefix += 2 + 6 + 12 + 2 + 54 + 7 * 4;
    }
    /* 842C integrates vertical speed. 85F4 selects the floor before 8754
     * clamps the fighter and 3308 refreshes the grounded counter. */
    if (f->motion_rate != 208 && f->motion_rate != 320) {
        profile->failed = true;
        return;
    }
    int64_t speed = (int64_t)f->velocity_y_q8 * 256 - f->gravity * f->motion_rate;
    int32_t surface = ki_simulation_ground(s, p);
    bool air = f->elevation_q8 + ((speed * f->motion_rate) >> 16) > surface;
    unsigned ground = air ? 0 : 8 + 13 * (r->floor_refresh[p] <= 1);
    if (s->stage_fall_ticks || f->ground_drop_q8) {
        profile->failed = true;
        return;
    }
    int delta = -4; /* 8640 branches directly to 874C on a flat stage. */
    if (s->stage == KI1_STAGE_CASTLE_INTERIOR) {
        delta = castle_stairs(f->x_q8);
    } else if (s->stage >= KI1_STAGE_CASTLE_ROOFTOP && s->stage <= KI1_STAGE_SKY_PLATFORM) {
        if (surface) {
            profile->failed = true;
            return;
        }
        delta = 22; /* 8550 through the fourth strict interior test. */
    } else if (s->stage == KI1_STAGE_COLISEUM) {
        delta = -5; /* Stage 5 variant returns at 8688 before interpolation. */
    } else if (s->stage == KI1_STAGE_CANYON) {
        /* 8680 interpolates the moving nodes. 40F4 uses a different
         * origin for the spring impulse when the contact timer expires. */
        int index = (int32_t)((uint32_t)f->x_q8 - 0xfffd95b4u) / 0x193c;
        delta = 110 + (index < 2 || index >= 48);
    }
    /* 40F4 tests the base stage only, even for the flat variant. */
    if ((s->stage == KI1_STAGE_CANYON || s->stage == KI1_STAGE_COLISEUM) && !air &&
        r->floor_refresh[p] <= 1) {
        int index = (int32_t)((uint32_t)f->x_q8 - 0xfffd89b4u) / 0x193c;
        delta += 56 + (index < 2 || index >= 48);
    }
    /* 3108 skips both flags and life tests once a result is published. */
    if (!stun && !danger) {
        if (prefix <= UINT16_MAX && !first_bar) {
            work->result_load = prefix;
        }
        prefix += r->finishing.result_owner ? 4 : (flags & 20 ? 8 : 11);
    }
    prefix += (air ? 61 : 65) + delta + (air ? 3 : ground);
    if (!air) {
        profile->jump_test[p] = prefix;
    }
    unsigned jump = 0, descriptor = 0;
    if (!air) {
        jump = r->round_ticks > 32 ? 5 : 11;
        if (!stun && jump == 11 && (r->input.held[p] & f->action_mask & 64)) {
            if (!p || r->jump_gate[p] > 1 || !v->life_q8) {
                profile->failed = true;
                return;
            }
            bool right = f->screen_x_q16 > s->fighters[0].screen_x_q16;
            unsigned held = r->input.held[p] & 768;
            if (held != 256 && held != 512) {
                profile->failed = true;
                return;
            }
            descriptor = 38 + 2 * right + 3 * (held == (right ? 512 : 256));
            jump = descriptor + 50;
            /* 33B4 calls 63FC directly. Jago has a nonzero category
             * but exits on the identity test. Eyedol calls 6484. */
            if (f->character == KI_CHARACTER_JAGO) {
                jump += 6;
            } else if (f->character == KI_CHARACTER_EYEDOL) {
                work->jump_sample = prefix + descriptor + 43;
                profile->pending_jump = true;
            }
        }
    }
    profile->work.fighters[p].admit = prefix + jump;
}

/* Native cancellation runs before the vertical callback. Project height
 * to the arcade's 33E0 point before testing landing and command stance. */
static void castle_observe_controls(KiCastleClock *profile, const KiCombatRuntime *r,
                                    const KiSimulation *s, unsigned p) {
    const KiActorCommands *c = &r->commands[p];
    const KiFighter *f = &s->fighters[p];
    const KiGuardState *guard = &r->guards[p];
    unsigned flags = r->players[p].flags, mask = r->cancels[p].mask;
    unsigned held = r->input.held[p], permission = f->action_mask;
    bool interrupt = f->guard_interrupt, land = f->reaction_landing;
    unsigned block = guard->block_script;
    int64_t speed = (int64_t)f->velocity_y_q8 * 256 - f->gravity * f->motion_rate;
    int64_t height = (int64_t)f->elevation_q8 - ki_simulation_ground(s, p) +
                     ((speed * f->motion_rate) >> 16);
    KiClockFighter *work = &profile->work.fighters[p];
    bool jump = height <= 0 && r->round_ticks <= 32 && (held & permission & 64) &&
                !r->jump_gate[p] && r->vitals[p].life_q8;
    if (jump) {
        flags = 2;
        mask = block = 0;
        land = interrupt = false;
        permission = 63;
    }
    unsigned cancel = 8, branch = 0, landing = 0, queue = 0, threat = 0, scan = 0;
    if (mask & 0x8000) {
        if (!p || r->round_ticks > 32) {
            profile->failed = true;
            return;
        }
        int distance = (s->separation_distance_q8 >> 8) - (int)(mask & 0x7fff);
        if (distance < (int)ki_fighter_standing_radius(f->character)) {
            work->redirect = true;
            cancel = distance < 0 ? 24 : 32;
            goto done;
        }
        if ((s->fighters[0].screen_x_q16 < f->screen_x_q16) != (f->facing < 0)) {
            profile->failed = true;
            return;
        }
        cancel = 35;
    } else if (mask & r->cancels[p].pressed) {
        cancel = 16 + (flags & 1);
        if (!((held ^ ((flags & 1) << 7)) & 192)) {
            work->redirect = true;
            cancel += 6;
            goto done;
        }
    }
    branch = block ? 8 : 3;
    if (block && (flags & 192) == 64) {
        branch += 4;
        if ((uint8_t)r->players[p].group == (uint8_t)guard->block_group) {
            work->redirect = true;
            branch += 4;
            goto done;
        }
    }
    landing = 4;
    if (land) {
        if (height > 2048) {
            landing = 8;
        } else {
            if (speed > 0 || !p) {
                profile->failed = true;
                return;
            }
            landing = 226;
            for (unsigned i = 0; i < 32; ++i) {
                if (r->attacks[i].owner == p) {
                    landing += 3 + 2 * !!r->attacks[i].life;
                }
            }
            /* Early 354C pass. Resume at 3554 with the landing mask. */
            interrupt = true;
            permission = 191;
        }
    }
    if (c->queued_action) {
        queue = 5;
        goto done;
    }
    queue = 3;
    if (r->round_ticks > 32) {
        threat = 6;
        goto done;
    }
    unsigned ticks = guard->ticks;
    threat = 6 + (!ticks ? 4 : ticks == 1 ? 7 : 6) + 3 + 4 * !c->finish;
    bool check = !c->finish && interrupt;
    if (!check) {
        threat += flags & 8 ? 4 : 7;
        check = (flags & 8) || !(flags & 6);
    }
    if (check) {
        threat += 3;
        if (ticks > 1 && guard->source) {
            if ((held & (f->facing < 0 ? 512 : 256))) {
                profile->failed = true;
                return;
            }
            threat += 14 + (f->facing < 0);
        }
    }
    if (c->pending || (r->input.released[p] & 63)) {
        profile->failed = true;
        return;
    }
    if (r->input.pressed[p] & permission & 63) {
        scan = 10 + (height > 0 ? 4 : jump ? 7 : held & 128 ? 11 : 12);
    } else if (f->character == KI_CHARACTER_EYEDOL) {
        bool up = height > 0;
        unsigned stance = up ? 2 : (held & 128) ? 1 : 0;
        scan = 21 + (up ? 6 : stance ? 13 : 14) + ki_commands_eyedol_idle_cycles(stance) + 2;
    } else if (held & permission & 128) {
        scan = 27;
    } else {
        scan = 25;
    }
done:
    profile->work.fighters[p].before_land = cancel + branch + landing;
    if (p && r->finishing.result_ticks == 190 && r->finishing.result_owner == 8 &&
        !(flags & 16)) {
        /* 36DC..3778 enters the winner action through 63EC instead
         * of the ordinary no-button scan at 377C. The order pass
         * visits all 32 slots unless already in front. */
        if (f->character != KI_CHARACTER_SABREWULF || scan != 25 || r->finishing.type ||
            r->result_mode != KI_RESULT_ORDINARY || r->boss_death_ticks) {
            profile->failed = true;
            return;
        }
        unsigned order = profile->front[p] == p ? 15 : 346;
        scan = order + 105;
    }
    profile->work.fighters[p].after_land = queue + threat + scan;
}

/* Castle only, from the return to 3854 through the first 2088 or 3CAC.
 * The native actor has already performed free movement when we observe
 * its fields. Use the entry notice to distinguish expiry from no push. */

static unsigned castle_fighter_motion_cost(KiCastleClock *profile, const KiFighter *f, unsigned p,
                                           unsigned flags, unsigned notice, int direction,
                                           unsigned front, bool order, unsigned priority,
                                           bool clipped) {
    unsigned cost = 0;
    if (f->impact_impulse_q8 || f->impact_speed_q8) {
        cost += 28 + (f->impact_speed_q8 <= f->impact_decay_q8) - 3 * !!f->impact_impulse_q8;
    }
    if (f->character == KI_CHARACTER_CINDER) {
        cost += flags & 4 ? 4 : 22 + (f->facing < 0) + !!direction + clipped;
    }
    unsigned crouch = flags & 1;
    if (flags & 2) {
        return cost + 59 + 2 * p - crouch;
    }
    if (flags & 4) {
        return cost + 25;
    }
    cost += 55 + p + crouch;
    if (p && order) {
        /* 398C can skip the insertion or move either fighter to the front. */
        cost += priority == 2 ? 21 : front == (p ^ priority) ? 39 : 370;
    }
    unsigned period = ki_fighter_walk_period_q8(f->character);
    if ((direction && !crouch) || (!direction && f->push_notice >= 5 && !crouch)) {
        if (f->character == KI_CHARACTER_FULGORE) {
            cost -= 3;
        }
        if (f->character == KI_CHARACTER_CINDER) {
            cost += 2;
        }
    }
    if (direction) {

        /* 3AC4 adds the period on zero as well as underflow. At
         * exactly zero 3AD4 then subtracts it again. */
        unsigned step = ki_fighter_walk_step_q8(f->motion_rate);
        bool back = direction != f->facing;
        if (back && !f->walk_phase_q8) {
            cost += 2;
        }
        return cost + 74 + 2 * p - 17 * crouch + back * (1 + (f->facing > 0)) +
               (back ? f->walk_phase_q8 >= period - step : f->walk_phase_q8 < step);
    }
    if (f->push_notice >= 5) {
        if (crouch) {
            profile->failed = true;
            return 0;
        }
        return cost + 29 + (f->walk_phase_q8 >= period - 192);
    }
    return cost + 4 * !!notice;
}

/* 53F4 scans from slot 2. Slot 31 is the overflow destination. */
static unsigned clock_free_actor(const KiEffectsState *e, unsigned start) {
    while (start < 31 && e->actors[start].type) {
        ++start;
    }
    return start;
}

static unsigned castle_fighter_status_cost(KiCastleClock *profile, unsigned p) {
    const KiEffectsState *e = &profile->game->effects;
    KiClockFighter *f = &profile->work.fighters[p];
    unsigned clock = profile->frame_clock;
    unsigned cost = 19;
    unsigned start = 2;
    profile->ambient_player = p;
    if (f->character == KI_CHARACTER_CINDER) {
        if (!(clock & 1)) {
            unsigned slot = 0;
            while (slot < KI_PARTICLES && e->particles[slot].type) {
                ++slot;
            }
            if (slot == KI_PARTICLES) {
                profile->failed = true;
                return 0;
            }
            f->ambient = 44 + 2 * p + 8 * slot;
            return f->ambient + 105;
        }
        cost += 5;
    }
    if (f->character == KI_CHARACTER_GLACIUS) {
        cost += 5;
        if (!(clock & 15)) {
            unsigned slot = clock_free_actor(e, 2);
            if (slot == 31) {
                profile->failed = true;
                return 0;
            }
            f->ambient = 235 + 6 * (slot - 2);
            cost = f->ambient + 151;
            start = slot + 1;
        }
    }
    const KiHitStatus *h = &e->status[p];
    if (!h->ticks) {
        return cost;
    }
    if ((h->phase >> 4) + 1 < (h->phase & 15)) {
        return cost + 10;
    }
    unsigned slot = clock_free_actor(e, start);
    if (slot == 31) {
        profile->failed = true;
        return 0;
    }
    return cost + 291 + 6 * (slot - 2) + 2 * (h->ticks <= 26);
}

static inline void castle_observe_trail(KiCastleClock *profile, const KiSimulation *s,
                                        unsigned player, const KiEffectsState *effects,
                                        unsigned group, unsigned flags, unsigned working_held,
                                        unsigned ticks, unsigned charges, uint32_t choice) {
    {
        if (player != 1) {
            profile->failed = true;
            return;
        }
        const KiEffect *slots = effects->actors;
        unsigned pos = 9;
        while (pos < 32 && slots[pos].type) {
            ++pos;
        }
        unsigned allocate = 0, duration = 18;
        if (!(choice & 15)) {
            if ((ticks || charges) && !(flags & 4)) {
                /* B080 skips the charge test when the trail counter survives.
                 * B0B8 scans the pool before choosing height and speed. */
                if (pos >= 32) {
                    profile->failed = true;
                    return;
                }
                allocate = ticks ? 29 : 32;
                bool air = s->fighters[player].shadow_height_q8 != 0;
                unsigned speed = flags & 2 ? 1 : group == 1 ? 10 + !(working_held & 512) : 4;
                duration = allocate + 342 + 6 * (pos - 9) + 5 * !!ticks + speed + air;
                if (!(flags & 1)) {
                    duration += 4 + 2 * air;
                }
            } else {
                duration += 12 + (ticks ? 1 : charges ? 4 : 0);
            }
        }
        profile->work.allocation = allocate;
        profile->work.trail = duration;
        profile->next = 1;
    }
}



static unsigned planar_camera_cost(KiCastleClock *profile, unsigned stage, int32_t camera) {
    if (camera < 0 || stage >= sizeof ki_planar_motion / sizeof *ki_planar_motion ||
        !ki_planar_motion[stage] || !ki_planar_motion[stage]->divisor) {
        profile->failed = true;
        return 0;
    }
    unsigned view = (unsigned)camera / ki_planar_motion[stage]->divisor;
    /* 30B10 copies the terminal map position only on overshoot. */
    unsigned clamp = view > 792;
    if (clamp) {
        view = 792;
    }
    unsigned phase = view & 7, frame = view >> 3;
    unsigned odd = phase ? ki_planar_motion[stage]->odd[frame * 7 + phase - 1] : 0;
    /* CE4C checks the second group of flat stages before CD9C. */
    unsigned decode = ki_planar_motion[stage]->keys[frame] ? 83494 : 221314;
    return clamp + 3 * (stage >= 10) + decode + !phase + 1200 * phase + 112 * odd;
}

static inline unsigned castle_camera_cost(KiCastleClock *profile, int32_t camera) {
    return planar_camera_cost(profile, KI1_STAGE_CASTLE_INTERIOR, camera);
}

static unsigned castle_shake_work(const KiGame *g, bool was_active, unsigned clock) {
    if (!g->simulation.shake_active) {
        return was_active ? 16 : 0;
    }
    return 17 + 3 * !(clock & 3) + 3 * !g->simulation.stage_shake;
}

static void castle_record_draw(void *ctx, uint32_t draw) {
    KiCastleClock *profile = ctx;
    KiClockWork *w = &profile->work;
    if (w->burst.cursor < w->burst.count) {
        unsigned j = w->burst.cursor++;
        w->burst.offsets[j] += w->burst.delay;
        if (j % w->burst.stride == w->burst.stride - 3 && (draw & 1)) {
            w->burst.delay += 2;
            if (w->slot[w->burst.slot] > UINT16_MAX - 2) {
                profile->failed = true;
                return;
            }
            w->slot[w->burst.slot] += 2;
        }
    }
    KiClockFighter *tail = &profile->work.fighters[profile->ambient_player];
    if (tail->ambient &&
        tail->ambient_draws < (tail->character == KI_CHARACTER_GLACIUS ? 5u : 4u)) {
        if (++tail->ambient_draws == 2 && tail->character == KI_CHARACTER_GLACIUS) {
            tail->frost_branch = (draw & 31) <= 18;
            tail->tail += tail->frost_branch;
        }
    }
    if (profile->pending_hint || profile->pending_reaction) {
        KiClockFighter *actor = &profile->work.fighters[profile->work.player];
        KiClockOp *op = &actor->ops[actor->n - 1];
        if (profile->pending_hint) {
            unsigned chance = op->extra;
            op->extra = 10 * ((draw & 255) <= chance) + (chance + ((256 - chance) >> 3) + 4 >= 256);
        } else {
            op->extra = !(draw & 7);
        }
        profile->pending_hint = profile->pending_reaction = false;
    }
    if (profile->pending_stun) {
        profile->pending_stun = false;
        /* With the default switch and no boss, zero low bits visit
         * 72B8..72F0. A set +E4 takes the two-instruction jump
         * at 72F4 in place of the single load at 72FC. */
        if (!(draw & 7)) {
            unsigned extra = 15 + !!profile->game->combat.vitals[0].half_damage;
            profile->work.fighters[0].admit += extra;
            if (profile->jump_test[0]) {
                profile->jump_test[0] += extra;
            }
        }
    }
}

static void castle_record_before(void *ctx, const KiSimulation *s, unsigned p) {
    KiCastleClock *profile = ctx;
    const KiFighter *f = &s->fighters[p];
    profile->prior_notice[p] = f->push_notice;
    profile->work.fighters[p].prior =
        (KiClockPrior){f->animation,    f->motion_timer_q8, f->motion_index,
                       f->motion_frame, f->motion_group,    f->crouch_phase_q8};
}

static bool clock_layered_stage(unsigned stage) {
    return stage == KI1_STAGE_CANYON || stage == KI1_STAGE_COLISEUM;
}

static void castle_record_entry(void *ctx, const KiSimulation *s, const KiCombatRuntime *r,
                                unsigned p, const KiWorkingInputSelection *sel, unsigned clock) {
    KiCastleClock *profile = ctx;
    if (!p && clock_layered_stage(s->stage)) {
        profile->prior_center = s->stage_camera.camera.value[0] + s->stage_camera.skew;
        profile->prior_zoom = s->stage_camera.camera.value[3];
    }
    castle_observe_entry(profile, s, r, p, sel, clock);
}

static void castle_record_controls(void *ctx, const KiCombatRuntime *r, const KiSimulation *s,
                                   unsigned p) {
    KiCastleClock *profile = ctx;
    castle_observe_controls(profile, r, s, p);
}

static void castle_record_command(void *ctx, unsigned p, unsigned cycles,
                                  const KiCommandResult *result) {
    KiCastleClock *profile = ctx;
    if (!cycles || result->error || (!result->matched && cycles != 21)) {
        profile->failed = true;
        return;
    }
    profile->work.fighters[p].match = cycles + (result->action >= 0 ? 9 : 4);
}

static void castle_record_action(void *ctx, const KiActionWork *a) {
    KiCastleClock *profile = ctx;
    if (profile->pending_jump && a->player == 1) {
        profile->pending_jump = false;
        if (a->category != 14 || (a->action != 15 && a->action != 23)) {
            profile->failed = true;
            return;
        }
        unsigned chance = a->prior_chance;
        profile->work.fighters[1].admit +=
            49 + 10 * a->published + (chance + ((256 - chance) >> 3) + 4 >= 256);
        return;
    }
    unsigned order = profile->front[a->player] == a->player ? 15 : 346;
    if (a->free_crouch) {
        profile->work.fighters[a->player].action = order + 41 + 3;
        profile->work.fighters[a->player].action_draw = 0;
        return;
    }
    if (!a->player || profile->game->combat.finishing.result_owner) {
        profile->failed = true;
        return;
    }
    unsigned chance = a->prior_chance;
    KiClockFighter *f = &profile->work.fighters[a->player];
    unsigned cost = 42;
    if (a->category >= 40) {
        cost += 2;
    } else if (a->category && ki_character_original(f->character) < 3) {
        cost += 6;
    } else if (a->category) {
        cost = 91 + 10 * a->published + (chance + ((256 - chance) >> 3) + 4 >= 256);
        f->action_draw = order + 44;
    }
    f->action = order + cost - (a->action == 11) + 3;
}

static void castle_record_land(void *ctx, unsigned p, unsigned flags) {
    KiCastleClock *profile = ctx;
    const KiFighter *f = &profile->game->simulation.fighters[p];
    profile->work.fighters[p].short_landing =
        f->script_rate == 320 &&
        (f->character == KI_CHARACTER_SABREWULF || f->character == KI_CHARACTER_JAGO);
    profile->work.fighters[p].landed = true;
    profile->work.fighters[p].air_flags = flags;
}

static void castle_record_script(void *ctx, unsigned p, const KiCombatState *state,
                                 const KiInput *input, bool returning) {
    KiCastleClock *profile = ctx;
    const KiGame *g = profile->game;
    const KiFighter *f = &g->simulation.fighters[p];
    const KiAnimationState *anim = &g->animation[p];
    KiClockFighter *actor = &profile->work.fighters[p];
    /* The timed landing pose was already charged by clock_landing at 354C. */
    if (actor->landed && !actor->landing_recorded && actor->n && actor->ops[actor->n - 1].frame) {
        actor->landing_recorded = true;
        actor->n = 0;
    }
    if (actor->n) {
        profile->failed = true;
        return;
    }
    profile->work.player = p;
    profile->work.fighters[p].script = (KiClockScript){0,
                                                       state->active,
                                                       state->timer_q8,
                                                       anim->script_active,
                                                       anim->timer_q8,
                                                       state->flags,
                                                       f->animation,
                                                       f->motion_timer_q8,
                                                       f->motion_index,
                                                       f->motion_frame,
                                                       f->motion_group,
                                                       f->crouch_phase_q8,
                                                       input->down,
                                                       returning,
                                                       f->motion_variant};
}

static void castle_record_opcode(void *ctx, unsigned p, uint32_t address, unsigned frame,
                                 unsigned code) {
    KiCastleClock *profile = ctx;
    const KiGame *g = profile->game;
    const KiFighter *f = &g->simulation.fighters[p];
    const KiCombatRuntime *r = &g->combat;
    if (profile->work.player != p) {
        profile->failed = true;
        return;
    }
    KiClockFighter *actor = &profile->work.fighters[p];
    if (actor->n >= 64) {
        profile->failed = true;
        return;
    }
    unsigned x = frame ? 0 : castle_script_byte(profile, address + 2);
    unsigned extra = 0;
    if (!frame) {
        switch (code) {
        case 0:
            extra = !!r->commands[p].received_metadata;
            if (r->finishing.result_ticks) {
                extra |= r->finishing.owner == p + 16 ? 4 : 2;
            }
            break;
        case 23: {
            /* 07128 ends the other fighter's combo before clearing
             * its count. 03004 adds a score bonus and updates records. */
            unsigned attacker = 1 - p;
            if (r->commands[attacker].hits >= 3) {
                unsigned score = castle_combo_score_cost(r, attacker);
                if (p || !score) {
                    profile->failed = true;
                    return;
                }
                extra = 35 + (r->vitals[p].danger_ticks >= 300) + score;
            }
            break;
        }
        case 8:
            extra = ki_combat_threat_in_range(&g->simulation, 1 - p, (uint32_t)f->x_q8,
                                              (uint32_t)f->depth_q8 + 68608u, x);
            break;
        case 16:
            if (x) {
                unsigned side = x >= 10 ? 1 - p : p;
                unsigned position = x >= 10 ? 1 : x;
                extra = g->effects.order[position - 1] != side;
            }
            break;
        case 17: {
            /* 06D08 skips both axis stores on an opposing retained
             * axis. The finishing lock takes a separate path before
             * either multiply, outside this clock's tested domain. */
            if (g->cpu_ai_state.reserved[10] || g->cpu_ai_state.reserved[11]) {
                profile->failed = true;
                return;
            }
            uint32_t dot = (uint32_t)g->simulation.axis_x * (uint32_t)f->motion_axis_x +
                           (uint32_t)g->simulation.axis_z * (uint32_t)f->motion_axis_z;
            extra = dot >> 31;
            break;
        }
        case 21:
            while (extra < 29 && g->effects.actors[2 + extra].type) {
                ++extra;
            }
            break;
        case 25:
            /* 722C clears both walk phase and push notice before 3A04. */
            profile->prior_notice[p] = 0;
            profile->pending_reaction = r->vitals[p].danger_ticks >= 300;
            break;
        case 60: {
            uint8_t category = x;
            if ((x < 11 && !ki_cpu_ai_data_read_byte(NULL, 0x880353d3u + x, &category)) ||
                category >= 64) {
                profile->failed = true;
                return;
            }
            extra = g->cpu_ai_state.hints.chance[category];
            profile->pending_hint = true;
            break;
        }
        case 84:
            extra = (int16_t)((uint32_t)f->velocity_x_q8 * (uint32_t)f->facing) < 0
                        ? (g->simulation.fighters[1 - p].shadow_height_q8 ? 1 : 2)
                        : 0;
            break;
        case 22:
            if (!r->vitals[p].second_bar) {
                break;
            }
            /* 6EB4 repeats the final pose once a winner is present.
             * The first pass goes through 6EE0 and 6FA4, then D8F0
             * latches the winner's sector rate before returning. */
            if (p || f->character != KI_CHARACTER_COMBO || r->vitals[p].life_q8 ||
                r->finishing.type || r->result_mode != KI_RESULT_ORDINARY ||
                g->simulation.fighters[1].character != KI_CHARACTER_SABREWULF) {
                profile->failed = true;
                return;
            }
            if (r->finishing.result_owner == 8) {
                extra = 21 + 4 + 2;
            } else if (!r->finishing.result_owner && !r->players[1].group &&
                       !(r->announcer.music_flags & 8) && !r->announcer.ultra_mode &&
                       r->vitals[p].danger && !r->vitals[1].second_bar && r->cpu_mask == 2) {
                extra = 21 + 11 + 24 + 12 + 10249 + 64 +
                        (g->simulation.fighters[1].motion_rate >= 256);
            } else {
                profile->failed = true;
                return;
            }
            break;
        case 45:
            extra = !!r->announcer.suppression;
            break;
        case 49:
        case 50:
            extra = r->announcer.ultra_mode ? 2 : !!r->vitals[p].danger;
            break;
        case 58:
            extra = x == 0xbb ? r->commands[p].charge_count : r->commands[p].render_flags;
            break;
        }
    }
    actor->ops[actor->n++] = (KiClockOp){address,
                                         frame,
                                         code,
                                         r->players[p].flags,
                                         x,
                                         frame ? 0 : castle_script_byte(profile, address + 3),
                                         f->shadow_height_q8,
                                         f->velocity_y_q8,
                                         r->vitals[p].life_q8,
                                         r->vitals[p].danger_ticks,
                                         r->vitals[p].second_bar,
                                         extra};
}

static void castle_record_idle(void *ctx, unsigned p, unsigned choice) {
    KiCastleClock *profile = ctx;
    profile->work.fighters[p].idle = choice;
}

static void castle_record_tail(void *ctx, unsigned p, int direction, unsigned notice,
                               unsigned priority, bool clipped) {
    KiCastleClock *profile = ctx;
    const KiGame *g = profile->game;
    const KiFighter *f = &g->simulation.fighters[p];
    const KiCombatState *state = &g->combat.players[p];
    const KiEffectsState *e = &g->effects;
    unsigned flags = state->active                     ? state->flags
                     : f->animation == KI_ANIM_LANDING ? 4
                     : f->crouching                    ? 1
                     : f->airborne                     ? 2
                                                       : 0;

    unsigned front = e->order[0], ordering = 0;
    if (p && g->combat.downed_priority) {
        unsigned downed = g->combat.downed_priority & 1;
        ordering = 14 + 331 * (front != downed);
        front = downed;
    }
    unsigned cost = ordering + castle_fighter_motion_cost(profile, f, p, flags, profile->prior_notice[p],
                                                          direction, front, notice, priority, clipped);
    unsigned status = f->character == KI_CHARACTER_SABREWULF
                          ? 19 + 2 * !!profile->trails[p]
                          : castle_fighter_status_cost(profile, p);
    profile->work.fighters[p].motion = 2 + 4 * p + cost;
    profile->work.fighters[p].tail = profile->work.fighters[p].motion + status;
}

static void castle_record_trail(void *ctx, const KiSimulation *s, unsigned p,
                                const KiEffectsState *e, unsigned group, unsigned flags,
                                unsigned held, unsigned ticks, unsigned charges, uint32_t choice) {
    KiCastleClock *profile = ctx;
    castle_observe_trail(profile, s, p, e, group, flags, held, ticks, charges, choice);
}

/* 0964 runs on both passes, before the freeze counters are advanced. */
static unsigned clock_freeze(const KiCombatRuntime *r) {
    return 12 + (r->pending_freeze ? 4 : r->freeze_ticks ? 3 : 0);
}

static bool clock_planar_stage(unsigned stage) {
    return stage == KI1_STAGE_MOUNTAIN_TEMPLE || stage == KI1_STAGE_TIGER_SHRINE ||
           stage == KI1_STAGE_ALTAR || stage == KI1_STAGE_LAVA_BRIDGE ||
           stage == KI1_STAGE_INDUSTRIAL_WAREHOUSE;
}

/* Each active spark adds a world point and a projection. A failed
 * projection leaves a zero scale for both rejection paths. Distinguish
 * the near plane at 1A13C from the later X limit at 1A16C. */
static unsigned clock_flat_particles(const KiGame *g) {
    const KiSimulation *s = &g->simulation;
    KiFlatEffectCamera view = ki_flat_effect_camera(s->camera_x_q8, s->camera_y_q8);
    const float c = .998451173305511474609375f, sn = .0556353218853473663330078125f;
    const float cz = (68608.0f - 58368.0f * c) / 65536.0f;
    unsigned cost = 0;
    for (unsigned i = 0; i < KI_PARTICLES; ++i) {
        const KiParticle *p = &g->effects.particles[i];
        if (!p->type) {
            continue;
        }
        float screen[3];
        cost += 17;
        if (ki_flat_effect_project(&view, p->x, p->y, p->z, screen)) {
            cost += 56;
        } else {
            float y = p->y * .0000152f + 3.0f - view.y;
            float z = p->z * .0000152f - cz;
            cost += z * c - y * sn < .05f ? 29 : 41;
        }
    }
    return cost;
}

static bool clock_rooftop_stage(unsigned stage) {
    return stage == KI1_STAGE_CASTLE_ROOFTOP || stage == KI1_STAGE_CHICAGO_ROOFTOP ||
           stage == KI1_STAGE_DESERT_ROOFTOP;
}

/* D390 projects 31 zero vectors in the three rooftop openings. They
 * all take the same path. The camera is still the actor camera here,
 * before the later rotation for drawing the scene. */
static unsigned clock_rooftop_projection(KiCastleClock *profile) {
    const KiGame *game = profile->game;
    const KiSimulation *s = &game->simulation;
    const KiLayeredCamera *camera = &s->projected_actor_camera;
    if (camera->value[12] != 31) {
        profile->failed = true;
        return 0;
    }
    KiLayeredProjection projection = ki_layered_prepare_projection(camera);
    const float origin[3] = {0};
    int32_t point[3] = {0};
    ki_layered_project_point(&projection, origin, point);
    unsigned angles = roof_angle_cycles(camera->value[4]) + roof_angle_cycles(camera->value[5]);
    unsigned cost = 2 * angles + 31 * (point[2] ? 27 : 16);
    for (unsigned i = 0; i < KI_PARTICLES; ++i) {
        const KiParticle *p = &game->effects.particles[i];
        if (p->type) {
            ki_simulation_project_point(s, p->x, p->y, p->z, point);
            if (!point[2]) {
                profile->failed = true;
                return 0;
            }
            cost += 17 + 56;
        }
    }
    return cost;
}

/* 09F0..0EC8 for centered, low-skew openings. The spring mesh has
 * already advanced when the world observer reads the forty nodes. */
static unsigned clock_layered_setup(KiCastleClock *profile) {
    const KiSimulation *s = &profile->game->simulation;
    const KiFighter *p = s->fighters;
    bool mode = s->stage == KI1_STAGE_COLISEUM;
    int a = p[0].x_q8, b = p[1].x_q8;
    int old = profile->prior_zoom;
    if (a < -131072 || a > 131072 || b < -131072 || b > 131072 || old < 58368 || old > 158364 ||
        s->stage_zoom_hold || s->stage_zoom_ticks > 32 || s->stage_camera.skew ||
        s->stage_camera.camera.value[3] >= 228870) {
        profile->failed = true;
        return 0;
    }
    for (unsigned i = 0; i < KI_PARTICLES; i++) {
        if (profile->game->effects.particles[i].type) {
            profile->failed = true;
            return 0;
        }
    }
    int gap = abs(a - b);
    int target = (gap > 57344 ? gap : 57344 - ((57344 - gap) >> 2)) + 8192;
    bool intro = s->stage_zoom_ticks == 32;
    if (intro) {
        target = 63488;
    }
    int first = p[0].shadow_height_q8 + 4 * p[0].velocity_y_q8;
    int second = p[1].shadow_height_q8 + 4 * p[1].velocity_y_q8;
    int vertical = 2 * ((first > second ? first : second) + 6144);
    int distance = target > vertical ? target : vertical;
    int offset = s->target_x_q8 - profile->prior_center;
    int limit = 154000 - (int)((int64_t)154000 * s->stage_camera.camera.value[3] / 228870);
    if (vertical >= 75000 || distance >= 228870 || offset < -16384 || offset > 16383 ||
        abs(profile->prior_center + (offset >> 3)) > limit) {
        profile->failed = true;
        return 0;
    }
    unsigned camera = 258 + 3 * mode + (a < b) + 3 * intro + (second >= first) +
                      (vertical >= target) + (distance <= 58368) +
                      4 * ((distance < 58368 ? 58368 : distance) < old);
    camera -= 3 * (gap > 57344);
    /* D4CC uses three spring passes on Canyon and one on Coliseum.
     * D6C4 skips fifteen instructions per node for an airborne fighter.
     * D700 weighs each foot within 0.2 world units. */
    unsigned mesh = mode ? 4871 : 12317;
    for (unsigned i = 0; i < 2; i++) {
        if (p[i].shadow_height_q8) {
            continue;
        }
        mesh += 40 * 15;
        float x = (float)p[i].x_q8 / 65536.0f;
        for (unsigned j = 5; j < 45; j++) {
            if (fabsf(x - s->stage_mesh.node[j][0]) <= 0.2f) {
                mesh += mode ? 10 : 8;
            }
        }
    }
    /* D390 projects the second vertex bank. */
    return camera + mesh + 1621;
}

/* 53AC samples the bat's new orbit position. This is available after
 * its actor update, before spread draws and the world pass. */
static unsigned castle_bat_stairs(const KiEffect *e) {
    return e->type == 18 && (e->kind == 20 || e->kind == 21) ? castle_stairs(e->x) : 0;
}

static void castle_record_world(void *ctx, const KiSimulation *s, const KiCombatRuntime *r,
                                unsigned clock, bool shaking) {
    KiCastleClock *profile = ctx;
    const KiGame *g = profile->game;
    if (s != &g->simulation || r != &g->combat) {
        profile->failed = true;
        return;
    }
    if (profile->extra_pass) {
        profile->work.world = clock_freeze(r);
        return;
    }
    bool castle = s->stage == KI1_STAGE_CASTLE_INTERIOR;
    bool rooftop = clock_rooftop_stage(s->stage);
    bool layered = clock_layered_stage(s->stage);
    if (!castle && !rooftop && !layered && !clock_planar_stage(s->stage)) {
        profile->failed = true;
        return;
    }
    unsigned active = 0;
    for (unsigned i = 2; i < 32; ++i) {
        const KiEffect *e = &g->effects.actors[i];
        if (castle && i >= 6 && i <= 8) {
            profile->work.slot[i] += castle_bat_stairs(e);
        }
        /* The spread source itself is excluded by the type table. */
        if (e->type && e->type != 16) {
            /* A late emitter can reuse a slot that already ran. The
             * first projection of its new frame follows this hook. */
            bool newborn = e->type == 17 && !e->frame && (e->group == 1 || e->group == 51);
            if (castle && !e->scale && !newborn) {
                profile->failed = true;
                return;
            }
            ++active;
            profile->work.last_projected = i;
        }
    }
    if (castle && active < 7) {
        profile->failed = true;
        return;
    }
    const KiFighter *p = s->fighters;
    int y0 = p[0].elevation_q8, y1 = p[1].elevation_q8;
    unsigned height = (y1 > y0) + 2 * ((y1 > y0 ? y1 : y0) >= 8192);
    unsigned camera = 1746 + 15 * active + height + castle_shake_work(g, shaking, clock) -
                      3 * (!layered && s->separation_distance_q8 > 0xe000);
    if (rooftop) {
        camera = 1633 + height + 15 * active + clock_rooftop_projection(profile);
    } else if (layered) {
        camera += clock_layered_setup(profile);
    } else {
        /* 0C3C clips the midpoint. 0DF0..0E10 caps the camera
         * step at 1024. After that step the remaining difference
         * lies in [-7168,7175] exactly when no cap was needed. */
        int delta = s->target_x_q8 - s->camera_x_q8;
        camera += (p[0].x_q8 + p[1].x_q8 < 0) + (delta < -7168 || delta > 7175);
        /* 0C74..0C78 also run on equality with the Castle limit. */
        if (castle) {
            camera += 2 * (s->target_x_q8 == 682 * 256);
        } else {
            camera += clock_flat_particles(g);
        }
    }
    unsigned order = rooftop ? 340 + 15 * active : 348 + 21 * active + 2 * !castle;
    if (layered) {
        /* 11F8..1220: only fighters at full scale take the clamp. */
        order = 352 + 18 * active + 4 * (p[0].projection_scale >= 4096) +
                4 * (p[1].projection_scale >= 4096);
    }
    if (s->prior_gap > -3000 && s->prior_gap < 3000) {
        order += 8;
        bool left = s->prior_fighters[0].screen_x_q16 < s->prior_fighters[1].screen_x_q16;
        if (left != (p[0].screen_x_q16 < p[1].screen_x_q16)) {
            /* 1268..12A4 negates the retained axes and calls 5880 twice.
             * P2 always takes the height exit on these crossings. */
            if (p[1].shadow_height_q8 <= 8192 || p[0].shadow_height_q8) {
                profile->failed = true;
                return;
            }
            if (s->separation_distance_q8 < 0xb00) {
                profile->failed = true;
                return;
            }
            order += 32 + 27 * (r->players[0].group < 2);
        }
    }
    if (castle && order == 348 + 21 * active) {
        profile->work.order_cycles = order;
    }
    profile->work.world =
        clock_freeze(r) + camera + 12 + 7 + 399 + 56 * active + 2 + 1192 + order + 8;
    if (r->finishing.result_owner) {
        /* 22D4..22F8 finds an ordinary result. 2374 decrements
         * before 239C checks the perfect bonus and skips CPU wins. */
        if (r->finishing.result_owner != 8 || r->result_mode != KI_RESULT_ORDINARY ||
            r->finishing.type || r->cpu_mask != 2 || r->finishing.result_ticks < 61) {
            profile->failed = true;
            return;
        }
        profile->work.world += 10 + 12 + 7 * (r->finishing.result_ticks == 101);
    }
    if (!rooftop && !layered) {
        profile->work.background =
            2 + planar_camera_cost(profile, s->stage, s->camera_x_q8) + 9 + 2;
    }
}

static void castle_record_attack(void *ctx, unsigned i, const KiAttack *hit) {
    KiCastleClock *profile = ctx;
    const KiGame *g = profile->game;
    if (i || hit->credit != 1) {
        profile->failed = true;
        return;
    }
    if (profile->work.contact.life) {
        profile->failed = true;
        return;
    }
    profile->work.contact.protected_target = !!g->combat.commands[0].invulnerability;
    profile->work.contact.owner = hit->owner;
    profile->work.contact.life = hit->life;
}

static void castle_record_polygons(void *ctx, int orient, int facing, bool allowed, bool box,
                                   const KiActorCommands *a, const KiActorCommands *d,
                                   const int16_t attack[8], const int16_t victim[16]) {
    KiCastleClock *profile = ctx;
    const KiGame *g = profile->game;
    if (box || d->attack_slot || g->combat.breaker_force) {
        profile->failed = true;
        return;
    }
    KiClockContact *c = &profile->work.contact;
    if (c->vertices) {
        profile->failed = true;
        return;
    }
    c->defender_facing = g->simulation.fighters[0].facing;
    c->orient = orient;
    c->facing = facing;
    c->allowed = allowed;
    c->unequal = a->priority != d->priority;
    /* A zero class returns at 9228. Keep the later class-table offset
     * only for ordinary, untied reactions rejected at 9360. */
    unsigned index = a->attack_class * 20u + d->attack;
    if (!a->attack_class) {
        c->reject = 1;
    } else if (!allowed && (!a->priority || c->unequal) && index < UINT8_MAX) {
        c->reject = 1 + index;
    }
    c->priority = d->priority;
    for (unsigned i = 0; i < 8; ++i) {
        c->polygons[i] = attack[i];
        c->polygons[i + 8] = victim[i];
    }
    c->vertices = 16;
}

static void castle_record_before_hit(void *ctx, unsigned a, unsigned v) {
    KiCastleClock *profile = ctx;
    const KiGame *g = profile->game;
    const KiCombatRuntime *r = &g->combat;
    if (v || r->vitals[a].second_bar ||
        (r->vitals[v].danger &&
         (!r->commands[v].finish || r->vitals[v].life_q8 || r->announcer.ultra_mode ||
          g->simulation.fighters[v].character != KI_CHARACTER_COMBO ||
          g->simulation.fighters[a].character != KI_CHARACTER_SABREWULF))) {
        profile->failed = true;
        return;
    }
    KiClockImpact *h = &profile->work.contact.impact;
    h->turning = !!g->simulation.stage_turn_ticks;
    h->previous = !!r->commands[v].previous_reaction;
    h->retain = !!(r->players[v].command_gate & 64);
    /* 9A80..9AE8 compares total health with a 0x8000 first-bar
     * allowance. Only the second bar scales a deficit. */
    bool second = r->vitals[v].second_bar;
    int delta = ((int)r->vitals[v].life_q8 - (int)r->vitals[a].life_q8 - 32768 * second) >> 8;
    h->scale_cost = 23 - 4 * second;
    if (second || delta >= 0) {
        h->scale_cost += 7 + (delta <= -48 || delta >= 64);
    }
    /* 9B70 tests the low-life threshold before adding stun. */
    if (!r->commands[v].finish && r->commands[v].stun_cooldown) {
        /* 9B60 skips the life check and all three additions through 9B98. */
        h->scale_cost -= 8;
    } else if (second && !r->commands[v].finish) {
        h->scale_cost += 4 + (r->vitals[v].life_q8 < 0x3000);
    }
    if (r->vitals[v].danger) {
        /* 9DDC..9E20 commits the finish and both input locks before
         * 9ED0 installs the launch reaction. The observed single-hit
         * route through 9F08 saves two cycles to the next draw. */
        h->scale_cost -= 2;
    }
    h->finish = !!r->commands[v].finish;
    for (unsigned i = 2; i < 32; ++i) {
        if (g->effects.actors[i].type) {
            h->occupied |= 1u << (i - 2);
        }
    }
}

static void castle_record_impact(void *ctx, const KiImpactWork *e) {
    KiCastleClock *profile = ctx;
    const KiGame *g = profile->game;
    const uint8_t *visual = e->visual;
    if (e->blocked) {
        KiClockImpact *h = &profile->work.contact.impact;
        /* 095CC and 09834 both branch on the existing reaction timer.
         * Qualify only the first protected melee contact during finish. */
        if (!h->finish || e->fall || h->previous || h->retain || e->projectile || e->high ||
            e->absorbed || e->exhausted || e->hit_count != 1 || e->reaction != 255 ||
            e->knockdown || e->previous_life || e->damage || !g->combat.reaction_ticks[e->victim] ||
            g->combat.commands[e->victim].absorb_enabled || visual[2] || visual[8] ||
            visual[18] != 20 || visual[27] || e->physical->facing >= 0 ||
            !(g->combat.input.held[e->attacker] & 256) ||
            (g->combat.players[e->attacker].flags & 48) == 48 ||
            g->simulation.fighters[e->victim].velocity_y_q8 >= 0xf01 ||
            g->simulation.fighters[e->victim].character != KI_CHARACTER_COMBO ||
            e->physical->character != KI_CHARACTER_SABREWULF ||
            ki_simulation_world_axes(&g->simulation)) {
            profile->failed = true;
            return;
        }
        h->protected_hit = true;
        h->hits = e->hit_count;
        h->attacker = visual[18];
        h->attacker_character = e->physical->character;
        return;
    }
    if (e->high || e->absorbed || e->exhausted) {
        profile->failed = true;
        return;
    }
    if (!e->hit_count || e->hit_count > 7 || !visual[27]) {
        profile->failed = true;
        return;
    }
    if (visual[25] >= 128 || visual[26] >= 240) {
        profile->failed = true;
        return;
    }
    if (g->simulation.fighters[e->victim].velocity_y_q8 >= 0xf01) {
        profile->failed = true;
        return;
    }
    KiClockImpact *h = &profile->work.contact.impact;
    h->projectile = e->projectile;
    h->fall = !!(visual[23] & 128);
    while (h->skip < 64 && !castle_script_byte(profile, castle_word(e->descriptor) + 4 * h->skip)) {
        ++h->skip;
    }
    if (h->skip >= 64) {
        profile->failed = true;
        return;
    }
    h->clear = !!e->descriptor[7];
    h->underflow = e->damage > e->previous_life;
    h->hits = e->hit_count;
    h->knockdown = e->knockdown;
    h->stunned = !g->combat.danger_lock && g->combat.commands[e->victim].stun >= 101;
    h->launch = e->reaction == 18;
    if (g->combat.danger_lock && (!h->launch || !h->knockdown || h->hits != 1 || h->projectile)) {
        profile->failed = true;
        return;
    }
    h->negative = e->physical->facing < 0;
    h->forward = !!(g->combat.input.held[e->attacker] & (e->physical->facing > 0 ? 512 : 256));
    h->recoil = h->forward && e->response[14]
                    ? (g->simulation.fighters[e->victim].boundary_hold ? 3 : 14)
                    : 0;
    h->lift = !!e->response[16];
    /* A2E4 uses the replacement response after a knockdown. Without
     * a status effect the projectile skips A2F0..A378 entirely. */
    h->projectile_status = e->response[29] != 0;
    h->flash = !!visual[25];
    h->hold_count = h->previous && (int8_t)visual[12] < 0;
    h->velocity = e->response[6];
    if (ki_simulation_world_axes(&g->simulation)) {
        h->axis = 4;
        if ((int8_t)e->response[6] >= 4) {
            /* Only the combined strong rooftop launch and status effect
             * has been timed through A380. Reject other combinations. */
            if (h->turning || !(e->response[29] >> 4) || !h->launch) {
                profile->failed = true;
                return;
            }
            h->axis += 113;
        }
    }
    h->spread = !!e->response[11];
    h->shake = !!(visual[24] >> 5);
    h->victim_character = g->simulation.fighters[e->victim].character;
    h->attacker_character = g->simulation.fighters[e->attacker].character;
    h->victim = visual[8];
    h->attacker = visual[18];
    h->bonus = !!(g->combat.commands[e->attacker].selection_ff & 15);
}

static inline KiCombatWorkHooks ki_castle_combat_hooks(KiCastleClock *profile) {
    return (KiCombatWorkHooks){.context = profile,
                               .actor_draw = castle_record_draw,
                               .before = castle_record_before,
                               .entry = castle_record_entry,
                               .controls = castle_record_controls,
                               .command = castle_record_command,
                               .action = castle_record_action,
                               .landing = castle_record_land,
                               .script = castle_record_script,
                               .opcode = castle_record_opcode,
                               .idle = castle_record_idle,
                               .tail = castle_record_tail,
                               .trail = castle_record_trail,
                               .world = castle_record_world,
                               .attack = castle_record_attack,
                               .polygons = castle_record_polygons,
                               .before_hit = castle_record_before_hit,
                               .impact = castle_record_impact};
}
