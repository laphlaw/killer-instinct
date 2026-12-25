/* The initial script step: reads one AI script opcode at the cursor and runs
 * it, either finishing in place (branches, stores, direct actions) or setting
 * up a timed opcode for cpu_ai_timed. */

#ifndef KI_CPU_AI_INITIAL_H
#define KI_CPU_AI_INITIAL_H

#include "cpu_ai_selector.h"
#include "cpu_ai_objects.h"

/* Reads the current value of one actor byte. original_slot 0/1 are P1/P2
 * (arcade actors at 0x8808bc00/bd00) and offset is the script's unsigned
 * byte operand. Used only by opcodes 2 and 3, at 0x8800fb30. */
typedef bool (*KiCpuAiInitialReadActorByte)(void *context, unsigned original_slot, uint8_t offset,
                                            uint8_t *value);

typedef struct {
    KiCpuAiVmDirectContext *vm;
    KiCpuAiSelectorState *shared; /* Required only for opcode 13. */
    uint8_t opponent_size;        /* arcade 0x8518 */
    uint8_t *selection_latch;     /* arcade 0x7B78: required for opcode 13. */
    uint8_t level;                /* arcade 0xDC2C, unsigned and unclamped. */
    const KiCpuAiHint *self_hint; /* +0xD6/D7, required only for opcode 25. */
    KiCpuAiInitialReadActorByte read_actor_byte;
    void *actor_read_context;
    const KiCpuAiObjectsContext *objects; /* Object scan, required for opcodes 27..29. */
    KiCpuAiCycles *cycles;                /* Optional cycle counting. */
} KiCpuAiInitialContext;

typedef enum {
    KI_CPU_AI_INITIAL_CONTINUE,
    KI_CPU_AI_INITIAL_TIMED_READY,
    KI_CPU_AI_INITIAL_RETURN_WAIT,
    KI_CPU_AI_INITIAL_RETURN_QUEUED,
    KI_CPU_AI_INITIAL_CATEGORY_POLICY_REQUIRED,
    KI_CPU_AI_INITIAL_UNSUPPORTED_HANDLER,
    KI_CPU_AI_INITIAL_UNSUPPORTED_DISPATCH,
    KI_CPU_AI_INITIAL_UNSUPPORTED_READ,
    KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM,
    KI_CPU_AI_INITIAL_UNSUPPORTED_STATE,
    KI_CPU_AI_INITIAL_UNSUPPORTED_COUNT
} KiCpuAiInitialStatus;

typedef struct {
    KiCpuAiInitialStatus status;
    uint32_t next_pc;        /* Local T9, distinct from the stored record cursor. */
    uint32_t source_address; /* Where it stopped, or where a called routine did. */
    uint32_t read_address;   /* Missing byte or unsupported dispatch-table word. */
} KiCpuAiInitialResult;

/* Runs one script opcode at 0x8800f394. CONTINUE means run the next opcode
 * at next_pc in the same AI call; immediate opcodes do not store that cursor.
 * TIMED_READY stops after 0x8800f3c4, before 0x8800f3c8. Direct WAIT and
 * QUEUED end at 0x8800f3ec. Opcode 0 stops before the policy at 0x8800f238.
 * All 39 known opcodes are supported. An unknown opcode stops before the
 * dispatch-table load, since what the arcade would do there is unknown.
 * A failed read or draw stops; earlier writes and draws remain. The caller
 * loops over steps and runs timed opcodes. Opcode 13 needs shared and
 * selection_latch, opcode 25 self_hint, opcodes 2 and 3 read_actor_byte
 * (after their three operand reads), and opcodes 27..29 objects with the
 * same record and slot as vm. */
KiCpuAiInitialResult ki_cpu_ai_initial_step(KiCpuAiInitialContext *context, uint32_t local_pc);

/* The same step, also counting cycles from 0x8800f394 to the policy at
 * 0x8800f238 when the opcode is 0. Other opcodes stop counting at 0x8800f398
 * as before. The caller opens and closes the window. */
KiCpuAiInitialResult ki_cpu_ai_initial_step_with_zero_cycles(KiCpuAiInitialContext *context,
                                                             uint32_t local_pc);

#endif
