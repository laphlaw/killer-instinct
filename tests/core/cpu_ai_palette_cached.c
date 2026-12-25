#include "core/render/palette_commands.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

enum {
    KIND,
    GP,
    TABLE,
    SOURCE,
    PRE_CACHE,
    PRE_ONE,
    PRE_49,
    FAIL,
    STATUS,
    POST_CACHE,
    POST_ONE,
    POST_49,
    SELECTED,
    PC,
    ADDRESS,
    GROUPS,
    PUBLICATION,
    PUBLICATION_PC,
    PUBLICATION_ADDRESS,
    PUBLICATION_VALUE,
    CALLS
};

typedef struct {
    uint32_t value[7];
} Observation;

typedef struct {
    uint32_t value[21];
    Observation observation[66];
} Golden;

typedef struct {
    KiPaletteCommandState *state;
    const Golden *golden;
    unsigned calls;
} Reader;

static KiPaletteCommandState initial(const Golden *g) {
    return (KiPaletteCommandState){g->value[PRE_CACHE], (uint8_t)g->value[PRE_ONE],
                                   (uint8_t)g->value[PRE_49]};
}

static void same(const KiPaletteCommandState *a, const KiPaletteCommandState *b) {
    assert(a->source_cache_359c8 == b->source_cache_359c8 && a->scratch_01 == b->scratch_01 &&
           a->scratch_49 == b->scratch_49);
}

static const Observation *observe(Reader *r, unsigned kind, uint32_t address) {
    assert(r->calls < r->golden->value[CALLS]);
    const Observation *o = &r->golden->observation[r->calls++];
    assert(o->value[0] == kind && o->value[1] == address);
    assert(r->state->source_cache_359c8 == o->value[3] && r->state->scratch_01 == o->value[4] &&
           r->state->scratch_49 == o->value[5]);
    return o;
}

static bool read_base(void *context, uint32_t *value) {
    const Observation *o = observe(context, 0, 0x880359dcu);
    *value = o->value[6] ? o->value[2] : 0xdeadc0deu;
    return o->value[6] != 0;
}

static bool read32(void *context, uint32_t address, uint32_t *value) {
    Reader *r = context;
    assert(r->calls < r->golden->value[CALLS]);
    unsigned kind = r->golden->observation[r->calls].value[0];
    assert(kind == 1 || kind == 2);
    const Observation *o = observe(r, kind, address);
    *value = o->value[6] ? o->value[2] : 0xfeedccabu;
    return o->value[6] != 0;
}

static void endpoint(const KiPaletteCommandState *s, const KiPaletteCommandResult *d,
                     const Golden *g) {
    assert(s->source_cache_359c8 == g->value[POST_CACHE] && s->scratch_01 == g->value[POST_ONE] &&
           s->scratch_49 == g->value[POST_49]);
    assert((unsigned)d->status == g->value[STATUS] && d->raw_gp == g->value[GP]);
    assert(d->selected_source == g->value[SELECTED] && d->source_pc == g->value[PC] &&
           d->read_address == g->value[ADDRESS]);
    assert(d->completed_groups == g->value[GROUPS] &&
           (unsigned)d->last_publication == g->value[PUBLICATION]);
    assert(d->publication_pc == g->value[PUBLICATION_PC] &&
           d->publication_address == g->value[PUBLICATION_ADDRESS] &&
           d->publication_value == g->value[PUBLICATION_VALUE]);
}

static KiPaletteCommandResult call(KiPaletteCommandState *s, Reader *r) {
    const Golden *g = r->golden;
    if (g->value[KIND] == 1) {
        return ki_palette_copy_pointer_projection(s, g->value[GP], read32, r);
    }
    if (g->value[KIND] == 2) {
        return ki_palette_copy_table_projection(s, g->value[GP], read_base, r, read32, r);
    }
    assert(g->value[KIND] == 3);
    return ki_palette_gray_projection(s);
}

static void one(const Golden *g) {
    struct {
        uint64_t before;
        KiPaletteCommandState state;
        uint64_t after;
    } guarded = {UINT64_C(0x0123456789abcdef), initial(g), UINT64_C(0xfedcba9876543210)};

    Reader r = {&guarded.state, g, 0};
    KiPaletteCommandResult d = call(&guarded.state, &r);
    endpoint(&guarded.state, &d, g);
    assert(r.calls == g->value[CALLS]);
    assert(guarded.before == UINT64_C(0x0123456789abcdef) &&
           guarded.after == UINT64_C(0xfedcba9876543210));
    /* Restore caller-owned preimage; no product codec or implicit partial retry. */
    KiPaletteCommandState restored = initial(g);
    Reader rr = {&restored, g, 0};
    d = call(&restored, &rr);
    endpoint(&restored, &d, g);
    assert(rr.calls == g->value[CALLS]);
}

static void missing(const Golden *direct_fail, const Golden *direct_hit,
                    const Golden *table_base_fail, const Golden *table_cell_fail) {
    KiPaletteCommandState s = initial(direct_fail);
    Reader r = {&s, direct_fail, 0};
    KiPaletteCommandResult d =
        ki_palette_copy_pointer_projection(&s, direct_fail->value[GP], NULL, &r);
    endpoint(&s, &d, direct_fail);
    assert(!r.calls);
    s = initial(direct_hit);
    r = (Reader){&s, direct_hit, 0};
    d = ki_palette_copy_pointer_projection(&s, direct_hit->value[GP], NULL, NULL);
    endpoint(&s, &d, direct_hit);
    assert(!r.calls);
    s = initial(table_base_fail);
    r = (Reader){&s, table_base_fail, 0};
    d = ki_palette_copy_table_projection(&s, table_base_fail->value[GP], NULL, NULL, read32, &r);
    endpoint(&s, &d, table_base_fail);
    assert(!r.calls);
    s = initial(table_cell_fail);
    r = (Reader){&s, table_cell_fail, 0};
    d = ki_palette_copy_table_projection(&s, table_cell_fail->value[GP], read_base, &r, NULL, NULL);
    endpoint(&s, &d, table_cell_fail);
    assert(r.calls == 1);
    KiPaletteCommandState saved = s;
    d = ki_palette_copy_pointer_projection(NULL, 0, read32, &r);
    assert(d.status == KI_PALETTE_COMMAND_BAD_CONTEXT &&
           d.last_publication == KI_PALETTE_PUBLICATION_NONE && !d.source_pc);
    d = ki_palette_copy_table_projection(NULL, 0, read_base, &r, read32, &r);
    assert(d.status == KI_PALETTE_COMMAND_BAD_CONTEXT &&
           d.last_publication == KI_PALETTE_PUBLICATION_NONE && !d.source_pc);
    d = ki_palette_gray_projection(NULL);
    assert(d.status == KI_PALETTE_COMMAND_BAD_CONTEXT &&
           d.last_publication == KI_PALETTE_PUBLICATION_NONE && !d.source_pc);
    same(&s, &saved);
    assert(r.calls == 1);
}

static void interleave(const Golden *stopped, const Golden *complete, const Golden *other) {
    KiPaletteCommandState x = initial(stopped), y = initial(other), pre = initial(stopped);
    Reader rx = {&x, stopped, 0}, ry = {&y, other, 0};
    KiPaletteCommandResult d = call(&x, &rx);
    endpoint(&x, &d, stopped);
    KiPaletteCommandState partial = x;
    d = call(&y, &ry);
    endpoint(&y, &d, other);
    same(&x, &partial);
    KiPaletteCommandState done = y;
    x = pre;
    rx = (Reader){&x, complete, 0};
    d = call(&x, &rx);
    endpoint(&x, &d, complete);
    same(&y, &done);
}

typedef struct {
    const Golden *g;
    unsigned calls;
} Words64;

static bool read64(void *context, uint32_t address, uint64_t *value) {
    Words64 *w = context;
    assert(w->calls < 32);
    unsigned i = w->calls++ * 2;
    assert(address == w->g->observation[i].value[1]);
    *value = (uint64_t)w->g->observation[i].value[2] |
             ((uint64_t)w->g->observation[i + 1].value[2] << 32);
    return true;
}

static void composition(const Golden *row, const Golden *direct_hit, const Golden *table_hit) {
    KiPaletteCommandState s = initial(row);
    Words64 w = {row, 0};
    KiPaletteCommandResult d = ki_palette_copy_row_projection(&s, 74, read64, &w);
    assert(d.status == KI_PALETTE_COMMAND_COMPLETE && w.calls == 32 &&
           s.source_cache_359c8 == 0x88094b00 && s.scratch_01 == 0 && s.scratch_49 == 0x17);
    d = ki_palette_gray_projection(&s);
    assert(d.status == KI_PALETTE_COMMAND_COMPLETE && s.source_cache_359c8 == 0x88094b00 &&
           s.scratch_01 == 0 && s.scratch_49 == 0x52);
    KiPaletteCommandState checkpoint = s;
    Reader r = {&s, direct_hit, 0};
    d = call(&s, &r);
    endpoint(&s, &d, direct_hit);
    assert(!r.calls);
    same(&s, &checkpoint);
    r = (Reader){&s, table_hit, 0};
    d = call(&s, &r);
    endpoint(&s, &d, table_hit);
    assert(r.calls == 2);
    same(&s, &checkpoint);
    /* An explicitly owned checkpoint preserves gray even though cache names HUD74. */
    KiPaletteCommandState restored = checkpoint;
    r = (Reader){&restored, table_hit, 0};
    d = call(&restored, &r);
    endpoint(&restored, &d, table_hit);
    same(&restored, &checkpoint);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "r");
    assert(f);
    Golden direct_fail = {0}, direct_hit = {0}, base_fail = {0}, cell_fail = {0}, complete = {0},
           other = {0}, partial = {0}, table_hit = {0};
    unsigned total = 0;
    for (;;) {
        Golden g = {0};
        int n = fscanf(f, "%" SCNx32, &g.value[0]);
        if (n == EOF) {
            break;
        }
        assert(n == 1);
        for (unsigned i = 1; i < 21; ++i) {
            assert(fscanf(f, "%" SCNx32, &g.value[i]) == 1);
        }
        assert(g.value[CALLS] <= 66);
        for (unsigned i = 0; i < g.value[CALLS]; ++i) {
            for (unsigned k = 0; k < 7; ++k) {
                assert(fscanf(f, "%" SCNx32, &g.observation[i].value[k]) == 1);
            }
        }
        one(&g);
        ++total;
        if (g.value[KIND] == 1 && g.value[GP] == 0x88094b04 && g.value[PRE_CACHE] == 0xd00df00d &&
            g.value[FAIL] == 0) {
            direct_fail = g;
        }
        if (g.value[KIND] == 1 && g.value[GP] == 0x88094b04 && g.value[PRE_CACHE] == 0x88094b00 &&
            g.value[FAIL] == 64) {
            direct_hit = g;
        }
        if (g.value[KIND] == 1 && g.value[GP] == 0x88094b00 && g.value[PRE_CACHE] == 0xd00df00d &&
            g.value[FAIL] == 64) {
            complete = g;
        }
        if (g.value[KIND] == 1 && g.value[GP] == 0x88094b00 && g.value[PRE_CACHE] == 0xd00df00d &&
            g.value[FAIL] == 18) {
            partial = g;
        }
        if (g.value[KIND] == 1 && g.value[GP] == 0x88090104 && g.value[FAIL] == 64) {
            other = g;
        }
        if (g.value[KIND] == 2 && g.value[GP] == 2 && g.value[TABLE] == 0x880a0000 &&
            g.value[SOURCE] == 0x88094b00 && g.value[PRE_CACHE] == 0xd00df00d &&
            g.value[FAIL] == 0) {
            base_fail = g;
        }
        if (g.value[KIND] == 2 && g.value[GP] == 2 && g.value[TABLE] == 0x880a0000 &&
            g.value[SOURCE] == 0x88094b00 && g.value[PRE_CACHE] == 0xd00df00d &&
            g.value[FAIL] == 1) {
            cell_fail = g;
        }
        if (g.value[KIND] == 2 && g.value[GP] == 2 && g.value[TABLE] == 0x880a0000 &&
            g.value[SOURCE] == 0x88094b00 && g.value[PRE_CACHE] == 0x88094b00 &&
            g.value[FAIL] == 66) {
            table_hit = g;
        }
    }
    assert(feof(f) && !fclose(f) && total == 1649);
    assert(direct_fail.value[KIND] && direct_hit.value[KIND] && base_fail.value[KIND] &&
           cell_fail.value[KIND] && complete.value[KIND] && other.value[KIND] &&
           partial.value[KIND] && table_hit.value[KIND]);
    missing(&direct_fail, &direct_hit, &base_fail, &cell_fail);
    interleave(&partial, &complete, &other);
    composition(&complete, &direct_hit, &table_hit);
    puts(
        "PALETTE cached1649 original-word/prefix contexts; all64 failures; callback owner/order; "
        "NULL reached reads; aligned+4 unmaskedtable; supportstop/interleave/graycomposition PASS");
    puts("PALETTE unused projections only; no Game/codec/source schedule/reset/hardwaretrap claim");
    return 0;
}
