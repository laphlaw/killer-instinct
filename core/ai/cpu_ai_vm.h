/* The CPU opponent's per-slot script record and the direct-action opcodes
 * (6 and 12) that queue a fighter action. Also the actor and global views
 * that the AI routines read, and the byte reader for arcade AI data. */

#ifndef KI_CPU_AI_VM_H
#define KI_CPU_AI_VM_H

#include "cpu_ai.h"
#include "cpu_ai_cycles.h"

/* The AI record of one slot at 0x88089cc8 + slot*0x20. Routines read fields
 * of several widths at overlapping offsets, so it is kept as raw bytes. */
typedef struct {
    uint8_t bytes[0x20];
} KiCpuAiVmRecord;

/* The actor fields the AI reads, copied from combat's fighters. Writes made
 * here must be copied back to the fighter by the caller. */
typedef struct {
    uint32_t screen_x;         /* arcade +0x68 */
    uint32_t motion_axis_x;    /* arcade +0x74 */
    uint32_t motion_axis_z;    /* arcade +0x78 */
    int32_t velocity_y;        /* arcade +0x10 */
    int32_t height;            /* arcade +0x98 */
    uint16_t life;             /* arcade +0x54 */
    uint8_t character;         /* arcade +0x00 */
    uint8_t facing;            /* arcade +0x24 */
    uint8_t flags;             /* arcade +0x2C */
    uint8_t received_metadata; /* arcade +0x47 */
    uint8_t action_mask;       /* arcade +0x50 */
    uint8_t hits;              /* arcade +0x8D */
    uint8_t second_bar;        /* arcade +0x8F */
    uint8_t command_gate;      /* arcade +0xA8 */
    uint8_t queued_action;     /* arcade +0xBF */
    uint8_t danger;            /* arcade +0xE4 */
    uint8_t cooldown;          /* arcade +0xD8 */
} KiCpuAiVmActor;

typedef struct {
    int32_t distance;        /* arcade 0x61F4 */
    uint32_t world_axis_x;   /* arcade 0x7B4C */
    uint32_t world_axis_z;   /* arcade 0x7B50 */
    uint16_t ultra_mode;     /* arcade 0x9F12 */
    uint16_t finishing_type; /* arcade 0x9F10 */
    uint8_t danger_lock;     /* arcade 0x8521 */
    uint8_t result_ticks;    /* arcade 0x8523 */
} KiCpuAiVmGlobals;

/* Reads the byte at an arcade address. Returns false for any address the
 * caller has no data for; the routine then stops instead of guessing. */
typedef bool (*KiCpuAiVmReadByte)(void *context, uint32_t address, uint8_t *value);

typedef struct {
    KiCpuAiVmRecord *record;
    KiCpuAiVmActor *actors; /* Two original player slots. */
    unsigned self_slot;
    KiCpuAiVmGlobals globals;
    KiCpuAiVmReadByte read_byte;
    void *read_context;
    KiCpuAiRandom random;
    void *random_context;
    KiCpuAiRandomChecked random_checked; /* Optional; false stops at that draw. */
} KiCpuAiVmDirectContext;

typedef enum {
    KI_CPU_AI_VM_WAIT,
    KI_CPU_AI_VM_QUEUED,
    KI_CPU_AI_VM_UNSUPPORTED_OPCODE,
    KI_CPU_AI_VM_UNSUPPORTED_READ,
    KI_CPU_AI_VM_UNSUPPORTED_RANDOM
} KiCpuAiVmStatus;

typedef struct {
    KiCpuAiVmStatus status;
    uint32_t source_address; /* Arcade address where the routine stopped. */
    uint32_t read_address;   /* Failed original byte address, otherwise zero. */
} KiCpuAiVmResult;

/* 0x8800f92c..fadc, including 0x880058a0..5910: direct-action opcodes 6 and
 * 12. The dispatcher has already stored cursor (+0) and opcode (+4); a timed
 * retry calls this same routine. WAIT keeps the cursor; QUEUED advances it by
 * 2 and clears the timer and retry count. Dispatch, selection, the timer and
 * the fighter's action run elsewhere.
 * An UNSUPPORTED result stops partway: writes and draws made before the stop
 * remain, so do not treat it as success and do not retry. */
KiCpuAiVmResult ki_cpu_ai_vm_direct(KiCpuAiVmDirectContext *context);
KiCpuAiVmResult ki_cpu_ai_vm_direct_with_cycles(KiCpuAiVmDirectContext *context,
                                                KiCpuAiCycles *cycles);

/* 0x880058a0: turns the fighter toward the opponent. Shared by opcodes 6, 12
 * and initial opcode 16. Writes self +0x24/74/78 unless a signed check on the
 * opponent's height and distance returns early. No RNG or data reads. */
void ki_cpu_ai_vm_facing_point(KiCpuAiVmDirectContext *context);
void ki_cpu_ai_vm_facing_cycles(const KiCpuAiVmDirectContext *vm, KiCpuAiCycles *cycles,
                                uint32_t resume);

#endif
