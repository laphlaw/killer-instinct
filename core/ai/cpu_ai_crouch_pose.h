/* One arcade crouch-pose routine (0x88006830) that steps a fighter's group,
 * glow, phase and frame. The game does not call it yet; tests do. */

#ifndef KI_CPU_AI_CROUCH_POSE_H
#define KI_CPU_AI_CROUCH_POSE_H
#include "cpu_ai.h"

/* The actor fields the routine at 0x88006830 reads and writes, supplied raw
 * by the caller. They are not taken from the game's fighter state. */
typedef struct {
    uint32_t group_34; /* meaning unknown */
    uint16_t phase;    /* arcade +0x48 */
    uint8_t frame;     /* arcade +0x14 */
    uint8_t glow;      /* arcade +0x94 */
    uint32_t timer;    /* arcade +0x18 */
} KiCpuAiCrouchPoseOwners;

typedef enum {
    KI_CPU_AI_CROUCH_BAD_CONTEXT,
    KI_CPU_AI_CROUCH_RETURNED,
    KI_CPU_AI_CROUCH_IDLE_HANDOFF,
    KI_CPU_AI_CROUCH_STOPPED
} KiCpuAiCrouchPoseStatus;

typedef struct {
    KiCpuAiCrouchPoseStatus status;
    uint32_t source_address, read_address;
    uint32_t local_cursor, stored_script;
} KiCpuAiCrouchPoseResult;

/* 0x88006830..6940 with the tail at 0x880067e0..67e8. Inputs are raw values
 * and are not clamped. All data, including the per-character roots at
 * 0x88033c98, comes through read_byte; a NULL reader or a false return stops
 * at that load. A NULL read_context is fine if the reader accepts it.
 * The tests' reader supplies the eleven root entries and the compiled script
 * banks; a reader covering more must be checked against the arcade first.
 * STOPPED keeps the group, glow and phase stores made before it; to retry,
 * restore all fields first. RETURNED stops at 0x880067ec, before the loads
 * at 0x8800727c and of RA. IDLE_HANDOFF stops at 0x880066f8, before cleanup
 * and RNG. Neither cursor is stored. */
KiCpuAiCrouchPoseResult
ki_cpu_ai_crouch_pose_checked(KiCpuAiCrouchPoseOwners *owners, uint8_t original_character,
                              uint32_t working_word, uint32_t local_cursor, uint32_t stored_script,
                              KiCpuAiHintReadByte read_byte, void *read_context);
#endif
