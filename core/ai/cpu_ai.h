/* Shared pieces of the arcade CPU opponent: the game-wide random number
 * generator, the adaptive hint tables, and the hint producers that combat
 * calls when a fighter starts an attack the CPU may learn to answer. The
 * rest of the AI (entry, policy, selector, VM) builds on these types. */

#ifndef KI_CPU_AI_H
#define KI_CPU_AI_H

#include <stdbool.h>
#include <stdint.h>

/* 0x88005bdc..5c04: one step of the game-wide RNG word at 0x88087268.
 * actual_count is the CPU Count register the arcade reads with MFC0 at
 * 0x88005bf0, not a frame number. The result depends on when the arcade
 * draws, so callers must supply that Count; this function keeps no state. */
uint32_t ki_cpu_ai_random_mix(uint32_t shared_state, uint32_t actual_count);

/* Advance the shared RNG word once and return the new value. Every arcade
 * consumer draws from this one word; there is no per-player stream. */
uint32_t ki_cpu_ai_random_advance(uint32_t *shared_state, uint32_t actual_count);

/* Hint tables at 0x8808a588 (chance) and 0x8808a5c8 (delay), indexed by
 * attack category. Both players share them; they are not per character. */
typedef struct {
    uint8_t chance[64], delay[64];
} KiCpuAiHints;

typedef struct {
    uint8_t category; /* arcade +0xD6 */
    uint8_t delay;    /* arcade +0xD7 */
    uint8_t cooldown; /* arcade +0xD8 */
} KiCpuAiHint;

/* The actor bytes the hint producers read and write. The caller copies them
 * from combat's fighters and writes changed fields back afterward. */
typedef struct {
    KiCpuAiHint hint;
    uint8_t character;     /* Original arcade ID, not the native character enum. */
    uint8_t flags;         /* arcade +0x2C */
    uint8_t danger;        /* arcade +0xE4 */
    uint8_t finish;        /* arcade +0x91 */
    uint8_t reaction;      /* arcade +0xDF */
    uint8_t stun_cooldown; /* arcade +0xDD */
} KiCpuAiHintActor;

/* Draws once from the shared game RNG at the point the arcade draws. Tests may
 * replay recorded values. A separate PRNG would change the CPU's choices. */
typedef uint32_t (*KiCpuAiRandom)(void *context);

/* A draw that can fail, for example when the Count for this draw is unknown.
 * On false the RNG word must be unchanged and no value is returned. Earlier
 * successful draws stay committed. Never return a guessed value. */
typedef bool (*KiCpuAiRandomChecked)(void *context, uint32_t *value);

/* Uses checked when given, otherwise legacy. A failed checked draw does not
 * fall back to legacy. Writes value only on success; zero is a valid draw.
 * Inline so single-routine modules can use it without linking cpu_ai.c. */
static inline bool ki_cpu_ai_random_request(KiCpuAiRandom legacy, KiCpuAiRandomChecked checked,
                                            void *context, uint32_t *value) {
    uint32_t sample;
    if (checked) {
        if (!checked(context, &sample)) {
            return false;
        }
    } else {
        if (!legacy) {
            return false;
        }
        sample = legacy(context);
    }
    *value = sample;
    return true;
}

typedef struct {
    bool replace;
    uint8_t category;
} KiCpuAiHintDecision;

/* Result of the checked hint producers: an arcade guard skipped the attempt,
 * the attempt ran (and may or may not have published), or the draw failed.
 * A failed draw writes no hint, table or reaction field. */
typedef enum {
    KI_CPU_AI_HINT_COMPLETE,
    KI_CPU_AI_HINT_GUARDED,
    KI_CPU_AI_HINT_UNSUPPORTED_RANDOM
} KiCpuAiHintStatus;

typedef struct {
    KiCpuAiHintStatus status;
    bool published;
    uint32_t source_address; /* Arcade address of the failed draw, otherwise 0. */
} KiCpuAiHintResult;

/* 0x8800e6f0..e734: initializes only the shared tables, not actor hint lifetime. */
void ki_cpu_ai_hints_initialize(KiCpuAiHints *hints, uint8_t effective_level);

/* 0x88006448..6500. source_slot is the attacker's player slot (0 or 1); the
 * hint goes to the other slot. Guards run first; every attempt that passes
 * them draws once, whether or not the hint is published. Returns true when
 * the opponent's hint was published. Fighter opcode 60 has its own routine
 * with different operands and guards: ki_cpu_ai_hint_opcode60. */
bool ki_cpu_ai_hint_action(KiCpuAiHints *hints, KiCpuAiHintActor actors[2], unsigned source_slot,
                           uint8_t descriptor_category, uint8_t result_owner, KiCpuAiRandom random,
                           void *context);

/* The same routine, writing the opponent's +0xD6/D7/D8 hint in place, so
 * nothing needs copying back afterward. */
bool ki_cpu_ai_hint_action_to(KiCpuAiHints *hints, KiCpuAiHint *opponent_hint,
                              uint8_t source_character, uint8_t descriptor_category,
                              uint8_t result_owner, KiCpuAiRandom random, void *context);

KiCpuAiHintResult ki_cpu_ai_hint_action_checked(KiCpuAiHints *, KiCpuAiHintActor[2],
                                                unsigned source_slot, uint8_t category,
                                                uint8_t result_owner, KiCpuAiRandomChecked, void *);
KiCpuAiHintResult ki_cpu_ai_hint_action_to_checked(KiCpuAiHints *, KiCpuAiHint *,
                                                   uint8_t source_character, uint8_t category,
                                                   uint8_t result_owner, KiCpuAiRandomChecked,
                                                   void *);

/* Reads one byte at an arcade address; same shape as KiCpuAiVmReadByte and
 * ki_cpu_ai_data_read_byte. On false no byte is supplied. */
typedef bool (*KiCpuAiHintReadByte)(void *context, uint32_t address, uint8_t *value);

typedef enum {
    KI_CPU_AI_HINT_OPCODE60_COMPLETE,
    KI_CPU_AI_HINT_OPCODE60_UNSUPPORTED_RANDOM,
    KI_CPU_AI_HINT_OPCODE60_UNSUPPORTED_READ,
    KI_CPU_AI_HINT_OPCODE60_UNSUPPORTED_CATEGORY
} KiCpuAiHintOpcode60Status;

typedef struct {
    KiCpuAiHintOpcode60Status status;
    bool published;   /* True only when COMPLETE and the hint was written. */
    uint8_t category; /* Meaningful after operand/remap reads complete. */
    uint32_t source_address, read_address;
} KiCpuAiHintOpcode60Result;

/* 0x880079b4..7a60, run for fighter script opcode 60. opponent_hint is the
 * hint of the player other than the one running the script. Unlike
 * ki_cpu_ai_hint_action there are no character, mode or pending-hint guards.
 * The arcade draws once before reading the category at fighter_pc+2; a
 * category below 11 is remapped through the table at 0x880353d3. Categories
 * 0..63 update the tables like hint_action; +0xD8 is not touched.
 * A category of 64 or more stops before the table load at 0x880079f8. The
 * arcade has no bounds check there and would read past the tables, which this
 * port does not model. Any stop after the draw keeps the draw; do not retry.
 * COMPLETE ends at 0x880067a4. The caller then advances fighter_pc by 4; this
 * function moves no script cursor and reads only operand byte 2. */
KiCpuAiHintOpcode60Result ki_cpu_ai_hint_opcode60(KiCpuAiHints *hints, KiCpuAiHint *opponent_hint,
                                                  uint32_t fighter_pc,
                                                  KiCpuAiHintReadByte read_byte, void *read_context,
                                                  KiCpuAiRandom random, void *random_context);

KiCpuAiHintOpcode60Result ki_cpu_ai_hint_opcode60_checked(KiCpuAiHints *, KiCpuAiHint *,
                                                          uint32_t fighter_pc, KiCpuAiHintReadByte,
                                                          void *read_context, KiCpuAiRandomChecked,
                                                          void *random_context);

/* 0x88007284..7344: always draws once and gives the opponent hint category
 * 0x27 or 0x28, then writes the source actor's +0x2C, +0x91, +0xDF and +0xDD.
 * The caller checks the outer conditions (+0x92, life and so on) first.
 * The chance and delay tables are not used. */
void ki_cpu_ai_hint_reaction(KiCpuAiHintActor actors[2], unsigned source_slot,
                             uint8_t effective_level, uint8_t mode_625e /* meaning unknown */,
                             KiCpuAiRandom random, void *context);

KiCpuAiHintResult ki_cpu_ai_hint_reaction_checked(KiCpuAiHintActor[2], unsigned source_slot,
                                                  uint8_t effective_level,
                                                  uint8_t mode_625e /* meaning unknown */,
                                                  KiCpuAiRandomChecked, void *);

/* 0x8800f02c..f084, plus the cooldown write at 0x8800f380 when a hint fires.
 * Call once per eligible AI call, before the script and timer continue.
 * cancel is the whole +0x60 word; bit 15 holds the hint back from expiring.
 * When the hint expires on the ground, this clears cancel and +0xD6/D7, sets
 * the cooldown, and asks the caller to replace the category. Otherwise it
 * counts the +0xD8 cooldown down. Do not also call reaction_tick. */
KiCpuAiHintDecision ki_cpu_ai_hint_tick(KiCpuAiHint *hint, uint32_t *cancel /* arcade +0x60 */,
                                        uint32_t height /* arcade +0x98 */);

/* 0x8800ef10..ef40: the earlier self-reaction path. Flag 0x20 clears
 * +0xD6/D7; otherwise +0xD7 counts down but stops at 1, leaving the expiry to
 * ki_cpu_ai_hint_tick. The caller handles script cancellation and guards. */
void ki_cpu_ai_hint_reaction_tick(KiCpuAiHint *hint, uint8_t flags);

#endif
