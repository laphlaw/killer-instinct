/* Fighter physics and the stage world: positions, motion, ground, camera and
 * projection for every stage, and the per-tick actor loop that combat hooks
 * into. */

#ifndef KI_SIMULATION_H
#define KI_SIMULATION_H

#include <stdint.h>
#include <stdbool.h>
#include "core/render/layered_projection.h"
#include "core/render/projected_motion.h"
#include "core/render/projected_fall.h"
#include "core/stages.h"
#include "planar_world.h"

typedef struct {
    int8_t direction;
    bool up, down;
    uint8_t attacks, pressed_attacks;
    bool pressed_up;
} KiInput;

enum {
    KI_CHARACTER_COMBO,
    KI_CHARACTER_FULGORE,
    KI_CHARACTER_SABREWULF,
    KI_CHARACTER_JAGO,
    KI_CHARACTER_ORCHID,
    KI_CHARACTER_THUNDER,
    KI_CHARACTER_GLACIUS,
    KI_CHARACTER_CINDER,
    KI_CHARACTER_RIPTOR,
    KI_CHARACTER_SPINAL,
    KI_CHARACTER_EYEDOL,
    KI_CHARACTER_COUNT,
    KI_REGULAR_CHARACTER_COUNT = KI_CHARACTER_EYEDOL
};

/* 03A44..03A5C advances +38 independently of the character speed table. */
static inline unsigned ki_fighter_walk_step_q8(unsigned rate) {
    return ((rate ? rate : 208) * 320) >> 8;
}

static inline int ki_fighter_walk_period_q8(unsigned character) {
    return (character == 6 || character == 8 || character == 9) ? 48 * 256
           : character == 5                                     ? 39 * 256
                            : (character == 0 ? 16 : 15) * 3 * 256;
}

/* 03438 uses the standing radius even during a crouching cancel. */
static inline unsigned ki_fighter_standing_radius(unsigned character) {
    static const unsigned radius[KI_CHARACTER_COUNT] = {30, 36, 36, 25, 26, 29, 28, 30, 40, 29, 34};
    return radius[character];
}

static inline unsigned ki_character_original(unsigned character) {
    const unsigned ids[] = {2, 6, 8, 1, 9, 4, 5, 7, 10, 3, 11};
    return character < KI_CHARACTER_COUNT ? ids[character] : 0;
}

static inline unsigned ki_character_native(unsigned original) {
    for (unsigned i = 0; i < KI_CHARACTER_COUNT; ++i) {
        if (ki_character_original(i) == original) {
            return i;
        }
    }
    return KI_CHARACTER_COUNT;
}

#define KI_ARCADE_HZ 58.981182643489
#define KI_GROUND_Y 214.95543f
#define KI_FORWARD_Q8 442
#define KI_BACKWARD_Q8 312

typedef enum {
    KI_ANIM_IDLE = 0,
    KI_ANIM_FORWARD = 1,
    KI_ANIM_BACKWARD = 2,
    KI_ANIM_CROUCH = 3,
    KI_ANIM_JUMP = 4,
    KI_ANIM_LANDING = 5
} KiAnimation;

typedef struct KiFighter {
    uint8_t character; /* Asset/profile index: Combo0, Fulgore1, Sabrewulf2, Jago3. */
    int32_t x_q8;
    int facing; /* +1 faces right, -1 faces left */
    KiAnimation animation;
    uint32_t animation_tick;            /* ticks since most recent locomotion transition */
    uint16_t walk_phase_q8;             /* original actor +0x38, preserved on direction reversal */
    uint16_t walk_frame;                /* original group 1 slot, 1-based */
    uint32_t push_notice;               /* original actor +0x3a: passive sliding animation */
    float screen_x, screen_y;           /* original actor anchor, not sprite top-left */
    int32_t screen_x_q16, screen_y_q16; /* Exact projected integers, including scene overrides. */
    uint32_t projection_scale, sprite_scale_x, sprite_scale_y; /* Q12; zero uses ordinary4096. */
    bool shadow_hidden;                                        /* Original actor95 bit2. */
    int32_t elevation_q8, shadow_height_q8, velocity_y_q8, velocity_x_q8;
    bool airborne, crouching, combat_lock, action_visual;
    uint16_t action_mask, command_mask; /* Original actor +0x50/+0x52. */
    unsigned action_group, action_frame, action_glow;
    unsigned motion_group, motion_frame, motion_glow;
    int32_t motion_timer_q8;
    unsigned motion_index, motion_variant;
    int32_t gravity, crouch_phase_q8;
    bool motion_controls;
    int32_t action_timer_q8;
    bool reaction_lock, reaction_landing;
    bool guard_interrupt; /* arcade +0x2E */
    bool zero_life, forced_control, frozen;
    int32_t forced_direction;
    int32_t push_radius_override, recovery_protection;
    int32_t impact_speed_q8, impact_decay_q8, impact_impulse_q8, impact_direction;
    int32_t ground_q8; /* Actor +A0, not the world +0C or the relative +98. */
    /* arcade +0xDE: recoil suppression after boundary clipping. */
    uint8_t boundary_hold;
    uint16_t motion_rate, script_rate; /* +40/42; zero means 208 for older callers. */
    int32_t ground_drop_q8;            /* 085d8: the floor sinking under CPU Eyedol. */
    uint8_t jitter_ticks;
    int8_t jitter_offset; /* +F8/01188: shake, updated each tick. */
    int32_t depth_q8, motion_axis_x, motion_axis_z, impact_axis_x,
        impact_axis_z; /* World Z relative to 68608, and +74/78/7C/80; mirrored on
                          projected stages. */
} KiFighter;

/* 5A80..5A98 compares the sign of the packed +68 difference to the
 * opponent's facing. An exact tie is on the nonnegative side. */
static inline bool ki_push_radius_applies(int32_t x, int32_t other_x, int facing) {
    return (((uint32_t)x - (uint32_t)other_x) >> 31) == (unsigned)(facing < 0);
}

typedef struct {
    KiPlanarWorld planar_world; /* Limits from imported content; zero for KI1. */
    KiFighter fighters[2];      /* By player, whatever the character. */
    int32_t camera_x_q8, target_x_q8;
    uint32_t tick;
    unsigned scroll;
    int32_t camera_y_q8;
    unsigned shake_index;
    bool shake_active;
    unsigned shake_id;
    bool defer_finalize, freeze_actors;
    uint8_t body_push_disabled; /* arcade 0xA578, shared; set by script opcode 78. */
    bool mirror_depth;          /* Transient during clocked rooftop actor movement. */
    KiFighter prior_fighters[2];
    int32_t prior_gap;
    unsigned stage; /* 0: Mountain Temple;5: Canyon;20: Coliseum;9: runtime6 variant9. */
    KiLayeredCameraRig stage_camera;
    unsigned stage_zoom_hold, stage_zoom_ticks;
    int32_t stage_shake;
    KiLayeredMesh stage_mesh;
    int32_t stage_points[45][3];
    int32_t separation_distance_q8; /* 0x880861f4; not updated below 3000 Q8 units */
    KiProjectedMotion projected_motion;
    KiLayeredCamera projected_actor_camera; /* 0111c actors/effects precede14138 background. */
    int32_t projected_actor_scale; /* Castle Rooftop 16af4: wrapped raw-scale mean before >>9. */
    int32_t axis_x, axis_z;        /* Normalized P1→P2, from 00854. */
    uint32_t stage_fall_ticks;
    uint8_t stage_fall_player, stage_fall_eligible, stage_turn_ticks, stage_fall_draw_ticks;
    KiProjectedFallScene stage_fall_scene;
    int32_t previous_world[2][2]; /* 88558: last world-clipped X/Z, before body separation. */
} KiSimulation;

/* Optional KI2 imports use their own limits in the same X/Z motion plane.
 * Numeric KI1 stage checks still distinguish their mirrored coordinate basis. */
static inline bool ki_simulation_world_axes(const KiSimulation *s) {
    return (s->stage >= KI1_STAGE_CASTLE_ROOFTOP && s->stage <= KI1_STAGE_SKY_PLATFORM) ||
           s->planar_world.depth_enabled;
}

/* Timing belongs to the caller. Call once per arcade tick, regardless of how
 * many rendered frames completed. Directions are independent world-space
 * D-pad inputs: -1 left, 0 neutral, +1 right. No AI or random input. */
void ki_simulation_reset(KiSimulation *s);
void ki_simulation_reset_fighter(KiFighter *fighter, unsigned player);
void ki_simulation_axis(KiSimulation *);
/* 00854/1a1e8 on stage 0 only: computes the distance (0x61F4) and axes
 * (0x7B4C/50) as the arcade does, and stores them only when the distance is
 * 3000 or more; below that all three keep their old values. 0x7B54 is not
 * computed. Each world coordinate is rounded to a float before subtracting,
 * with round-to-nearest-even; the caller's floating-point environment is
 * restored before storing. Returns false with nothing changed for a NULL
 * or other stage, an environment it cannot set, or a distance too large for
 * 32 bits. If restoring the environment itself fails it also returns false
 * and stores nothing, but the environment may be left changed. */
bool ki_simulation_axis_original_flat(KiSimulation *simulation);

/* The same leaf for callers that already selected the original flat basis.
 * A close pair keeps the supplied vector and clears published. */
typedef struct {
    int32_t separation_distance_q8, axis_x, axis_z;
    bool published;
} KiFlatAxis;

bool ki_flat_axis_measure(KiFlatAxis *, int32_t x0_q8, int32_t z0_q8, int32_t x1_q8, int32_t z1_q8);

/* The same, also reporting in *did_publish whether the three values were
 * stored (distance 3000 or more). Keeping the old values returns true with
 * *did_publish false; a failure returns false with *did_publish false. A
 * NULL did_publish fails before anything changes. */
bool ki_simulation_axis_original_flat_published(KiSimulation *, bool *did_publish);
void ki_simulation_move(KiSimulation *, unsigned, int32_t);
/* Stage 5 coordinates and camera, with both fighters ready to fight. The
 * arcade's entrance and intro are not modelled. */
void ki_simulation_coliseum_reset(KiSimulation *s);
void ki_simulation_canyon_reset(KiSimulation *s);
/* Projected stages use a mirrored basis: the arcade's world X is -X here and
 * Z is 68608 - Z; ground Y is the same. This keeps movement, attacks and
 * effects facing the right way with the camera looking the other way. The
 * fighters start ready to fight; the arcade's entrances are not modelled. */
void ki_simulation_castle_rooftop_reset(KiSimulation *s);
void ki_simulation_chicago_rooftop_reset(KiSimulation *s);
void ki_simulation_desert_rooftop_reset(KiSimulation *s);
void ki_simulation_sky_platform_reset(KiSimulation *s);
void ki_simulation_sky_platform_world_point(int32_t x, int32_t y, int32_t z, float out[3]);
/* Current floor at the actor's X. The rest height, +A0, is separate. */
int32_t ki_simulation_ground(const KiSimulation *, unsigned player);
int32_t ki_simulation_ground_at(const KiSimulation *, int32_t x, int32_t z, int32_t rest);
/* 04188 position after recoil, before stage clipping or decay. */
void ki_simulation_impact_position(const KiSimulation *, unsigned player, int32_t *x,
                                   int32_t *depth);
/* World and rest-ground step, before body separation; exposed for tests. */
void ki_simulation_world_tick(KiSimulation *, unsigned player, unsigned flags);
void ki_simulation_clip_viewport(KiSimulation *, unsigned player);
/* Shared fighter/effect world projection. Result x/y Q16, raw scale Q21. */
void ki_simulation_project_point(const KiSimulation *, int32_t x, int32_t y, int32_t z,
                                 int32_t out[3]);
/* Script opcodes 19/77: face the opponent, using projected anchors. */
void ki_simulation_face_opponent(KiSimulation *s, unsigned player);
unsigned ki_simulation_jump_impulse(KiSimulation *simulation, unsigned player, int direction);
void ki_simulation_tick(KiSimulation *s, int p1_direction, int p2_direction);
void ki_simulation_crouch_input(KiFighter *, int direction);
void ki_simulation_resume_walk(KiSimulation *, unsigned, int direction, unsigned speed_character);
void ki_simulation_round_retreat(KiSimulation *, unsigned);
void ki_simulation_finalize(KiSimulation *);
void ki_simulation_finish_mesh(KiSimulation *);
void ki_simulation_finish_camera(KiSimulation *, unsigned frame_clock, KiProjectedOpening);
void ki_simulation_finalize_opening(KiSimulation *, unsigned frame_clock, KiProjectedOpening);
void ki_simulation_finalize_clocked(KiSimulation *, unsigned frame_clock);
void ki_simulation_tick_inputs(KiSimulation *s, const KiInput inputs[2]);
typedef void (*KiActorTickHook)(void *, KiSimulation *, unsigned);
/* False stops immediately after before, before ground/physics/after/next actor. */
typedef bool (*KiActorGateHook)(void *, KiSimulation *, unsigned);
/* Returns the actor's action flags after its script has run. */
typedef unsigned (*KiActorAfterHook)(void *, KiSimulation *, unsigned);

typedef enum {
    KI_ACTOR_PHASE_CONTINUE,
    KI_ACTOR_PHASE_DEFER_JUMP_MOVE, /* The after hook consumes the jump velocity. */
    KI_ACTOR_PHASE_HANDLED,
    KI_ACTOR_PHASE_STOP
} KiActorPhaseResult;

/* Runs after vertical motion, before landing, free pose and new controls.
 * HANDLED skips the rest of the game's own actor code and goes on to after
 * and finalize; STOP keeps what was done and returns before after,
 * finalize, the next actor and the shared finalization. ground is the floor
 * sampled at 03294, not a later rest height. */
typedef KiActorPhaseResult (*KiActorPhaseHook)(void *, KiSimulation *, unsigned, int32_t ground);

/* Read-only observations for the arcade actor clock. The caller owns
 * the context for one tick. No pointer is kept in the simulation. */
typedef struct {
    void *context;
    void (*movement)(void *, const KiSimulation *, unsigned player, unsigned flags);
    /* prior_x is valid only through slot. Spread emitters report the third
     * random byte immediately before allocation, other slots pass zero. */
    void (*effect)(void *, const KiSimulation *, unsigned slot, const uint8_t *bank,
                   const int32_t *prior_x, unsigned spread);
} KiActorWorkHooks;

bool ki_simulation_tick_observed(KiSimulation *, const KiInput[2], void *, KiActorTickHook,
                                 KiActorAfterHook, KiActorPhaseHook, KiActorGateHook,
                                 bool prepared_axis, const KiActorWorkHooks *);

/* The same, when the caller has already stored the distance and both axes:
 * skips the refresh at the start and never recomputes them between actors.
 * Hooks, physics, STOP and finalization are as in the next function. */
bool ki_simulation_tick_interleaved_prepared_axis_phase(KiSimulation *, const KiInput[2], void *,
                                                        KiActorTickHook before,
                                                        KiActorAfterHook after,
                                                        KiActorPhaseHook phase,
                                                        KiActorGateHook gate);
bool ki_simulation_tick_interleaved_phase(KiSimulation *, const KiInput[2], void *,
                                          KiActorTickHook before, KiActorAfterHook after,
                                          KiActorPhaseHook phase, KiActorGateHook gate);
void ki_simulation_tick_interleaved(KiSimulation *, const KiInput[2], void *,
                                    KiActorTickHook before, KiActorAfterHook after);

/* Exposed for tests that replay arcade RAM, and for drawing. */
void ki_simulation_camera_tick(KiSimulation *s);
/* Reframe on the current fighters immediately, without advancing the scene. */
void ki_simulation_snap_camera(KiSimulation *s);
void ki_simulation_project(KiSimulation *s);
void ki_simulation_shake_clocked(KiSimulation *, unsigned id, unsigned frame_clock);
void ki_simulation_shake_now(KiSimulation *, unsigned);
void ki_simulation_shake(KiSimulation *s, unsigned id);
/* Ends an action: resumes the crouch step or starts a new idle script. */
void ki_simulation_finish_action(KiFighter *f, unsigned player, bool crouch, bool down);

#endif
