/* The effect actor pool (arcade actor slots 2..31: projectiles, blood,
 * sparks and other hit effects) and the 200 small particles, with their
 * scripts, physics, projection and the checked blood emitter routines. */

#pragma once
#include "core/simulation/simulation.h"
#include "core/audio/sound.h"
#include "core/ai/cpu_ai.h"

enum { KI_EFFECT_LARGE_FLASH_SCRIPT = 34 };

/* Original actor slots 2..30; slot 31 is the overflow destination. */
typedef struct {
    int32_t x, y, z, vy, gravity, sx, sy, scale;
    int16_t dx, dz, speed, impulse;
    /* Type-specific palette; projectile types 18/19 store the body palette + 1
     * (0 = the owner's default). */
    int timer;
    unsigned pc, group, frame, type, script, victim, palette, count;
    uint8_t spread_speed, spread_y;

    union {
        uint8_t angle_min;  /* Blood emitter. */
        uint8_t glow_phase; /* Fighter pose copies carry actor +97. */
        uint8_t flame_fade; /* Type 18 kind 11: actor +97. Shares the saved byte. */
    };

    uint8_t angle_max;
    int8_t offset_x;
    uint8_t offset_y;
    int facing;
    /* Projectile fields. owner can change when the projectile is reflected;
     * character stays the one whose script and hit-response bank made it. */
    uint8_t owner, character, flags, glow, kind, style, variant, color;
    uint8_t steering; /* Projectile +60: the owner's Up/Down steers gravity. */
    uint8_t attack_class, combo_class, attack_slot, eligibility;
    int32_t shadow_height;
    uint16_t stretch_x, stretch_y;
    /* Sabrewulf bats, kinds 20/21/22: saved plane, orbit, launch and return. */
    int32_t saved_x, saved_z;
    uint16_t orbit_radius, orbit_radius_now, orbit_phase, orbit_height, launch_limit;
    int16_t orbit_delta, return_speed;
    uint8_t select_height, select_ticks, flight_ticks, return_ticks, render_flags;
    uint32_t body_clip; /* Type 30 +C8/CA: opposite halves of the copied pose. */
    /* Raw arcade fields, used only by the checked blood routines; the ordinary
     * effect code does not fill them. decay (+86) is the high half of the
     * packed word at +84; word_5c covers bytes +5C..5F. */
    uint16_t decay;   /* arcade +0x86 */
    uint32_t word_5c; /* meaning unknown */
    /* The packed current rate, +40/42. Zero means zero, not a default rate.
     * Checked blood birth sets 0x01000100 at 043A8; nothing else sets it. */
    uint32_t rate; /* arcade +0x40 */
} KiEffect;

typedef struct {
    uint8_t ticks, phase, height, color;
} KiHitStatus;

/* 8808a620..8808bc00: 0x15e0 / 28 = 200 independent small particles. */
#define KI_PARTICLES 200

typedef struct {
    uint8_t type, life, phase, color;
    int32_t x, y, z;
    int16_t vx, vy, vz, gravity;
    uint8_t resource_owner, resource_index, resource_angle, resource_radius;
    int32_t resource_target_y; /* Type3 overlaps the ordinary velocity fields. */
} KiParticle;

typedef unsigned (*KiParticleRandom)(void *);

typedef struct {
    KiParticle particles[KI_PARTICLES];
    KiHitStatus status[2];
    KiEffect actors[32];
    uint8_t order[32];
    uint32_t rng, random_clock;
    int32_t previous_fighter_x[2];
    unsigned active, peak, errors;
} KiEffectsState;

/* bank is the effect data, loaded beforehand and never changed. Ticks do no
 * I/O. */
void ki_effects_reset(KiEffectsState *);

/* 1A20..1AA0. Keep the previous overlap order while the scales
 * are close. The first fighter in the table is drawn last. Only
 * exchange the two fighter slots, leaving all effects in place. */
static inline void ki_effects_rooftop_order(KiEffectsState *effects, unsigned a, unsigned b) {
    unsigned gap = a < b ? b - a : a - b;
    if (gap < ((a + b) >> 5)) {
        return;
    }
    for (unsigned i = 0; i < 32; i++) {
        if (effects->order[i] >= 2) {
            continue;
        }
        if (effects->order[i] != (a < b)) {
            for (unsigned j = i + 1; j < 32; j++) {
                if (effects->order[j] < 2) {
                    effects->order[i] ^= 1;
                    effects->order[j] ^= 1;
                    return;
                }
            }
        }
        return;
    }
}
void ki_effects_begin_tick(KiEffectsState *, const KiSimulation *);
void ki_effects_order(KiEffectsState *, unsigned, unsigned);
void ki_effects_spawn(KiEffectsState *, const uint8_t *bank, const KiSimulation *, unsigned,
                      unsigned, unsigned chain, const uint8_t[32], bool blocked);
void ki_effects_tick(KiEffectsState *, const uint8_t *bank, KiSimulation *);
void ki_effects_project(KiEffectsState *, const KiSimulation *);

unsigned ki_effects_allocate(KiEffectsState *);
void ki_effects_bat_clash(KiEffectsState *, const uint8_t *bank, unsigned actor);

typedef enum {
    KI_EFFECT_EMITTER_CANCELLED,
    KI_EFFECT_EMITTER_STOPPED_EMISSION,
    KI_EFFECT_EMITTER_MISSING_RANDOM,
    KI_EFFECT_EMITTER_MISSING_VICTIM,
    KI_EFFECT_EMITTER_BAD_CONTEXT
} KiEffectEmitterStatus;

typedef struct {
    KiEffectEmitterStatus status;
    uint32_t source_address, random_caller;
    unsigned draws_completed;
    uint32_t random_words[3];
    uint32_t vertical_spread_t4, speed_spread_t5, angle_t1, victim_slot;
} KiEffectEmitterResult;

/* The start of the blood emitter, 0x8800420c..04298. Three draws from the
 * shared RNG come before the victim read. If the victim is Spinal (arcade
 * ID 3) the effect is cleared; any other victim stops before allocation and
 * the 0xDC20 read. A failed draw keeps the earlier draws and stores nothing.
 * Only the pointers, slot and type are checked before the draws; a victim
 * field the game cannot represent stops where it is read. The RNG callback
 * may change only the RNG. The values in the result are for diagnostics.
 * Restore the pool and the RNG before retrying. The rest of emission is in
 * ki_effects_emitter_birth_checked. Not yet called by the game. */
KiEffectEmitterResult ki_effects_emitter_checked(KiEffectsState *, const KiSimulation *, unsigned,
                                                 KiCpuAiRandomChecked, void *);

typedef struct {
    uint32_t x;    /* arcade +0x04 */
    uint32_t z;    /* arcade +0x08 */
    uint32_t y;    /* arcade +0x0C */
    int8_t facing; /* arcade +0x24 */
} KiEffectEmitterVictimRaw;

typedef struct {
    uint32_t world_axis_x; /* arcade 0x7B4C */
    uint32_t world_axis_z; /* arcade 0x7B50 */
    KiEffectEmitterVictimRaw victim[2];
    bool (*read_retained_scale)(void *, unsigned, uint32_t *); /* arcade +0x70 */
    bool (*read_dc20)(void *, uint8_t *);                      /* meaning unknown */
    void *context;
} KiEffectEmitterBorrow;

typedef enum {
    KI_EFFECT_BIRTH_BORN,
    KI_EFFECT_BIRTH_CANCELLED,
    KI_EFFECT_BIRTH_PREFIX_STOPPED,
    KI_EFFECT_BIRTH_MISSING_RETAINED70,
    KI_EFFECT_BIRTH_MISSING_DC20,
    KI_EFFECT_BIRTH_UNREPRESENTABLE_BYTE,
    KI_EFFECT_BIRTH_UNSUPPORTED_INITIALIZER,
    KI_EFFECT_BIRTH_BAD_CONTEXT
} KiEffectEmitterBirthStatus;

typedef struct {
    KiEffectEmitterResult prefix;
    KiEffectEmitterBirthStatus status;
    uint32_t source_address, read_address;
    unsigned child_slot;
    bool child_allocated, parent_cleared;
} KiEffectEmitterBirthResult;

/* One blood birth, 0x8800420c..021c8. Nothing else runs: no scheduling,
 * script or projection. The world position, axes and facing come raw from
 * borrow and do not change. +70 and 0xDC20 are read only at 0x8800438c and
 * 0x880043bc; an alias skips the 0xDC20 read and the count.
 * Only the eleven known blood initializers get the derived +34 group and
 * fixed rates; other type 17 actors do not. A failure can keep earlier draws
 * and part of the child's writes; restore the pool, the game and the RNG
 * before retrying. Readers must not change anything; the RNG callback may
 * change only the RNG. child_slot is valid only when child_allocated is set.
 * The rest of the blood actor's life is in ki_effects_blood_checked. Not yet
 * called by the game. */
KiEffectEmitterBirthResult ki_effects_emitter_birth_checked(KiEffectsState *, const uint8_t *,
                                                            const KiSimulation *, unsigned,
                                                            KiCpuAiRandomChecked, void *,
                                                            const KiEffectEmitterBorrow *);

typedef struct {
    uint32_t world_axis_x;                                  /* arcade 0x7B4C */
    uint32_t world_axis_z;                                  /* arcade 0x7B50 */
    bool (*read_body_palette)(void *, unsigned, uint8_t *); /* arcade +0x8C */
    bool (*read_dc21)(void *, uint8_t *);                   /* meaning unknown */
    bool (*read_dc20)(void *, uint8_t *);                   /* meaning unknown */
    bool (*read_chain)(void *, uint8_t *);                  /* arcade 0x7B7E */
    void *context;
} KiEffectEmitterConstructBorrow;

typedef enum {
    KI_EFFECT_CONSTRUCTED,
    KI_EFFECT_CONSTRUCT_MISSING_PALETTE,
    KI_EFFECT_CONSTRUCT_MISSING_DC21,
    KI_EFFECT_CONSTRUCT_MISSING_DC20,
    KI_EFFECT_CONSTRUCT_MISSING_CHAIN,
    KI_EFFECT_CONSTRUCT_UNSUPPORTED_DEFINITION,
    KI_EFFECT_CONSTRUCT_UNSUPPORTED_ANATOMY,
    KI_EFFECT_CONSTRUCT_UNBOUND_CHARACTER,
    KI_EFFECT_CONSTRUCT_UNREPRESENTABLE_BYTE,
    KI_EFFECT_CONSTRUCT_BAD_CONTEXT
} KiEffectEmitterConstructStatus;

typedef struct {
    KiEffectEmitterConstructStatus status;
    uint32_t source_address, read_address;
    unsigned child_slot;
    bool child_allocated;
} KiEffectEmitterConstructResult;

/* 0x8800a398..a528: build a blood emitter. The palette, 0xDC21, 0xDC20 and
 * chain reads come late; a failure there keeps the writes before it. No
 * RNG. Victim slots 0/1, all eleven characters and raw byte indices are read
 * from the effect data exactly as the arcade reads them. A record or anatomy
 * byte the data does not cover stops at that PC and address, after earlier
 * stores; a halfword read either fully succeeds or stops. Restore the pool
 * and borrowed values before retrying. Not yet called by the game. */
KiEffectEmitterConstructResult
ki_effects_emitter_construct_checked(KiEffectsState *, const uint8_t *, const KiSimulation *,
                                     unsigned, uint8_t, uint8_t,
                                     const KiEffectEmitterConstructBorrow *);

typedef struct {
    const KiEffectEmitterConstructBorrow *constructor;
    bool (*write_chain)(void *, uint8_t); /* arcade 0x7B7E */
    void *chain_context;
    bool (*read_script_byte)(void *, uint32_t, uint8_t *);
    void *script_context;
} KiEffectEmitterOpcode64Borrow;

typedef enum {
    KI_EFFECT_OPCODE64_COMPLETE,
    KI_EFFECT_OPCODE64_MISSING_CHAIN_STORE,
    KI_EFFECT_OPCODE64_MISSING_SCRIPT_BYTE,
    KI_EFFECT_OPCODE64_CONSTRUCTOR_STOPPED,
    KI_EFFECT_OPCODE64_BAD_CONTEXT
} KiEffectEmitterOpcode64Status;

typedef struct {
    KiEffectEmitterOpcode64Status status;
    KiEffectEmitterConstructResult constructor;
    uint32_t source_address, read_address, next_script, resume_source_address;
} KiEffectEmitterOpcode64Result;

/* Fighter script opcode 64 at 0x88007bb4, six bytes long: clears the shared
 * chain byte, reads the definition and anatomy, runs the checked
 * constructor, applies the count override, and returns the next script
 * address (A1+6, continuing at 0x880067a8). write_chain and the
 * constructor's read_chain must use the same 0x7B7E byte; a false write
 * leaves it unchanged. Readers change nothing. Byte 5 is not prefetched.
 * The child slot is valid only when the constructor allocated one. Restore
 * the pool, the chain byte and the script cursor before retrying. The
 * fighter's +20 is not written. Not yet called by the game. */
KiEffectEmitterOpcode64Result
ki_effects_emitter_opcode64_checked(KiEffectsState *, const uint8_t *, const KiSimulation *,
                                    unsigned, uint32_t, const KiEffectEmitterOpcode64Borrow *);

/* Values for the physical step of one type 17 (blood) actor; see
 * ki_effects_blood_phase_checked. Each reader returns the raw arcade value
 * when the step reaches it, and must not change the pool; a false write
 * leaves its value unchanged. read_actor_rate_low is the signed low
 * halfword of +40. Victim slots 0/1 are the actors at 0x8808BC00/BD00.
 * shadow_height holds the raw +98, which is not the world y. Facing is
 * stored as the arcade's 2/-2, so it needs converting before the game can
 * draw it. A live actor stops before the script at 0x88004574 and keeps its
 * old sx, sy and scale. No RNG. After a stop, restore the pool, draw order
 * and borrowed values before retrying. Not yet called by the game. */
typedef struct {
    bool (*read_fighter_scale)(void *, unsigned, uint32_t *);  /* arcade +0x70 */
    bool (*read_dc20)(void *, uint8_t *);                      /* meaning unknown */
    bool (*read_victim_x)(void *, unsigned, uint32_t *);       /* arcade +0x68 */
    bool (*read_actor_rate_low)(void *, unsigned, uint16_t *); /* arcade +0x40 */
    bool (*read_finishing_type)(void *, uint8_t *);            /* arcade 0x9F10 */
    bool (*read_stage)(void *, uint8_t *);                     /* arcade 0x6238 */
    bool (*read_boss_death_kind)(void *, uint8_t *);           /* arcade 0x9F2F */
    bool (*read_boss_death_player)(void *, uint8_t *);         /* arcade 0x9F2E */
    bool (*read_boss_death_ticks)(void *, uint16_t *);         /* arcade 0x9F2C */
    bool (*write_delta_x)(void *, uint32_t);                   /* arcade 0x7B20 */
    bool (*write_delta_z)(void *, uint32_t);                   /* arcade 0x7B24 */
    void *context;
} KiEffectBloodPhaseBorrow;

typedef enum {
    KI_EFFECT_BLOOD_DELETED,
    KI_EFFECT_BLOOD_STOPPED_VM,
    KI_EFFECT_BLOOD_MISSING_READ,
    KI_EFFECT_BLOOD_MISSING_SCRATCH_WRITE,
    KI_EFFECT_BLOOD_UNSUPPORTED_FLOOR,
    KI_EFFECT_BLOOD_UNSUPPORTED_VICTIM,
    KI_EFFECT_BLOOD_UNSUPPORTED_ORDER,
    KI_EFFECT_BLOOD_BAD_CONTEXT
} KiEffectBloodPhaseStatus;

typedef struct {
    KiEffectBloodPhaseStatus status;
    uint32_t source_address, access_address;
} KiEffectBloodPhaseResult;

KiEffectBloodPhaseResult ki_effects_blood_phase_checked(KiEffectsState *, unsigned,
                                                        const KiEffectBloodPhaseBorrow *);

/* Readers for the blood actor's script; see ki_effects_blood_checked. One
 * actor update runs the physical step once, then the script (frame opcodes
 * and opcodes 16, 11 and 20) and the tail at 0x8800457c. Program bytes come
 * from the effect data. read_actor_rate_high and the physical step's low
 * reader are the two halves of the same +40 word. read_ultra_mode reads the
 * raw halfword at 0x9F12, not the announcer's copy. Readers must not change
 * the pool. A missing reader stops when reached; a timer hold or a delete in
 * the physical step can skip every script read. Stores made before a stop
 * remain; restore the pool and borrowed values before retrying. No RNG,
 * projection, drawing or particles; facing stays the arcade's 2/-2. */
typedef struct {
    bool (*read_program_byte)(void *, uint32_t, uint8_t *);
    bool (*read_actor_rate_high)(void *, unsigned, uint16_t *); /* arcade +0x42 */
    bool (*read_ultra_mode)(void *, uint16_t *);                /* arcade 0x9F12 */
    void *context;
} KiEffectBloodVmBorrow;

typedef enum {
    KI_EFFECT_BLOOD_VM_UNRUN,
    KI_EFFECT_BLOOD_VM_RETURNED,
    KI_EFFECT_BLOOD_VM_TERMINAL,
    KI_EFFECT_BLOOD_VM_STOPPED
} KiEffectBloodVmStatus;

typedef enum {
    KI_EFFECT_BLOOD_VM_NO_STOP,
    KI_EFFECT_BLOOD_VM_MISSING_READ,
    KI_EFFECT_BLOOD_VM_UNSUPPORTED_RATE,
    KI_EFFECT_BLOOD_VM_UNSUPPORTED_OPCODE,
    KI_EFFECT_BLOOD_VM_UNSUPPORTED_ORDER,
    KI_EFFECT_BLOOD_VM_IDLE_BOUNDARY,
    KI_EFFECT_BLOOD_VM_SAFETY_LIMIT
} KiEffectBloodVmStop;

typedef struct {
    KiEffectBloodVmStatus status;
    KiEffectBloodVmStop stop;
    uint32_t source_address, access_address, local_a1, stored20;
} KiEffectBloodVmResult;

typedef enum {
    KI_EFFECT_BLOOD_CALL_RETURNED,
    KI_EFFECT_BLOOD_CALL_DELETED,
    KI_EFFECT_BLOOD_CALL_PHASE_STOPPED,
    KI_EFFECT_BLOOD_CALL_VM_STOPPED
} KiEffectBloodCallStatus;

typedef struct {
    KiEffectBloodCallStatus status;
    KiEffectBloodPhaseResult physical;
    KiEffectBloodVmResult vm;
} KiEffectBloodResult;

/* Runs one blood actor update. TERMINAL is reported after the actor has been
 * cleared; stored20 is a copy for diagnostics. A relative pc of 0 is the live
 * script at 0x8805e310, not a halt. Frame rates must be positive; zero or
 * negative stops at 0x880067c4 after the local A1 advances. The stop after
 * 128 dispatches is the port's safety limit, not an arcade rule. Not yet
 * called by the game. */
KiEffectBloodResult ki_effects_blood_checked(KiEffectsState *, unsigned,
                                             const KiEffectBloodPhaseBorrow *,
                                             const KiEffectBloodVmBorrow *);

void ki_effects_advance_actors(KiEffectsState *, const uint8_t *, KiSimulation *, void *,
                               void (*)(void *, KiSimulation *, unsigned), KiSoundSink, void *,
                               unsigned, KiCpuAiRandom, void *, bool project_now,
                               const KiActorWorkHooks *);
void ki_effects_tick_actors_random(KiEffectsState *, const uint8_t *, KiSimulation *, void *,
                                   void (*)(void *, KiSimulation *, unsigned), KiSoundSink, void *,
                                   unsigned, KiCpuAiRandom, void *);
void ki_effects_tick_actors_sound(KiEffectsState *, const uint8_t *, KiSimulation *, void *,
                                  void (*)(void *, KiSimulation *, unsigned), KiSoundSink, void *,
                                  unsigned);
void ki_effects_tick_actors(KiEffectsState *, const uint8_t *, KiSimulation *, void *,
                            void (*)(void *, KiSimulation *, unsigned));
void ki_effects_spawn_from(KiEffectsState *, const uint8_t *, const KiSimulation *, unsigned,
                           unsigned, unsigned, const uint8_t[32], bool, const KiFighter *);

void ki_effects_status_hit(KiEffectsState *, const uint8_t *, const KiSimulation *, unsigned,
                           const uint8_t[32], unsigned, const KiFighter *);
void ki_effects_status_tick(KiEffectsState *, const uint8_t *, const KiSimulation *, unsigned);

/* x/y are Q16 screen coordinates; the depth scale keeps the bits below the
 * shift. */
void ki_effects_project_point(const KiSimulation *, int32_t, int32_t, int32_t, int32_t[3]);
void ki_effects_particle_burst(KiEffectsState *, const uint8_t *, int32_t, int32_t, int32_t,
                               unsigned, unsigned, int, int, bool, KiParticleRandom, void *);
/* Glacius, 03ce8/0af3c: the ambient effect's life also sets the low byte of
 * +38. */
void ki_effects_glacius_tail(KiEffectsState *, KiSimulation *, unsigned, unsigned, KiParticleRandom,
                             void *);
/* 03c28/0ae3c: Cinder's type2 fire sparks, before status and pool physics. */
void ki_effects_cinder_embers(KiEffectsState *, const KiSimulation *, unsigned, unsigned,
                              KiParticleRandom, void *);
void ki_effects_cinder_bootstrap(KiEffectsState *, const KiSimulation *);
void ki_effects_projectile_impact(KiEffectsState *, const uint8_t *, const KiEffect *, bool,
                                  KiParticleRandom, void *);
/* a9f4/a844: whether two ordinary shots overlap, and the midpoint where they
 * burst. Bats (kind 22) recoil and filter by owner elsewhere. */
bool ki_effects_projectile_overlap(const uint8_t *, const KiEffect *, const KiEffect *,
                                   bool mirrored, int32_t[2]);
void ki_effects_resource_spawn(KiEffectsState *, const KiSimulation *, unsigned, unsigned);
void ki_effects_resource_tick(KiEffectsState *, const uint8_t *, const KiSimulation *,
                              const unsigned[2], const bool[2]);

/* 0ac70/0ad60: two one-particle destruction bursts per actor update. */
void ki_effects_boss_burst(KiEffectsState *, const uint8_t *, const KiSimulation *, unsigned,
                           unsigned, unsigned, KiParticleRandom, void *);
