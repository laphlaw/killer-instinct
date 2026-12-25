/* Retained controlled-TJ inputs, source-derived POST. Opaque original fields
 * were not captured and are explicit synthetic canaries; no Game type/layout. */
#include "core/ai/cpu_ai_initial.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t pc;
    uint8_t duration;
    unsigned reads;
} Reader;

static bool read_byte(void *p, uint32_t a, uint8_t *v) {
    Reader *r = p;
    assert(r->reads < 2 && a == r->pc + r->reads);
    *v = r->reads++ ? r->duration : 5;
    return true;
}

static bool random_poison(void *p, uint32_t *v) {
    (void)p;
    (void)v;
    assert(0 && "unreached RNG");
    return false;
}

static bool actor_poison(void *p, unsigned slot, uint8_t offset, uint8_t *v) {
    (void)p;
    (void)slot;
    (void)offset;
    (void)v;
    assert(0 && "unreached actor borrow");
    return false;
}

static void bytes(const char *s, uint8_t *b) {
    assert(strlen(s) == 64);
    for (unsigned i = 0; i < 32; ++i) {
        unsigned v;
        assert(sscanf(s + i * 2, "%2x", &v) == 1);
        b[i] = (uint8_t)v;
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "r");
    assert(f);
    char label[64];
    unsigned cases;
    assert(fscanf(f, "%63s %u", label, &cases) == 2 && !strcmp(label, "CPU_AI_TJ_WAIT_INPUTS_V1") &&
           cases == 38);
    for (unsigned i = 0; i < cases; ++i) {
        uint32_t clock, pc;
        unsigned slot, duration;
        char pre[65], post[65];
        assert(fscanf(f, "%" SCNx32 " %u %" SCNx32 " %u %64s %64s", &clock, &slot, &pc, &duration,
                      pre, post) == 6);
        assert(slot == 0 && duration <= 255);
        (void)clock;
        KiCpuAiVmRecord record;
        uint8_t expected[32];
        bytes(pre, record.bytes);
        bytes(post, expected);
        KiCpuAiVmActor actors[2], before[2];
        memset(actors, (i & 1) ? 0x55 : 0xaa, sizeof(actors));
        actors[0].character = 2;
        actors[1].character = 8;
        memcpy(before, actors, sizeof(actors));
        Reader reader = {pc, (uint8_t)duration, 0};
        KiCpuAiVmDirectContext vm = {.record = &record,
                                     .actors = actors,
                                     .self_slot = slot,
                                     .read_byte = read_byte,
                                     .read_context = &reader,
                                     .random_checked = random_poison};
        KiCpuAiInitialContext ctx = {.vm = &vm,
                                     .opponent_size = (i & 1) ? 255 : 0,
                                     .level = (i & 1) ? 255 : 0,
                                     .read_actor_byte = actor_poison};
        KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&ctx, pc);
        assert(r.status == KI_CPU_AI_INITIAL_TIMED_READY && r.source_address == 0x8800f3c8u &&
               !r.read_address && r.next_pc == pc + 2 && reader.reads == 2);
        assert(!memcmp(record.bytes, expected, 32) && !memcmp(actors, before, sizeof(actors)));
    }
    assert(fscanf(f, "%63s", label) == EOF && !ferror(f));
    assert(!fclose(f));
    puts("PASS controlled_TJ 19observed_wait_inputs x2synthetic_canaries source_derived_POST "
         "no_actor_size_RNG_reads");
    return 0;
}
