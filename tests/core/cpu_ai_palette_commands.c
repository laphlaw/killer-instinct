#include "core/render/palette_commands.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t gp, source, fail, cache, one, fortynine, kind, publication_pc;
    uint32_t publication_address, publication_value, groups, pc, address;
    uint64_t words[32];
} Golden;

typedef struct {
    KiPaletteCommandState *state;
    const Golden *family;
    unsigned calls, fail;
} Reader;

static void owners(const KiPaletteCommandState *s, const Golden *g) {
    assert(s->source_cache_359c8 == g->cache);
    assert(s->scratch_01 == g->one && s->scratch_49 == g->fortynine);
}

static bool read64(void *context, uint32_t address, uint64_t *value) {
    Reader *r = context;
    assert(r->calls < 32);
    unsigned group = r->calls++;
    /* The failed-read oracle endpoint is also the exact pre-read owner state. */
    owners(r->state, &r->family[group]);
    assert(address == r->family[group].address);
    if (group == r->fail) {
        *value = UINT64_C(0xf00ddeadbeefccaa);
        return false;
    }
    *value = r->family[0].words[group];
    return true;
}

static KiPaletteCommandState preimage(void) {
    return (KiPaletteCommandState){UINT32_C(0xdeadbeef), 0xa6, 0xb7};
}

static void result(const KiPaletteCommandResult *r, const Golden *g) {
    assert(r->status == (g->fail < 32 ? KI_PALETTE_COMMAND_STOPPED : KI_PALETTE_COMMAND_COMPLETE));
    assert(r->raw_gp == g->gp && r->selected_source == g->source);
    assert(r->source_pc == g->pc && r->read_address == g->address);
    assert(r->completed_groups == g->groups);
    assert((unsigned)r->last_publication == g->kind && r->publication_pc == g->publication_pc);
    assert(r->publication_address == g->publication_address &&
           r->publication_value == g->publication_value);
}

static KiPaletteCommandResult call(KiPaletteCommandState *s, Reader *r) {
    return ki_palette_copy_row_projection(s, r->family[0].gp, read64, r);
}

static void family(const Golden *g) {
    for (unsigned stop = 0; stop <= 32; ++stop) {
        struct {
            uint64_t before;
            KiPaletteCommandState state;
            uint64_t after;
        } guarded = {UINT64_C(0x0123456789abcdef), preimage(), UINT64_C(0xfedcba9876543210)};

        Reader r = {&guarded.state, g, 0, stop};
        KiPaletteCommandResult d = call(&guarded.state, &r);
        result(&d, &g[stop]);
        owners(&guarded.state, &g[stop]);
        assert(r.calls == (stop < 32 ? stop + 1 : 32));
        assert(guarded.before == UINT64_C(0x0123456789abcdef) &&
               guarded.after == UINT64_C(0xfedcba9876543210));
        /* Caller restores its owned checkpoint before rebind/retry; no codec/API claim. */
        KiPaletteCommandState restored = preimage();
        Reader rebound = {&restored, g, 0, 32};
        d = call(&restored, &rebound);
        result(&d, &g[32]);
        owners(&restored, &g[32]);
        assert(rebound.calls == 32);
    }
}

static void interleave(const Golden *a, const Golden *b) {
    KiPaletteCommandState x = preimage(), y = preimage();
    Reader rx = {&x, a, 0, 9}, ry = {&y, b, 0, 32};
    KiPaletteCommandResult d = call(&x, &rx);
    result(&d, &a[9]);
    KiPaletteCommandState stopped = x;
    d = call(&y, &ry);
    result(&d, &b[32]);
    owners(&x, &a[9]);
    assert(x.source_cache_359c8 == stopped.source_cache_359c8 &&
           x.scratch_01 == stopped.scratch_01 && x.scratch_49 == stopped.scratch_49);
    x = preimage();
    rx = (Reader){&x, a, 0, 32};
    d = call(&x, &rx);
    result(&d, &a[32]);
    owners(&y, &b[32]);
    y = preimage();
    ry = (Reader){&y, b, 0, 0};
    d = call(&y, &ry);
    result(&d, &b[0]);
    owners(&x, &a[32]);
}

static void bad_context(const Golden *g) {
    KiPaletteCommandState s = preimage(), saved = s;
    Reader r = {&s, g, 0, 32};
    KiPaletteCommandResult d = ki_palette_copy_row_projection(NULL, 74, read64, &r);
    assert(d.status == KI_PALETTE_COMMAND_BAD_CONTEXT && !d.completed_groups &&
           d.last_publication == KI_PALETTE_PUBLICATION_NONE && !d.source_pc && !r.calls);
    assert(s.source_cache_359c8 == saved.source_cache_359c8 && s.scratch_01 == saved.scratch_01 &&
           s.scratch_49 == saved.scratch_49);
    d = ki_palette_copy_row_projection(&s, 74, NULL, &r);
    result(&d, &g[0]);
    owners(&s, &g[0]);
    assert(!r.calls && s.scratch_01 == saved.scratch_01 && s.scratch_49 == saved.scratch_49);
}

static bool zero_read(void *context, uint32_t address, uint64_t *value) {
    assert(!context && address >= 0x88094b00u && address <= 0x88094bf8u && !(address & 7));
    *value = 0;
    return true;
}

static void zero_preimage(const Golden *g) {
    KiPaletteCommandState s = {0};
    KiPaletteCommandResult d = ki_palette_copy_row_projection(&s, 74, zero_read, NULL);
    result(&d, &g[32]);
    owners(&s, &g[32]);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "r");
    assert(f);
    Golden all[12][33];
    unsigned total = 0;
    for (unsigned n = 0; n < 12; ++n) {
        for (unsigned k = 0; k <= 32; ++k) {
            Golden *g = &all[n][k];
            assert(fscanf(f,
                          "%" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32
                          " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32
                          " %" SCNx32,
                          &g->gp, &g->source, &g->fail, &g->cache, &g->one, &g->fortynine, &g->kind,
                          &g->publication_pc, &g->publication_address, &g->publication_value,
                          &g->groups, &g->pc, &g->address) == 13);
            for (unsigned i = 0; i < 32; ++i) {
                assert(fscanf(f, "%" SCNx64, &g->words[i]) == 1);
            }
            assert(g->fail == k);
            if (k) {
                assert(g->gp == all[n][0].gp && g->source == all[n][0].source &&
                       !memcmp(g->words, all[n][0].words, sizeof g->words));
            }
            ++total;
        }
    }
    unsigned extra;
    assert(fscanf(f, "%x", &extra) == EOF && feof(f));
    assert(!fclose(f));
    for (unsigned n = 0; n < 12; ++n) {
        family(all[n]);
    }
    interleave(all[0], all[5]);
    interleave(all[6], all[7]);
    interleave(all[10], all[11]);
    bad_context(all[5]);
    zero_preimage(all[6]);
    assert(total == 396);
    puts("PALETTE 396 original-word contexts; all32 failures, callback phase, "
         "poison/zero/fullword, arithmetic-wrap probes, interleave/owned-checkpoint rebind PASS");
    puts("PALETTE unused owner projection only; no Game/codec/schedule/renderer/nativeAI "
         "acceptance");
    return 0;
}
