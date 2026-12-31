/* Effect-only state-reset tests; optional argv[1/2] original 8 MiB pre/post RAM.
 * Comparing the 2368-byte slice does not implement or accept the whole reset. */
#include "core/ai/cpu_ai_lifecycle.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint8_t before[16];
    KiCpuAiState state;
    uint8_t after[16];
    uint8_t output[14], actor_hints[2][3], actor_d4[2], size, latch;
    uint32_t clock, rng;
    uint8_t level, adjustment;
} Fixture;

static void initialize(Fixture *f) {
    memset(f, 0xa5, sizeof(*f));
    unsigned char *bytes = (unsigned char *)&f->state;
    for (size_t i = 0; i < sizeof(f->state); ++i) {
        bytes[i] = (uint8_t)(1u + i % 255u);
    }
    f->clock = 0x749;
    f->rng = 0x91abcdefu;
    f->level = 13;
    f->adjustment = 0xf6;
}

static void outside_unchanged(const Fixture *f, const Fixture *before) {
    assert(!memcmp(f->before, before->before, sizeof(f->before)));
    assert(!memcmp(f->after, before->after, sizeof(f->after)));
    assert(!memcmp(f->output, before->output, sizeof(f->output)));
    assert(!memcmp(f->actor_hints, before->actor_hints, sizeof(f->actor_hints)));
    assert(!memcmp(f->actor_d4, before->actor_d4, sizeof(f->actor_d4)));
    assert(f->size == before->size && f->latch == before->latch && f->clock == before->clock);
    assert(f->rng == before->rng && f->level == before->level &&
           f->adjustment == before->adjustment);
}

static void complete_clear_and_separate_initialize(void) {
    Fixture f;
    initialize(&f);
    Fixture before = f;
    ki_cpu_ai_state_reset_projection(&f.state);
    const unsigned char *bytes = (const unsigned char *)&f.state;
    for (size_t i = 0; i < sizeof(f.state); ++i) {
        assert(bytes[i] == 0);
    }
    outside_unchanged(&f, &before);
    /* Source initializer is later. Give all nonhint bytes nonzero prior values:
     * table initialization must not silently clear records/history/statistics. */
    initialize(&f);
    before = f;
    ki_cpu_ai_hints_initialize(&f.state.hints, 13);
    assert(!memcmp(&f.state, &before.state, offsetof(KiCpuAiState, hints)));
    for (unsigned i = 0; i < 64; ++i) {
        assert(f.state.hints.chance[i] == 0x46 && f.state.hints.delay[i] == 0x2e);
    }
    outside_unchanged(&f, &before);
}

static uint8_t *read_ram(const char *path) {
    FILE *file = fopen(path, "rb");
    assert(file);
    uint8_t *bytes = malloc(0x800000u);
    assert(bytes);
    assert(fread(bytes, 1, 0x800000u, file) == 0x800000u);
    assert(fgetc(file) == EOF && !ferror(file) && !fclose(file));
    return bytes;
}

static void shared_reset(void) {
    Fixture f;
    initialize(&f);
    KiCpuAiNativeSharedGlobals shared;
    memset(&shared, 0xaa, sizeof shared);
    shared.difficulty = (KiCpuAiDifficultyState){13, 0xf6, 0x88088900};
    ki_cpu_ai_reset_owners(&f.state, &shared, f.output);
    assert(!memcmp(&f.state, &(KiCpuAiState){0}, sizeof f.state));
    assert(!memcmp(f.output, (uint8_t[14]){0}, 14));
    assert(!memcmp(shared.selection_latch, (uint8_t[4]){0}, 4));
    assert(!shared.opponent_size && !shared.difficulty.special_actor);
    assert(shared.global_danger == 0xaa && shared.difficulty.effective_level == 13 &&
           shared.difficulty.adjustment == 0xf6);
}

static void original_slice(const char *pre_path, const char *post_path) {
    uint8_t *pre = read_ram(pre_path), *post = read_ram(post_path);
    Fixture f;
    initialize(&f);
    memcpy(&f.state, pre + 0x89cc8u, sizeof(f.state));
    Fixture before = f;
    ki_cpu_ai_state_reset_projection(&f.state);
    assert(!memcmp(&f.state, post + 0x89cc8u, sizeof(f.state)));
    outside_unchanged(&f, &before);
    KiCpuAiNativeSharedGlobals shared = {
        .global_danger = pre[0x8623c],
        .opponent_size = pre[0x88518],
        .difficulty = {pre[0x8dc2c], pre[0x8dc2e], 0},
    };
    memcpy(&shared.difficulty.special_actor, pre + 0x88578, 4);
    memcpy(shared.selection_latch, pre + 0x87b78, 4);
    memcpy(f.output, pre + 0x87280, 14);
    ki_cpu_ai_reset_owners(&before.state, &shared, f.output);
    assert(!memcmp(&before.state, post + 0x89cc8, sizeof before.state));
    assert(!memcmp(f.output, post + 0x87280, 14));
    assert(!memcmp(&shared.difficulty.special_actor, post + 0x88578, 4));
    assert(!memcmp(shared.selection_latch, post + 0x87b78, 4));
    assert(shared.global_danger == post[0x8623c] && shared.opponent_size == post[0x88518]);
    assert(shared.difficulty.effective_level == post[0x8dc2c] &&
           shared.difficulty.adjustment == post[0x8dc2e]);
    /* Other ORIGINAL RAM differences can reflect broader reset stores or
     * asynchronous owners. They are outside this native projection/oracle. */
    puts("Original reset: canonical state 2368 bytes exact; native external canaries unchanged; "
         "broader reset unimplemented");
    free(pre);
    free(post);
}

int main(int argc, char **argv) {
    assert(argc == 1 || argc == 3);
    complete_clear_and_separate_initialize();
    shared_reset();
    if (argc == 3) {
        original_slice(argv[1], argv[2]);
    }
    puts("Projected state reset and separate hints initializer checks passed");
    return 0;
}
