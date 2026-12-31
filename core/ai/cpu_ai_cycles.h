/* Optional cycle counting for AI routines. A caller opens a window and each
 * routine charges the arcade CPU cycles of the code it ran, so tests can
 * predict the Count register the next RNG draw reads. Used by the clocked engine. */

#ifndef KI_CPU_AI_CYCLES_H
#define KI_CPU_AI_CYCLES_H

#include <stdint.h>

/* State of one counting window. Routines charge each arcade code span they
 * run, one cycle per instruction, plus explicit division charges. If a routine takes
 * a path whose timing is not modelled, the window becomes INCOMPLETE; the game
 * itself runs the same either way. Observers must not change game state. */
typedef enum {
    KI_CPU_AI_CYCLES_IDLE,
    KI_CPU_AI_CYCLES_ACTIVE,
    KI_CPU_AI_CYCLES_COMPLETE,
    KI_CPU_AI_CYCLES_INCOMPLETE
} KiCpuAiCyclesStatus;

typedef struct {
    uint32_t source_cycles;             /* Instructions in the span, or the DIVU charge. */
    uint32_t first_pc, end_pc, next_pc; /* end_pc exclusive; next may branch. */
} KiCpuAiCyclesBlock;

typedef void (*KiCpuAiCyclesObserve)(void *context, KiCpuAiCyclesBlock block);

typedef struct {
    KiCpuAiCyclesStatus status;
    uint64_t elapsed_cycles;
    uint32_t next_pc, failure_pc, blocks;
    KiCpuAiCyclesObserve observe;
    void *context;
    unsigned
        extended_history; /* Time threat and selector history beyond the original prefix profile. */
} KiCpuAiCycles;

static inline void ki_cpu_ai_cycles_missing(KiCpuAiCycles *cycles, uint32_t pc) {
    if (cycles && cycles->status == KI_CPU_AI_CYCLES_ACTIVE) {
        cycles->status = KI_CPU_AI_CYCLES_INCOMPLETE;
        cycles->failure_pc = pc;
    }
}

/* The caller owns the window; zero it to start IDLE. Beginning a window that
 * is not IDLE (open or finished) marks it INCOMPLETE. Zero it again to reuse
 * it. */
static inline void ki_cpu_ai_cycles_begin(KiCpuAiCycles *cycles, uint32_t pc) {
    if (!cycles) {
        return;
    }
    if (cycles->status != KI_CPU_AI_CYCLES_IDLE) {
        if (cycles->status != KI_CPU_AI_CYCLES_INCOMPLETE) {
            cycles->status = KI_CPU_AI_CYCLES_INCOMPLETE;
            cycles->failure_pc = pc;
        }
        return;
    }
    cycles->status = KI_CPU_AI_CYCLES_ACTIVE;
    cycles->next_pc = pc;
}

static inline void ki_cpu_ai_cycles_charge(KiCpuAiCycles *cycles, uint32_t first, uint32_t end,
                                           uint32_t next, uint64_t count) {
    if (!cycles || cycles->status != KI_CPU_AI_CYCLES_ACTIVE) {
        return;
    }
    if (first != cycles->next_pc || end <= first || !count || count > UINT32_MAX ||
        ((first | end | next) & 3u) || UINT64_MAX - cycles->elapsed_cycles < count ||
        cycles->blocks == UINT32_MAX) {
        ki_cpu_ai_cycles_missing(cycles, first);
        return;
    }
    cycles->elapsed_cycles += count;
    cycles->next_pc = next;
    ++cycles->blocks;
    if (cycles->observe) {
        cycles->observe(cycles->context, (KiCpuAiCyclesBlock){(uint32_t)count, first, end, next});
    }
}

static inline void ki_cpu_ai_cycles_span(KiCpuAiCycles *cycles, uint32_t first, uint32_t end,
                                         uint32_t next) {
    ki_cpu_ai_cycles_charge(cycles, first, end, next, (uint64_t)(end - first) / 4u);
}

/* The DIVU at 0x8800f5a0 (word 0x00CC001B) costs 35 cycles, as MAME 0.289's
 * recompiler charges it. This helper is specific to the simple selector.
 * The adaptive selector charges its separate DIVU at the branch site. */
static inline void ki_cpu_ai_cycles_divu(KiCpuAiCycles *cycles, uint32_t pc) {
    if (pc != 0x8800f5a0u) {
        ki_cpu_ai_cycles_missing(cycles, pc);
        return;
    }
    ki_cpu_ai_cycles_charge(cycles, pc, pc + 4u, pc + 4u, 35u);
}

static inline void ki_cpu_ai_cycles_finish(KiCpuAiCycles *cycles, uint32_t pc) {
    if (!cycles || cycles->status != KI_CPU_AI_CYCLES_ACTIVE) {
        return;
    }
    if (cycles->next_pc != pc) {
        ki_cpu_ai_cycles_missing(cycles, pc);
    } else {
        cycles->status = KI_CPU_AI_CYCLES_COMPLETE;
    }
}

#endif
