/* The first part of the arcade damage calculation, as the CPU AI sees it:
 * how a hit's base damage scales with range, the CPU level, danger and the
 * special actor. The game does not call it yet; tests do. */

#ifndef KI_CPU_AI_DAMAGE_H
#define KI_CPU_AI_DAMAGE_H

#include <stdbool.h>
#include <stdint.h>

/* Reads a value at an arcade address when the routine reaches that load.
 * Width is 1 or 4. Return false if the value is not available. */
typedef bool (*KiCpuAiDamageRead)(void *, uint32_t address, unsigned width, uint32_t *);

typedef struct {
    uint32_t victim_actor; /* The victim's arcade actor: 0x8808BC00 or 0x8808BD00. */
    uint32_t response_address, base_word, random_remainder_word;
    KiCpuAiDamageRead read;
    void *read_context;
} KiCpuAiDamageContext;

typedef struct {
    uint32_t address, source_address;
    unsigned width;
} KiCpuAiDamageReadEvent;

typedef struct {
    bool complete;
    uint32_t source_address, read_address, raw_a2;
    unsigned read_count;
    KiCpuAiDamageReadEvent reads[12];
} KiCpuAiDamageResult;

/* 0x88009968..09a68, stopping before the life and chain scaling at
 * 0x88009a6c. base_word is the incoming A2, after the earlier human-Eyedol
 * adjustment. random_remainder_word is the HI left by an earlier DIVU, not a
 * new draw; with range 0 it is ignored. When the victim is a CPU, the
 * fraction is blended by the level at 0xDC2C, unclamped. Attacker danger
 * (+0xE4) of 15 or more doubles the result; if the victim is the special
 * actor (0x8578), it grows by a quarter or a half by the signed byte at 0xDC2E.
 * Reads happen in arcade order and width, including repeated loads, with
 * 32-bit wrapping arithmetic. A read can stop the routine; nothing is
 * written. Use raw_a2 only when complete is true. */
KiCpuAiDamageResult ki_cpu_ai_damage_prefix(const KiCpuAiDamageContext *);

#endif
