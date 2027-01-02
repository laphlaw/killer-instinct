/* Fighter physics, the stage world and camera, and the per-tick actor loop.
 * Motion, world and data code are in the .inc files included here. */

#include "core/simulation/simulation.h"
#include "core/render/projection.h"
#include "core/simulation/stage_world.h"
#include "core/render/layered_ground.h"
#include "core/stages.h"
#include "core/inline.h"
#include <stdlib.h>
#include <assert.h>

static int32_t clamp(int32_t x, int32_t lo, int32_t hi) {
    return x < lo ? lo : x > hi ? hi : x;
}

static bool castle_or_chicago_rooftop(const KiSimulation *simulation) {
    return simulation->stage == KI1_STAGE_CASTLE_ROOFTOP ||
           simulation->stage == KI1_STAGE_CHICAGO_ROOFTOP;
}

/* Floor division gives MIPS SRA's result without relying on C's signed
 * shift. */
static int32_t floor_shift(int32_t x, unsigned bits) {
    int32_t divisor = 1 << bits;
    return x >= 0 ? x / divisor : -(((-x) + divisor - 1) / divisor);
}

/* Private sections retain one compilation unit and the recovered call order.
 * See docs/code-layout.md before moving a phase across actor callbacks. */
#include "core/simulation/layered_policy.h"
#include "core/simulation/world.inc"
#include "core/simulation/motion_data.inc"
#include "core/simulation/motion.inc"

static void finalize_actor(KiSimulation *, unsigned, unsigned, const KiActorWorkHooks *);

bool ki_simulation_tick_observed(KiSimulation *simulation, const KiInput inputs[2], void *context,
                                 KiActorTickHook before, KiActorAfterHook after,
                                 KiActorPhaseHook phase, KiActorGateHook gate, bool prepared_axis,
                                 const KiActorWorkHooks *work) {
    if (!simulation->defer_finalize) {
        simulation->prior_fighters[0] = simulation->fighters[0];
        simulation->prior_fighters[1] = simulation->fighters[1];
    }
    simulation->planar_world.clipped = 0;
    int32_t gap = simulation->fighters[1].x_q8 - simulation->fighters[0].x_q8;
    simulation->prior_gap = gap;
    /* 0x88000854 / 0x8801a1e8: close overlap retains both distance and axis. */
    if (!prepared_axis) {
        ki_simulation_axis(simulation);
    }

    if (simulation->freeze_actors) {
        if (!simulation->defer_finalize) {
            ki_simulation_finalize(simulation);
        }
        return true;
    }

    /* 0x880020e0: previous clamped midpoint defines the walking viewport.
     * 0x88005914: standing radii 30+36; prior distance drives soft repulsion.
     * The original pushes AFTER boundary clamping, so contact can put a
     * fighter slightly outside the nominal +/-128 range. */
    for (unsigned i = 0; i < 2; ++i) {
        if (before) {
            before(context, simulation, i);
        }
        if (gate && !gate(context, simulation, i)) {
            return false;
        }
        KiFighter *fighter = &simulation->fighters[i];
        int direction = inputs[i].direction < 0 ? -1 : inputs[i].direction > 0 ? 1 : 0;
        if (fighter->forced_control) {
            direction = fighter->forced_direction;
        }
        KiAnimation prior_animation = fighter->animation;
        bool prior_controls = fighter->motion_controls;
        /* 03294/032d4/032dc: floor is sampled before walking changes X;
         * actorA0 is a later rest-height world write, not this surface. */
        int32_t motion_ground = ki_simulation_ground(simulation, i);
        advance_vertical_motion(simulation, fighter, motion_ground);
        bool defer_jump_move = false;
        if (phase) {
            KiActorPhaseResult result = phase(context, simulation, i, motion_ground);
            if (result == KI_ACTOR_PHASE_STOP) {
                return false;
            }
            defer_jump_move = result == KI_ACTOR_PHASE_DEFER_JUMP_MOVE;
            assert(defer_jump_move || result == KI_ACTOR_PHASE_CONTINUE ||
                   result == KI_ACTOR_PHASE_HANDLED);
            if (result == KI_ACTOR_PHASE_HANDLED) {
                goto actor_done;
            }
        }
        finish_reaction_landing(fighter, i, motion_ground);
        if (!fighter->reaction_lock && fighter->animation == KI_ANIM_JUMP) {
            /* 034f0 uses actor2E bit1; height alone cannot land an active
             * air action whose script has temporarily cleared that bit. */
            if (!fighter->combat_lock) {
                motion_advance(fighter, i);
            }
            /* Air actions use their script clock. A leftover forward-jump
             * clock must not force a landing while the fighter is still high. */
        } else if (!fighter->reaction_lock && !fighter->combat_lock &&
                   fighter->animation == KI_ANIM_LANDING) {
            motion_advance(fighter, i);
        }
        /* An active landing VM owns its masks and recovery clock. The free
         * motion script must not advance alongside a longer blocked landing. */
        else if (!fighter->reaction_lock && fighter->animation == KI_ANIM_CROUCH &&
                 !fighter->combat_lock) {
            crouch_advance(fighter, i, inputs[i].down);
            ki_simulation_face_opponent(simulation, i);
        }
        if (fighter->animation == KI_ANIM_LANDING && prior_animation != KI_ANIM_LANDING) {
            ki_simulation_face_opponent(simulation, i);
        }
        bool can_start = !fighter->forced_control && !fighter->combat_lock &&
                         fighter->elevation_q8 == motion_ground && prior_controls;
        if (can_start && (fighter->action_mask & 64) && (inputs[i].up || inputs[i].pressed_up)) {
            start_jump(simulation, i, direction);
        } else if (can_start && fighter->character != KI_CHARACTER_EYEDOL &&
                   (fighter->action_mask & 128) && inputs[i].down &&
                   fighter->animation != KI_ANIM_CROUCH) {
            start_crouch(fighter);
        }
        fighter->airborne =
            fighter->elevation_q8 > motion_ground || fighter->animation == KI_ANIM_JUMP;
        /* 085d8/08754 sample the sinking floor from the updated Y. */
        fighter->shadow_height_q8 = fighter->ground_drop_q8 ? fighter->ground_drop_q8
                                                            : fighter->elevation_q8 - motion_ground;
        if ((fighter->character == 1 || fighter->character == 2) &&
            fighter->animation == KI_ANIM_LANDING && prior_animation != KI_ANIM_LANDING) {
            ki_simulation_shake(simulation, 2);
        }
        if (fighter->character == KI_CHARACTER_RIPTOR && fighter->animation == KI_ANIM_LANDING &&
            prior_animation != KI_ANIM_LANDING) {
            ki_simulation_shake(simulation, 5);
        }
        if (fighter->reaction_lock) {
            /* 020e0–02194 clips after impact movement and carries the whole
             * correction to a nearby opponent. Clipping here loses the
             * previous body-push overhang before that shared carry runs. */
            goto actor_done;
        }
        if (fighter->animation >= KI_ANIM_CROUCH) {
            /* 0x880039fc / 0x88003a4c: grounded input handling updates the
             * passive-push counter while freely crouched or starting a jump.
             * Active action flags2/4 bypass it at03904–03918; a retained
             * crouch animation does not make a charge a free crouch tick. */
            if (fighter->animation == KI_ANIM_JUMP && prior_animation != KI_ANIM_JUMP) {
                if (direction) {
                    fighter->push_notice = 0;
                } else if (fighter->push_notice) {
                    --fighter->push_notice;
                }
            }
            /* 039e8–03ae0 still advances +38 under crouch flag1; 03b84
             * skips selecting a walking pose, and crouch movement speed is0. */
            if (fighter->animation == KI_ANIM_CROUCH && !fighter->combat_lock) {
                ki_simulation_crouch_input(fighter, direction);
            }
            /* Active flag2 actions move after their VM writes velocity. */
            if (!defer_jump_move && fighter->animation == KI_ANIM_JUMP && !fighter->combat_lock &&
                fighter->character != KI_CHARACTER_CINDER) {
                ki_simulation_move(
                    simulation, i,
                    floor_shift(fighter->velocity_x_q8 *
                                    (fighter->motion_rate ? fighter->motion_rate : 208),
                                8));
            }
            /* Actor effects and impact movement use the unbounded position.
             * The common 020E0 clip runs in finalize_actor after both. */
            fighter->animation_tick =
                fighter->animation == prior_animation ? fighter->animation_tick + 1 : 0;
            goto actor_done;
        }
        /* 0390c/03918 active flags bypass phase38. Only entry06540
         * and ordinary no-direction03a00 clear it; ambient0b040 can own it. */
        if (fighter->combat_lock) {
            goto actor_done;
        }
        ki_simulation_resume_walk(simulation, i, direction, simulation->fighters[i].character);
    actor_done: {
        unsigned flags = after ? after(context, simulation, i) : (fighter->reaction_lock ? 16 : 0);
        finalize_actor(simulation, i, flags, work);
    }
    }
    if (!simulation->defer_finalize) {
        ki_simulation_finalize(simulation);
    }
    return true;
}

bool ki_simulation_tick_interleaved_phase(KiSimulation *s, const KiInput in[2], void *c,
                                          KiActorTickHook before, KiActorAfterHook after,
                                          KiActorPhaseHook phase, KiActorGateHook gate) {
    return ki_simulation_tick_observed(s, in, c, before, after, phase, gate, false, NULL);
}

bool ki_simulation_tick_interleaved_prepared_axis_phase(KiSimulation *s, const KiInput in[2],
                                                        void *c, KiActorTickHook before,
                                                        KiActorAfterHook after,
                                                        KiActorPhaseHook phase,
                                                        KiActorGateHook gate) {
    return ki_simulation_tick_observed(s, in, c, before, after, phase, gate, true, NULL);
}

void ki_simulation_tick_interleaved(KiSimulation *simulation, const KiInput inputs[2],
                                    void *context, KiActorTickHook before, KiActorAfterHook after) {
    (void)ki_simulation_tick_interleaved_phase(simulation, inputs, context, before, after, NULL,
                                               NULL);
}

void ki_simulation_tick_inputs(KiSimulation *simulation, const KiInput inputs[2]) {
    ki_simulation_tick_interleaved(simulation, inputs, NULL, NULL, NULL);
}

void ki_simulation_round_retreat(KiSimulation *simulation, unsigned p) {
    KiFighter *fighter = &simulation->fighters[p];
    if (abs(simulation->fighters[1].x_q8 - simulation->fighters[0].x_q8) > 192 * 256) {
        return;
    }
    /* 03A4C clears the passive push counter on the first forced
     * backward step, including the tick an active move releases. */
    fighter->push_notice = 0;
    int32_t retreat = fighter->x_q8 - fighter->facing * KI_BACKWARD_Q8;
    if (simulation->planar_world.unlimited_separation || simulation->planar_world.pair_limit_q8) {
        fighter->x_q8 =
            clamp(retreat, simulation->planar_world.lower_x, simulation->planar_world.upper_x);
    } else {
        fighter->x_q8 =
            (simulation->stage == KI1_STAGE_CANYON || simulation->stage == KI1_STAGE_COLISEUM ||
             (simulation->stage == KI1_STAGE_CASTLE_ROOFTOP ||
              simulation->stage == KI1_STAGE_CHICAGO_ROOFTOP ||
              simulation->stage == KI1_STAGE_DESERT_ROOFTOP ||
              simulation->stage == KI1_STAGE_SKY_PLATFORM))
                ? retreat
                : clamp(retreat, simulation->target_x_q8 - 128 * 256,
                        simulation->target_x_q8 + 128 * 256);
    }
    fighter->animation = KI_ANIM_BACKWARD;
    fighter->animation_tick = 0;
    fighter->walk_phase_q8 =
        ((fighter->character == 6 || fighter->character == 8 || fighter->character == 9) ? 48 * 256
         : fighter->character == 5                                                       ? 39 * 256
                                   : (fighter->character ? 15 : 16) * 3 * 256) -
        260;
    fighter->walk_frame =
        fighter->character == 10  ? ((fighter->walk_phase_q8 >> 8) / 3) + 2
        : fighter->character == 9 ? walk_spinal[fighter->walk_phase_q8 >> 8]
        : fighter->character == 8 ? walk_riptor[fighter->walk_phase_q8 >> 8]
        : fighter->character == 5 ? walk_thunder[fighter->walk_phase_q8 >> 8]
        : (fighter->character == 3 || fighter->character == 7)
            ? ((fighter->walk_phase_q8 >> 8) / 3) % 15 + 2
            : (((fighter->walk_phase_q8 >> 8) / 3 + (fighter->character == 1 ? 1 : 0)) %
               ((fighter->character == 0 || fighter->character == 6) ? 16 : 15)) +
                  1;
}

void ki_simulation_impact_position(const KiSimulation *simulation, unsigned i, int32_t *x,
                                   int32_t *depth) {
    const KiFighter *fighter = &simulation->fighters[i];
    *x = fighter->x_q8;
    *depth = fighter->depth_q8;
    int speed = fighter->impact_impulse_q8 ? fighter->impact_impulse_q8 : fighter->impact_speed_q8;
    if (projected(simulation) && (fighter->impact_axis_x || fighter->impact_axis_z)) {
        /* 041B8 shifts before mirroring X, including clocked Desert impacts. */
        const int64_t advance_x = (int64_t)speed * fighter->impact_axis_x;
        *x += (castle_or_chicago_rooftop(simulation) || simulation->mirror_depth)
                  ? -(int32_t)((-advance_x) >> 8)
                  : (int32_t)(advance_x >> 8);
        const int64_t advance_z = (int64_t)speed * fighter->impact_axis_z;
        *depth +=
            simulation->mirror_depth ? -(int32_t)((-advance_z) >> 8) : (int32_t)(advance_z >> 8);
    } else {
        *x += speed * fighter->impact_direction;
    }
}

/* Original 020e0/021b8 finishes each actor before the next actor runs.
 * P1 must not observe opponent script writes from later in this same tick. */
static void finalize_actor(KiSimulation *simulation, unsigned i, unsigned flags,
                           const KiActorWorkHooks *work) {
    KiFighter *fighter = &simulation->fighters[i],
              *other = i ? &simulation->fighters[0] : &simulation->prior_fighters[1];
    if (fighter->impact_impulse_q8 || fighter->impact_speed_q8) {
        ki_simulation_impact_position(simulation, i, &fighter->x_q8, &fighter->depth_q8);
        fighter->impact_impulse_q8 = 0;
        fighter->impact_speed_q8 -= fighter->impact_decay_q8;
        if (fighter->impact_speed_q8 < 0) {
            fighter->impact_speed_q8 = 0;
        }
    }
    /* 020e0–02130 runs after every fighter handler, including the tick
     * recovery ends with residual impact speed. 02110 shifts the delta
     * from target-0xa000; its0x120 threshold is exactly target+0x8000. */
    if (work && work->movement) {
        work->movement(work->context, simulation, i, flags);
    }
    ki_simulation_world_tick(simulation, i, flags);
    /* 021ac..021bc stores the clipped point before the body separation at
     * 05914. The opponent copy taken at the start of the tick includes later
     * pushes and carries, so it cannot give the next corner segment. */
    if (projected(simulation)) {
        simulation->previous_world[i][0] = fighter->x_q8;
        simulation->previous_world[i][1] = fighter->depth_q8;
    }
    if (simulation->body_push_disabled) {
        return; /* 05928: world clipping still precedes this bypass. */
    }
    /* 05960..0597c: the opponent's boundary hold keeps separation live,
     * even when its height/protection would otherwise suppress the push. */
    if (fighter->recovery_protection && !other->boundary_hold && other->shadow_height_q8 == 0 &&
        !other->recovery_protection) {
        return;
    }
    static const unsigned stand_radius[KI_CHARACTER_COUNT] = {30, 36, 36, 25, 26, 29,
                                                              28, 30, 40, 29, 34},
                          crouch_radius[KI_CHARACTER_COUNT] = {27, 24, 33, 22, 23, 26,
                                                               25, 27, 37, 26, 31};
    int other_radius =
        other->crouching ? crouch_radius[other->character] : stand_radius[other->character];
    if (other->push_radius_override &&
        ki_push_radius_applies(fighter->screen_x_q16, other->screen_x_q16, other->facing)) {
        other_radius = other->push_radius_override < 0 ? -other->push_radius_override
                                                       : other->push_radius_override;
    }
    int32_t overlap = ((fighter->crouching ? crouch_radius[fighter->character]
                                           : stand_radius[fighter->character]) +
                       other_radius) *
                          256 -
                      simulation->separation_distance_q8;
    int dy = floor_shift(fighter->elevation_q8 - other->elevation_q8, 8);
    /* 059f0: the opponent's odd A5 bypasses vertical separation limits. */
    if (overlap < 0 ||
        (!(other->recovery_protection & 1) && (dy < -48 || dy >= (other->crouching ? 32 : 48)))) {
        overlap = 0;
    }
    int own_motion = floor_shift(fighter->velocity_x_q8 * fighter->facing, 8),
        other_motion = floor_shift(other->velocity_x_q8 * other->facing, 8);
    if (fighter->crouching && !other->crouching && other->shadow_height_q8 == 0 && !own_motion &&
        !other_motion) {
        overlap = 0;
    }
    /* 0x880059b8: a crouching actor beside a ground-height opponent
     * uses either actor's velocity high byte to select the standing push divisor, including jump
     * startup. */
    unsigned push_shift = (fighter->crouching ? 4 : 2) + (other->zero_life ? 1 : 0);
    /* 059c0 resets the divisor after the zero-life adjustment: moving
     * crouch beside a grounded opponent also discards that adjustment. */
    if (fighter->crouching && other->shadow_height_q8 == 0 && (own_motion || other_motion)) {
        push_shift = 2;
    }
    /* 0x88005adc: signed high byte of actor-relative velocity strengthens
     * separation at speeds6/9/12, with the original minimum divisor. */
    int speed = floor_shift(fighter->velocity_x_q8 * fighter->facing, 8);
    unsigned reduction = (speed >= 6) + (speed >= 9) + (speed >= 12);
    push_shift = push_shift > reduction ? push_shift - reduction : 0;
    int32_t push;
    if (projected(simulation)) {
        int32_t ax = simulation->axis_x, az = simulation->axis_z;
        if (!ax && !az) {
            ax = 256;
        }
        /* 05b34..05b88: multiply the signed overlap before the single
         * source shift, then mirror. Early overlap rounding loses bits. */
        int32_t amount = (i ? 1 : -1) * overlap;
        const int x_basis = simulation->planar_world.depth_enabled ? 1 : -1;
        const int z_basis = castle_or_chicago_rooftop(simulation) && !simulation->mirror_depth
                                ? 1
                                : x_basis;
        int32_t dx = (int32_t)((uint32_t)(x_basis * ax) * (uint32_t)amount) >> (8 + push_shift);
        int32_t dz = (int32_t)((uint32_t)(z_basis * az) * (uint32_t)amount) >> (8 + push_shift);
        /* KI2 09440..09480 adds in its unmirrored world plane. */
        fighter->x_q8 += x_basis * dx;
        fighter->depth_q8 += z_basis * dz;
        /* 05b90..05ba8: notice uses the larger actual component. */
        push = abs(dx) > abs(dz) ? dx : dz;
    } else {
        /* 05914 uses the retained pair axis. The fighters can cross inside
         * the 3000-unit cutoff without the push reversing with their order. */
        int32_t axis = arcade_flat_axis(simulation) && simulation->axis_x ? simulation->axis_x
                                                                          : simulation->prior_gap;
        int direction = axis < 0 ? -1 : 1;
        push = floor_shift((i == 0 ? -direction : direction) * overlap, push_shift);
        fighter->x_q8 += push;
    }
    if ((push <= -128 || push >= 128) && fighter->push_notice < 8) {
        fighter->push_notice += 2;
    }
    automatic_facing(simulation, i, other);
}

static bool retained_roof_axis(const KiSimulation *simulation) {
    const KiFighter *p1 = &simulation->prior_fighters[0];
    const KiFighter *p2 = &simulation->prior_fighters[1];
    const float dx = (float)p2->x_q8 - (float)p1->x_q8;
    const float dz = (float)p2->depth_q8 - (float)p1->depth_q8;
    /* 00854 publishes zero to 7b54 when 1a1e8 measures less than
     * the binary32 threshold at 35e2c (3000 world Q8 units). */
    return sqrtf(dx * dx + dz * dz) < 3000.0f;
}

void ki_simulation_finalize(KiSimulation *simulation) {
    ki_simulation_finalize_clocked(simulation, simulation->tick + 222);
}

void ki_simulation_finish_mesh(KiSimulation *simulation) {
    if (simulation->stage == KI1_STAGE_CANYON || simulation->stage == KI1_STAGE_COLISEUM) {
        int32_t x[2] = {simulation->fighters[0].x_q8, simulation->fighters[1].x_q8};
        int32_t air[2] = {simulation->fighters[0].shadow_height_q8,
                          simulation->fighters[1].shadow_height_q8};
        if (!planar_mesh_tick(simulation, x, air)) {
            ki_layered_mesh_tick_state(&simulation->stage_mesh,
                                       simulation->stage == KI1_STAGE_COLISEUM, x, air);
        }
        project_layered_simulation(simulation, simulation->stage_mesh.vertex,
                                   simulation->stage_points, 45);
    }
}

void ki_simulation_finalize_clocked(KiSimulation *simulation, unsigned frame_clock) {
    ki_simulation_finalize_opening(simulation, frame_clock, (KiProjectedOpening){0});
    ki_simulation_finish_mesh(simulation);
}

static void advance_shake(KiSimulation *simulation, unsigned frame_clock) {
    static const int8_t shakes[8][16] = {{2, -2, 0, 0},
                                         {3, -2, 1, -1, 0, 0},
                                         {3, -3, 2, -2, 1, -1, 1, -1, 0, 0},
                                         {6, -6, 5, -5, 4, -4, 3, -3, 2, -2, 1, -1, 0, 0},
                                         {1, 0, 0},
                                         {4, -4, 3, -3, 2, -2, 1, -1, 1, -1, 0, 0},
                                         {-1, 1, -1, 1, -1, 1, 0, 0},
                                         {-1, 1, -1, 0, 0}};
    const int8_t *shake = shakes[simulation->shake_id ? simulation->shake_id - 1 : 1];
    simulation->camera_y_q8 = 218112;
    simulation->stage_shake = 0;
    if (simulation->shake_active) {
        simulation->stage_shake = shake[simulation->shake_index];
        simulation->camera_y_q8 += shake[simulation->shake_index] * 256;
        if (!shake[simulation->shake_index] && !shake[simulation->shake_index + 1]) {
            simulation->shake_active = false;
        } else if (!(frame_clock & 3)) {
            /* 00D3C reads the low byte of 726C before the increment at 1530. */
            ++simulation->shake_index;
        }
    }
}

void ki_simulation_finish_camera(KiSimulation *simulation, unsigned frame_clock,
                                 KiProjectedOpening opening) {
    /* 16B10 samples shake after 08CBC can start it. */
    advance_shake(simulation, frame_clock);
    if (!opening.extra) {
        update_camera(simulation, false, opening);
    }
}

void ki_simulation_finalize_opening(KiSimulation *simulation, unsigned frame_clock,
                                    KiProjectedOpening opening) {
    ++simulation->tick;
    if (simulation->stage_turn_ticks) {
        --simulation->stage_turn_ticks;
    }
    if (simulation->stage_fall_ticks && simulation->stage_fall_ticks < UINT32_MAX) {
        ++simulation->stage_fall_ticks;
    }
    if (!opening.pass) {
        advance_shake(simulation, frame_clock);
    }
    const bool roof = opening.pass || castle_or_chicago_rooftop(simulation);
    const KiFighter *p1 = &simulation->fighters[0];
    const KiFighter *p2 = &simulation->fighters[1];
    const bool was_left = roof ? p1->screen_x_q16 < p2->screen_x_q16 : p1->screen_x < p2->screen_x;
    if (opening.pass) {
        if (!opening.extra) {
            tick_jitter(simulation, false);
            project_from_background_camera(simulation);
        }
    } else if (!opening.extra) {
        ki_simulation_camera_tick(simulation);
    }
    /* 01238–012a4: a zero-distance publication followed by a projected
     * crossover flips the retained axis before retrying the facing gate. */
    const bool is_left = roof ? p1->screen_x_q16 < p2->screen_x_q16 : p1->screen_x < p2->screen_x;
    if (!simulation->freeze_actors && was_left != is_left &&
        (!opening.pass || retained_roof_axis(simulation))) {
        if (roof ? retained_roof_axis(simulation)
                 : arcade_flat_axis(simulation) && abs(simulation->prior_gap) < 3000) {
            simulation->axis_x = -simulation->axis_x;
            simulation->axis_z = -simulation->axis_z;
        }
        for (unsigned i = 0; i < 2; ++i) {
            automatic_facing(simulation, i, &simulation->fighters[1 - i]);
        }
    }
}

void ki_simulation_tick(KiSimulation *simulation, int p1_direction, int p2_direction) {
    KiInput inputs[2] = {{.direction = p1_direction}, {.direction = p2_direction}};
    ki_simulation_tick_inputs(simulation, inputs);
}
