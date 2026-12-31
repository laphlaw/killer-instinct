/* Connects the arcade AI routines to the game's own state. Builds the actor
 * views, globals and readers from KiGame, runs the AI for one CPU slot on
 * a stage, and writes its decisions back to the fighters. Also a full game
 * tick driven by sampled pad input plus the recovered AI. */

#ifndef KI_CPU_AI_NATIVE_H
#define KI_CPU_AI_NATIVE_H

#include "core/game/game.h"
#include "cpu_ai_interrupt.h"
#include "cpu_ai_engine.h"

/* In a running game the simulation stores signed world motion. The
 * timed handler at 100D4 reads a facing-relative signed halfword. */
static inline uint16_t ki_cpu_ai_actor_velocity(const KiFighter *fighter) {
    return (uint16_t)((uint32_t)fighter->velocity_x_q8 * (uint32_t)fighter->facing);
}

/* Fresh Castle Interior or Lava Bridge CPU bout, after removal of preview projectiles. */
bool ki_cpu_ai_native_lava_setup(KiGame *);
bool ki_cpu_ai_native_castle_setup(KiGame *);

typedef struct {
    KiCombatRuntime *combat;
    const KiSimulation *simulation;
    KiCpuAiState *state;
    uint8_t *output14;
    const KiCpuAiEntryGlobals *entry_globals;
    const KiCpuAiInterruptGlobals *interrupt_globals;
    KiCpuAiRandom random;
    void *random_context;
    unsigned self_slot;
    KiCpuAiRandomChecked random_checked;
    /* Optional: the low byte of an actor's +0x34 for slot 0 or 1, read only
     * at Eyedol's check at EFC4, before the actors run. The game has no field
     * known to match it, so the caller supplies it. NULL or false stops the
     * call at EFC4. It is not part of the saved game; set it again after a
     * load. */
    KiCpuAiInterruptReadGroup34 read_group_34; /* meaning unknown */
    void *group_read_context;
} KiCpuAiNativeContext;

typedef struct {
    KiCpuAiEntryResult entry;
    bool interruption_ran;
    KiCpuAiInterruptResult interruption; /* Valid only when interruption_ran. */
} KiCpuAiNativeResult;

typedef struct {
    KiGame *game;
    /* Arcade values the caller supplies; they are not derived from the game. */
    uint8_t round_ticks;  /* arcade 0x6228 */
    uint8_t result_owner; /* arcade 0x8522 */
    KiCpuAiRandom random;
    void *random_context;
    unsigned self_slot;
    KiCpuAiRandomChecked random_checked;
    /* Optional: the low byte of an actor's +0x34 for slot 0 or 1, read only
     * at Eyedol's check at EFC4, before the actors run. The game has no field
     * known to match it, so the caller supplies it. NULL or false stops the
     * call at EFC4. It is not part of the saved game; set it again after a
     * load. */
    KiCpuAiInterruptReadGroup34 read_group_34; /* meaning unknown */
    void *group_read_context;
} KiCpuAiNativeGameContext;

typedef struct {
    KiCpuAiNativeGameContext boundary;
    uint8_t danger_lock;   /* arcade 0x8521 */
    uint8_t result_ticks;  /* arcade 0x8523 */
    uint32_t world_axis_x; /* arcade 0x7B4C */
    uint32_t world_axis_z; /* arcade 0x7B50 */
    KiCpuAiCycles *cycles; /* Optional cycle counting; never saved. */
} KiCpuAiNativeEngineContext;

typedef struct {
    KiCpuAiEngineResult engine; /* The engine's result, including any stop. */
    unsigned self_slot;
    uint8_t output14[14];     /* Copy of the output at 0x88087280. */
    uint8_t queued_action[2]; /* arcade +0xBF: copy of each fighter's queued action. */
} KiCpuAiNativeDecisionResult;

/* Runs entry and then the interruption checks for one slot, using combat's
 * fighters; the rest of the engine does not run. +0xD4, the hints and the
 * +0x20 script are combat's own fields, and +0x60 is read and written in
 * place. The actor view holds only the fields these two steps read, narrowed
 * to their arcade widths. Data comes from the compiled banks. Eyedol's +0x34
 * check stops at 0x8800efc4 unless read_group_34 succeeds; the threat
 * classifier stops at 0x8800f1f0. A missing global or draw stops where it
 * is reached. The caller runs slot 0 then slot 1 and keeps the distance up
 * to date; this does not sample pads or skip calls during hit freeze.
 * Tests use it; the game uses the engine calls below. */
KiCpuAiNativeResult ki_cpu_ai_native_begin(KiCpuAiNativeContext *context);

/* ki_cpu_ai_native_begin with its state, output and globals taken from
 * KiGame. Round ticks and result owner come from the context, not from the
 * game's round state. Entry sees only byte 0 of the collision/latch word;
 * bytes 1..3 are untouched. The CPU flags are left zero: both entry branches
 * on them end the same way. Difficulty values are copied at the start, so
 * the RNG callback must not change them. */
KiCpuAiNativeResult ki_cpu_ai_native_begin_game(KiCpuAiNativeGameContext *context);

/* A full engine call for one CPU slot on Boxing Gym (stage 0) or Mountain
 * Temple (stage 3, which also covers KI2 stages). Fighters must have valid
 * characters and facing +/-1. Round, mode, 0x8521, 0x8523 and the axes come
 * from the context; see ki_cpu_ai_native_engine_bind. 0x9F10/9F12 are read
 * from state.reserved[8..11], which the game's finisher and Ultra code do not
 * update.
 * After every return, including a stop, each fighter's +0xBF, +0x47, facing
 * and +0x74/78 are written back; +0xD8 stays with the engine. On stage 0 the
 * axis point is stored in the fighter's motion axis fields. +0x60, +0x20,
 * +0xD4 and the hints are read and written in place. Opcodes 2 and 3 can
 * read actor bytes +0x2C, +0x55, +0x5F, +0x95 and +0xBB; any other offset,
 * or a life or tick count too wide for its byte, stops the call.
 * One object context serves all steps. Pool slots report type, kind and
 * owner; positions are given only for Sabrewulf's kind 22 projectiles
 * (type 18), and other objects stop at 0x8800fed4. Eyedol's +0x34 check
 * needs read_group_34. Data comes from the compiled banks.
 * Inputs must not change during the call. The RNG callback may advance the
 * RNG and read Count but must not touch the game. The caller runs slot 0
 * then slot 1 at the arcade's point in the tick.
 * Actor +0x68 is the game's screen_x_q16 (ki_projection_q16). The arcade's
 * batch transform at 0x88019f44 can differ from it by up to two Q16 units;
 * this difference is known and not yet resolved. */
KiCpuAiEngineResult ki_cpu_ai_native_engine_game(KiCpuAiNativeEngineContext *context);

/* Timing input at the EBAC call boundary and the last RNG sample it produced.
 * Use the emulated CPU cycle counter and its saved Count-zero epoch. The low
 * cycle bit matters, even when two starting points give the same Count.
 * return_cycles is the caller PC boundary or zero for an unmeasured tail.
 * A missing tail does not invalidate already measured draws. */
typedef struct {
    uint64_t entry_cycles, count_epoch;
    uint64_t last_sample_cycles, return_cycles;
    uint32_t rng_state, draws, failure_pc;
} KiCpuAiClock;

/* Same Game binding as above. Uses the supplied clock and RNG word instead
 * of the context's random and cycle callbacks. No draw transcript is needed.
 * Unmodelled paths stop at the next draw with no guessed RNG value. Prior
 * draws and engine writes remain committed. Supply a new entry time per call. */
KiCpuAiEngineResult ki_cpu_ai_native_engine_clocked(const KiCpuAiNativeEngineContext *,
                                                    KiCpuAiClock *);

/* The same clock with the arcade stage and effect-pool bindings. Supply
 * logical bytes 0..7 from the current palette phase. Missing reads stop
 * at the actual consumer, including policy lookahead after a low cursor. */
KiCpuAiEngineResult ki_cpu_ai_native_engine_arcade_clocked(const KiCpuAiNativeEngineContext *ctx,
                                                           KiCpuAiClock *clock,
                                                           KiCpuAiVmReadByte reader, void *context);

/* The engine call on Castle Rooftop, a projected stage, over the whole signed
 * wrapping X/Z range. The arcade's X and axes are the game's X negated;
 * +0x74/78 are converted both ways. The byte at logical address 1 comes
 * from read_logical1; NULL or false stops there. Other bytes come from the
 * compiled banks. Pool objects report no positions. */
KiCpuAiEngineResult ki_cpu_ai_native_engine_castle_rooftop(KiCpuAiNativeEngineContext *,
                                                           KiCpuAiVmReadByte read_logical1,
                                                           void *read_context);
/* The same for Desert Rooftop. Actor +0x04 is the game's X negated and +0x08
 * its depth negated; axes are mirrored as on Castle Rooftop. Logical address
 * 1 and pool objects work as on Castle Rooftop. */
KiCpuAiEngineResult ki_cpu_ai_native_engine_desert_rooftop(KiCpuAiNativeEngineContext *,
                                                           KiCpuAiVmReadByte read_logical1,
                                                           void *read_context);
/* The same, with the policy step reading through policy_read. */
KiCpuAiEngineResult ki_cpu_ai_native_engine_desert_rooftop_with_policy_read(
    KiCpuAiNativeEngineContext *, KiCpuAiVmReadByte, void *, KiCpuAiPolicyReadByte, void *);

/* The engine call on Lava Bridge (stage 14), a flat stage. Actor +0x04 is the
 * game's X and +0x08 its depth plus 68608. Logical address 1 comes from the
 * reader, as on the rooftops. Eyedol's +0x34 check needs read_group_34. */
KiCpuAiEngineResult ki_cpu_ai_native_engine_lava_bridge(KiCpuAiNativeEngineContext *,
                                                        KiCpuAiVmReadByte, void *);
KiCpuAiEngineResult ki_cpu_ai_native_engine_lava_bridge_with_policy_read(
    KiCpuAiNativeEngineContext *, KiCpuAiVmReadByte, void *, KiCpuAiPolicyReadByte, void *);

/* The engine call used by the arcade AI mode, on the game's current stage and
 * the CPU slot in the context. Flat stages 0..4 and 10..15 and layered
 * stages 5 and 20 map X to +0x04 and depth plus 68608 (wrapping) to +0x08;
 * the rooftops 6, 7 and 8 use the mirrored mapping. Any other stage stops
 * at 0x88000854 (read of 0x6238) before any effect.
 * Logical addresses 0..7 come from reader on every stage, including 0 and 3;
 * a caller may supply the first doubleword that the palette copy's SD at
 * 0x88002020 stores to 0x88090000. There is no zero fallback. Higher
 * addresses come from the compiled banks, and the policy step reads through
 * policy_read.
 * Only this call gives the scan real positions for type 18 projectiles: x,
 * z, sx, facing and attack class from the game's effects. The arcade's type,
 * kind and owner checks still run; a read the game cannot answer stops the
 * call. Other calls report fewer projectile fields.
 * Otherwise it behaves like ki_cpu_ai_native_engine_game: same steps, same
 * write-back on every return. It does not compute axes or run actors. The
 * caller supplies valid characters and facing and the axes. */
KiCpuAiEngineResult ki_cpu_ai_native_engine_arcade(KiCpuAiNativeEngineContext *, KiCpuAiVmReadByte,
                                                   void *, KiCpuAiPolicyReadByte, void *);

/* Calls ki_cpu_ai_native_engine_game once, then copies the output and both
 * fighters' +0xBF after the write-back, for tests to compare. The copies are
 * not used by the game. +0xBF may be older than this call or written before
 * a stop; engine.event says how the call ended. The output keeps raw bits,
 * slots 4 bytes apart, and bytes 10/11 as they are. To replay a decision,
 * restore the game with ki_game_load and restore the RNG separately. */
KiCpuAiNativeDecisionResult ki_cpu_ai_native_decide_game(KiCpuAiNativeEngineContext *context);
uint32_t ki_cpu_ai_native_decision_controls(const KiCpuAiNativeDecisionResult *result,
                                            unsigned slot);
uint16_t ki_cpu_ai_native_decision_releases(const KiCpuAiNativeDecisionResult *result,
                                            unsigned slot);

/* Fills the engine call's arcade inputs from KiGame, as they stand before the
 * actors run (after the update at 0x88000854): 0x6228 is the low byte of
 * round_ticks, 0x8522 is finishing.result_owner (raw slot+8, gp^9), 0x8521
 * is danger_lock and 0x8523 is result_ticks. The axes 0x7B4C/7B50 are set
 * only when the arcade would store them: a non-projected stage, equal depths
 * and |dx| >= 3000 give exactly +/-256 and 0 (as floats, dz == 0). Otherwise
 * the arcade keeps an older value, so this returns false and writes nothing.
 * The game, slot and RNG fields are left alone. The game does not yet clear
 * result_owner where the arcade's warm reset clears 0x8522. */
bool ki_cpu_ai_native_engine_bind(const KiGame *game, KiCpuAiNativeEngineContext *context);

/* One game tick in arcade order: sample the pads, run the AI for each enabled
 * slot, then step the game on the resulting raw controls.
 * engine_template supplies the game, the +0x34 reader and the checked RNG; it
 * is copied, so the caller's fields are not changed. Before sampling,
 * ki_cpu_ai_native_engine_bind fills the arcade inputs and the axis routine
 * computes distance and axes; if the arcade would not store new axes (for
 * example the float distance rounds below 3000), the tick stops UNBOUND. Stage
 * 3 uses the same X/Z mapping as stage 0, applied to a copy, so the game's
 * stage stays 3. Then physical14 is copied to the output, the distance and
 * axes are stored, and the enabled slots run, 0 then 1. With no slots
 * enabled, human input passes through without binding or RNG.
 * The legacy random field is ignored; a NULL checked RNG stops only when a
 * draw is reached. Callbacks may change only their own RNG or clock (the
 * +0x34 reader changes nothing), and nothing may change the game between
 * slots. cycles, if given, is not opened, reset or closed here. physical14
 * may point at the game's own output. Controls and releases stay raw.
 * Finally the game steps once on the output. An invalid context fails before
 * sampling. ENGINE_STOPPED keeps the sampling, AI writes and draws made so
 * far but skips the game step; restore the game and the RNG before retrying. */
typedef enum {
    KI_CPU_AI_RAW_STEP_BAD_CONTEXT,
    KI_CPU_AI_RAW_STEP_UNBOUND,
    KI_CPU_AI_RAW_STEP_ENGINE_STOPPED,
    KI_CPU_AI_RAW_STEP_GAME_STOPPED,
    KI_CPU_AI_RAW_STEP_COMPLETE
} KiCpuAiNativeRawStepStatus;

typedef struct {
    KiCpuAiNativeRawStepStatus status;
    unsigned called_slots; /* Bit per slot whose engine[] entry is valid. */
    unsigned failed_slot;  /* 0/1 only for ENGINE_STOPPED; UINT_MAX otherwise. */
    uint32_t source_address, read_address;
    KiCpuAiEngineResult engine[2];
} KiCpuAiNativeRawStepResult;

KiCpuAiNativeRawStepResult
ki_cpu_ai_native_step_raw(const KiCpuAiNativeEngineContext *engine_template,
                          const uint8_t *effect_bank, uint32_t tick, const uint8_t physical14[14],
                          unsigned enabled_slots, const int choices[2],
                          KiParticleRandom particle_random, void *particle_context,
                          KiSoundSink sound, void *sound_context);

/* ki_cpu_ai_native_step_raw, with both fighters run by the recovered arcade
 * actor code (raw->slots must be 3) and the hint producers wired through ai.
 * The checked hint hooks must all be set, use the game's hint tables and the
 * same checked RNG as the engine; this is checked before the tick starts.
 * Sound callbacks are used when reached and must draw from that same RNG.
 * 0x8522 must not change during the tick. Actor geometry is prepared once and
 * shared by both actors. The caller's hooks are not changed; only results[]
 * is copied back. If an actor stops, the result is GAME_STOPPED with its
 * address and the actor results; failed_slot is set only for AI stops. If an
 * actor had already stopped or is frozen from an earlier tick, the tick is
 * refused before sampling. Restore the game and every RNG before retrying.
 * Same stages as ki_cpu_ai_native_step_raw (0 and 3). */
KiCpuAiNativeRawStepResult ki_cpu_ai_native_step_raw_actors(
    const KiCpuAiNativeEngineContext *, const uint8_t *bank, uint32_t tick,
    const uint8_t physical14[14], unsigned enabled_slots, const int choices[2], KiParticleRandom,
    void *, KiSoundSink, void *, const KiCombatAiHintHooks *, KiCombatRawActorHooks *);
#endif
