/* Fighter idle and free-motion animation: the arcade's idle script
 * selection, with its RNG draw, and the game's per-fighter animation
 * state. */

#ifndef KI_ANIMATION_H
#define KI_ANIMATION_H
#include "simulation.h"
#include "core/ai/cpu_ai.h"

/* The index is a bit mask of the draw, including Cinder's 0 or 2
 * selection. The compact script bank has the same counts as 06764. */
static inline unsigned ki_animation_idle_variant(unsigned character, uint32_t draw) {
    unsigned mask = character == KI_CHARACTER_CINDER      ? 2u
                    : character == KI_CHARACTER_SABREWULF ? 1u
                                                          : 3u;
    return (draw >> 2) & mask;
}

/* Reads the actor's +00 byte or the arcade's idle tables. width is 1 (LBU) or
 * 4 (little-endian LW); false means no value. It reads only those, not
 * arbitrary actor memory. */
typedef bool (*KiAnimationIdleRead)(void *context, uint32_t address, unsigned width,
                                    uint32_t *value);

typedef enum {
    KI_ANIMATION_IDLE_SELECTED,
    KI_ANIMATION_IDLE_BAD_CONTEXT,
    KI_ANIMATION_IDLE_UNSUPPORTED_RANDOM,
    KI_ANIMATION_IDLE_UNSUPPORTED_READ,
    KI_ANIMATION_IDLE_UNSUPPORTED_CHARACTER
} KiAnimationIdleSelectionStatus;

typedef struct {
    KiAnimationIdleSelectionStatus status;
    uint32_t source_address, data_address;
    uint32_t random_word, root, script, index, next_source_pc;
} KiAnimationIdleSelection;

/* 0x88006744: choose an idle script. One full-word draw from the checked RNG
 * comes before the character and table reads; there is no fallback. The
 * caller does the cleanup and rate write (066F8..6748) and the group and word
 * clears (0677C/06784). SELECTED returns the raw script and index, and the
 * next PC 067A8; it does not change the actor or read the frame. On failure
 * the caller must record the stop before retrying or doing anything else. */
KiAnimationIdleSelection
ki_animation_idle_select_checked(unsigned player, KiCpuAiRandomChecked random, void *random_context,
                                 KiAnimationIdleRead read, void *read_context);

typedef struct {
    unsigned group, frame; /* Original group and 1-based slot. */
    int32_t timer_q8;
    uint32_t rng_state;
    unsigned idle_variant, idle_next;
    unsigned script_active;
} KiAnimationState;

/* Original idle script opcode0 runs gameplay cleanup before body separation. */
unsigned ki_animation_idle_entry(const KiAnimationState *, unsigned, const KiFighter *);
void ki_animation_reset(KiAnimationState *state, unsigned player);
/* choice=-1 uses native RNG; 0..3 supplies a recorded result at a draw only. */
void ki_animation_tick_choice(KiAnimationState *, unsigned, const KiFighter *, int choice);
void ki_animation_tick(KiAnimationState *state, unsigned player, const KiFighter *fighter);

#endif
