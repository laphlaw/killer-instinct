/* Original-v1.5d 0x88005bdc arithmetic with supplied actual Count samples.
 * Four recorded transitions are from pass3/opcode39-runtime-v1/events.log:
 * a level/hint-conditioned reference run with no RNG/Count writes. These
 * samples prove bounded arithmetic, not native clock/call-order acceptance. */
#include "core/ai/cpu_ai.h"
#include <assert.h>
#include <stdio.h>

typedef struct {
    uint32_t state, count, result;
} RandomVector;

static void check_vector(RandomVector vector) {
    uint32_t shared = vector.state;
    assert(ki_cpu_ai_random_mix(shared, vector.count) == vector.result);
    assert(shared == vector.state); /* The pure helper does not advance state. */
    assert(ki_cpu_ai_random_advance(&shared, vector.count) == vector.result);
    assert(shared == vector.result);
}

int main(void) {
    const RandomVector recorded[] = {
        /* clock10A / caller8800648C; 5bf4 actual Count, 5c04 stored low32. */
        {0xac5c4003u, 0x48c2c80au, 0xe548a629u},
        /* clock3D7 / caller880072AC. */
        {0xb52296f6u, 0x6cfd6300u, 0xa28564bdu},
        /* clock40C / caller8800648C. */
        {0xb669a1d6u, 0x6faaf6efu, 0x329863e9u},
        /* clock4EF / caller880072AC. */
        {0xeb4a882cu, 0x7b235b40u, 0x861c7628u},
    };
    for (unsigned i = 0; i < sizeof(recorded) / sizeof(recorded[0]); ++i) {
        check_vector(recorded[i]);
    }

    const RandomVector boundaries[] = {
        {0, 0, 0}, /* No invented nonzero-state fallback or reseeding. */
        {0, 0xffffffffu, 0xffffffffu},
        {0, 0x80000000u, 0x80000000u}, /* Full Count word, including bit31. */
        {0xffffffffu, 0, 0},           /* Both word shifts cancel the old all-ones word. */
        {0xffffffffu, 0xffffffffu, 0xffffffffu},
        {0x80000000u, 0, 0x80400000u}, /* Logical right shift; left truncates. */
        {0x80000000u, 0x80000000u, 0x00400000u},
        {0x000001ffu, 0, 0xff8001ffu}, /* Highest nonzero left-shift bits. */
        {0x00000200u, 0, 0x00000201u}, /* Bit9 shifts out of low32 on the left. */
    };
    for (unsigned i = 0; i < sizeof(boundaries) / sizeof(boundaries[0]); ++i) {
        check_vector(boundaries[i]);
    }

    /* Successive callers consume the same explicit owner, with one supplied
     * Count per call. This is an arithmetic boundary sequence, not a replay. */
    uint32_t shared = 0;
    assert(ki_cpu_ai_random_advance(&shared, 0xffffffffu) == 0xffffffffu);
    assert(ki_cpu_ai_random_advance(&shared, 0x80000000u) == 0x80000000u);
    assert(ki_cpu_ai_random_advance(&shared, 0) == 0x80400000u);
    assert(shared == 0x80400000u);
    puts("cpu_ai_random: 4 original transitions, 9 word boundaries, shared advance pass");
    return 0;
}
