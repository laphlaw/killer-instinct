/* The AI's scan of the object pool (projectiles and other actors in slots
 * 2..31) for the nearest objects to the CPU fighter. */

#ifndef KI_CPU_AI_OBJECTS_H
#define KI_CPU_AI_OBJECTS_H

#include "cpu_ai_vm.h"
#include "cpu_ai_cycles.h"

#define KI_CPU_AI_OBJECT_SENTINEL UINT32_C(0x10000000)

/* Reads one field of an arcade actor. Indices 0/1 are the fighters, 2..31 the
 * object pool; width is 1 or 4. Return the raw bits: a byte in the low 8
 * bits (even for the signed load of +0x24), a word as all 32. Called at each
 * arcade load in order, including repeated reads of the CPU fighter. Return
 * false if the field is unknown; the scan stops rather than skip the slot. */
typedef bool (*KiCpuAiObjectReadField)(void *context, unsigned original_actor_index, uint8_t offset,
                                       unsigned width, uint32_t *raw_value);

typedef struct {
    const KiCpuAiVmRecord *record;
    const uint8_t *opponent_size; /* arcade 0x8518 */
    unsigned self_slot;
    KiCpuAiObjectReadField read_field;
    void *read_context;
} KiCpuAiObjectsContext;

typedef enum {
    KI_CPU_AI_OBJECTS_OK,
    KI_CPU_AI_OBJECTS_UNSUPPORTED_CONTEXT,
    KI_CPU_AI_OBJECTS_UNSUPPORTED_READ
} KiCpuAiObjectsStatus;

typedef struct {
    KiCpuAiObjectsStatus status;
    uint32_t nearest, second, radius_squared; /* Raw T3/T4/S4 values. */
    uint8_t marker; /* T5: 0 or 0x0c once set; it does not name an object. */
    uint32_t source_address, read_address;
} KiCpuAiObjectsResult;

/* 0x8800fe68..ff78: scans pool slots 2..31 in order. Reads record +0x0E,
 * then the opponent size, then the pool fields. Writes nothing and draws no
 * RNG. nearest and second start at KI_CPU_AI_OBJECT_SENTINEL and are ranked
 * as signed 32-bit values, ties included; marker can be set while both are
 * still the sentinel. (S5 is a copy of nearest.) Coordinates are subtracted
 * with 32-bit wrap before the arithmetic shift by 8; squares and sums keep the
 * low 32 bits.
 * A missing context or failed read stops with the arcade PC and address.
 * Values from loads before the stop are kept; if the record or size is
 * missing, the metrics are 0. The caller fills the record, size and pool
 * fields with the values the arcade would see at this point. */
KiCpuAiObjectsResult ki_cpu_ai_objects_scan(const KiCpuAiObjectsContext *context);

/* Begins at FE68 and accounts for the JR delay slot before resuming the caller. */
KiCpuAiObjectsResult ki_cpu_ai_objects_scan_with_cycles(const KiCpuAiObjectsContext *context,
                                                        KiCpuAiCycles *cycles, uint32_t resume);

#endif
