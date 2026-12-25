/* Initial setup for the AI's timed control opcodes: picks the buttons and
 * duration a timed opcode will hold before cpu_ai_timed runs it. */

#ifndef KI_CPU_AI_CONTROLS_H
#define KI_CPU_AI_CONTROLS_H

#include "cpu_ai_vm.h"
#include "cpu_ai_cycles.h"

typedef struct {
    KiCpuAiVmRecord *record;
    KiCpuAiVmActor *self; /* Only facing is read and cooldown can change. */
    KiCpuAiVmReadByte read_byte;
    void *read_context;
    KiCpuAiRandom random;
    void *random_context;
    KiCpuAiRandomChecked random_checked;
    KiCpuAiCycles *cycles; /* Optional cycle counting. */
} KiCpuAiControlsContext;

typedef enum {
    KI_CPU_AI_CONTROLS_READY,
    KI_CPU_AI_CONTROLS_UNSUPPORTED_OPCODE,
    KI_CPU_AI_CONTROLS_UNSUPPORTED_READ,
    KI_CPU_AI_CONTROLS_UNSUPPORTED_RANDOM
} KiCpuAiControlsStatus;

typedef struct {
    KiCpuAiControlsStatus status;
    uint32_t source_address; /* Next instruction on READY; failing PC otherwise. */
    uint32_t read_address;   /* Failed original byte address, otherwise zero. */
} KiCpuAiControlsResult;

/* 0x8800f770..f910: initial setup for opcodes 1, 4, 5, 8, 9, 10, 11, 15, 26
 * and 35..39. The dispatcher has already stored the opcode (+4) and cursor
 * (+0). READY ends after 0x8800f3c4 stores the advanced cursor, just before
 * 0x8800f3c8 dispatches the timed handler. No timer, output or action runs.
 * The duration-variation code at 0x8800f82c..f874 is never reached.
 * A failed read or draw stops; writes and draws before it remain. The button
 * scan walks forward without wrapping or redrawing, so the data must cover
 * every byte it reaches. */
KiCpuAiControlsResult ki_cpu_ai_controls_setup(KiCpuAiControlsContext *context);

#endif
