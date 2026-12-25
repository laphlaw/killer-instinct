/* The arcade's sound call (0x88003d7c..3e44): selects a character sound or
 * takes a direct command, then checks the three mute bytes. Also the hooks
 * combat's script interpreter uses to make these calls. */

#ifndef KI_CHARACTER_SOUND_CALL_H
#define KI_CHARACTER_SOUND_CALL_H
#include "character_sound.h"

typedef enum { KI_SOUND_CALL_SELECTOR, KI_SOUND_CALL_DIRECT } KiCharacterSoundCallKind;

typedef enum {
    KI_SOUND_CALL_STOPPED,
    KI_SOUND_CALL_RETURNED_SILENT,
    KI_SOUND_CALL_RETURNED_SUPPRESSED
} KiCharacterSoundCallStatus;

typedef enum {
    KI_SOUND_CALL_NONE,
    KI_SOUND_CALL_PREFIX,
    KI_SOUND_CALL_OPERAND,
    KI_SOUND_CALL_CALLBACK,
    KI_SOUND_CALL_SELECTOR_STOP,
    KI_SOUND_CALL_GATE,
    KI_SOUND_CALL_CPU_STATUS,
    KI_SOUND_CALL_BAD_CONTEXT
} KiCharacterSoundCallStop;

typedef struct {
    KiCharacterSoundCallKind kind;
    unsigned physical_slot;
    uint8_t original_character;
    uint32_t command, source_a1, source_jal, return_pc;
} KiCharacterSoundCallRequest;

typedef struct {
    KiCharacterSoundCallStatus status;
    KiCharacterSoundCallStop stop;
    uint32_t source_pc, read_address, selected_command;
    unsigned read_width, completed_gate_reads;
    KiCharacterSoundResult selector;
} KiCharacterSoundCallResult;

typedef enum { KI_SOUND_GATE_622B, KI_SOUND_GATE_F5E2, KI_SOUND_GATE_6244 } KiCharacterSoundGate;

typedef bool (*KiCharacterSoundGateRead8)(void *, KiCharacterSoundGate, uint8_t *);

typedef struct {
    KiCharacterSoundRead32 read32;
    KiCharacterSoundRead16 read16;
    void *read_context;
    KiCpuAiRandomChecked random;
    void *random_context;
    KiCharacterSoundGateRead8 read_gate8;
    void *gate_context;
} KiCharacterSoundCallContext;

/* 0x88003d7c..3e08 and the mute checks after it. A SELECTOR request runs the
 * selector with a 16-bit command; a DIRECT request takes a command 0..69535.
 * source_a1 is the side for selectors. Every matched selector draws, even
 * with one variant. Then it reads the mute bytes in order, each at most once,
 * until one mutes the sound: 0x622B (only for commands 4000 and up; the same
 * byte script opcode 51 writes at 0x88007844), 0xF5E2 and 0x6244. A false
 * read stops. Draws made
 * before a stop remain; restore the RNG and gates before retrying.
 * The call returns only when the sound is silent or muted, ending at
 * 0x88003f5c. If no gate mutes it, it stops at 0x88003e44, where the arcade
 * goes on to the sound hardware, which is not modelled. The slot, JAL and
 * return fields describe the calling script for diagnostics. */
#ifdef __cplusplus
extern "C" {
#endif
KiCharacterSoundCallResult ki_character_sound_call_checked(void *,
                                                           const KiCharacterSoundCallRequest *);
#ifdef __cplusplus
}
#endif
typedef KiCharacterSoundCallResult (*KiCharacterSoundConsume)(void *,
                                                              const KiCharacterSoundCallRequest *);

typedef enum {
    KI_SOUND_PREFIX_9F10,
    KI_SOUND_PREFIX_ACTOR_E4,
    KI_SOUND_PREFIX_FIGHTER_00,
    KI_SOUND_PREFIX_DEAD_BE00
} KiCombatSoundPrefix;

typedef bool (*KiCombatSoundPrefixRead8)(void *, KiCombatSoundPrefix, unsigned, uint8_t *);

/* Optional hooks that let the raw script interpreter make arcade sound calls.
 * Without them the interpreter handles sound opcodes as before. With them,
 * every byte the call reads must be supplied and consume must run the call,
 * even if no sound is played. read_prefix8 slot 0/1 is a fighter;
 * DEAD_BE00 reads actor slot 2, only for player 1 at 0x880076a4, a read whose
 * value the arcade does not use. consume returns RETURNED only when the call
 * really ended silent or muted. It may change only the RNG and the gates,
 * never the script state. result, if set, receives the last call's result.
 * Other step functions ignore these hooks. */
typedef struct {
    KiCombatSoundPrefixRead8 read_prefix8;
    void *prefix_context;
    KiCharacterSoundConsume consume;
    void *consume_context;
    KiCharacterSoundCallResult *result;
} KiCombatSoundCalls;
#endif
