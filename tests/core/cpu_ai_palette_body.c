#include "core/render/palette_commands.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>

enum {
    RAW,
    ROUTE,
    PRE_CACHE,
    PRE_ONE,
    PRE_49,
    STATUS,
    POST_CACHE,
    POST_ONE,
    POST_49,
    PC,
    ADDRESS,
    BASE_STATUS,
    BASE_GP,
    BASE_SELECTED,
    BASE_PC,
    BASE_ADDRESS,
    BASE_GROUPS,
    PUBLICATION,
    PUBLICATION_PC,
    PUBLICATION_ADDRESS,
    PUBLICATION_VALUE,
    TAIL_COUNT,
    READS
};

typedef struct {
    uint32_t address;
    uint64_t value;
    uint32_t cache, one, fortynine, success;
} Observation;

typedef struct {
    uint32_t field[23];
    KiPaletteTailPublication tail[2];
    Observation observation[34];
} Golden;

typedef struct {
    KiPaletteCommandState *state;
    const Golden *golden;
    unsigned calls;
} Reader;

static KiPaletteCommandState initial(const Golden *g) {
    return (KiPaletteCommandState){g->field[PRE_CACHE], (uint8_t)g->field[PRE_ONE],
                                   (uint8_t)g->field[PRE_49]};
}

static void same(const KiPaletteCommandState *a, const KiPaletteCommandState *b) {
    assert(a->source_cache_359c8 == b->source_cache_359c8 && a->scratch_01 == b->scratch_01 &&
           a->scratch_49 == b->scratch_49);
}

static bool read64(void *context, uint32_t address, uint64_t *value) {
    Reader *r = context;
    assert(r && r->calls < r->golden->field[READS]);
    const Observation *o = &r->golden->observation[r->calls++];
    assert(address == o->address);
    assert(r->state->source_cache_359c8 == o->cache && r->state->scratch_01 == o->one &&
           r->state->scratch_49 == o->fortynine);
    *value = o->success ? o->value : UINT64_C(0xf00ddeadbeefccaa);
    return o->success != 0;
}

static KiPaletteBodyResult call(KiPaletteCommandState *s, Reader *r) {
    return ki_palette_body_projection(s, (uint8_t)r->golden->field[RAW], read64, r);
}

static void endpoint(const KiPaletteCommandState *s, const KiPaletteBodyResult *r,
                     const Golden *g) {
    assert(s->source_cache_359c8 == g->field[POST_CACHE] && s->scratch_01 == g->field[POST_ONE] &&
           s->scratch_49 == g->field[POST_49]);
    assert((unsigned)r->status == g->field[STATUS] && r->body_palette == g->field[RAW] &&
           (unsigned)r->route == g->field[ROUTE]);
    assert(r->source_pc == g->field[PC] && r->read_address == g->field[ADDRESS]);
    const KiPaletteCommandResult *b = &r->base;
    assert((unsigned)b->status == g->field[BASE_STATUS] && b->raw_gp == g->field[BASE_GP] &&
           b->selected_source == g->field[BASE_SELECTED]);
    assert(b->source_pc == g->field[BASE_PC] && b->read_address == g->field[BASE_ADDRESS] &&
           b->completed_groups == g->field[BASE_GROUPS]);
    assert((unsigned)b->last_publication == g->field[PUBLICATION] &&
           b->publication_pc == g->field[PUBLICATION_PC] &&
           b->publication_address == g->field[PUBLICATION_ADDRESS] &&
           b->publication_value == g->field[PUBLICATION_VALUE]);
    assert(r->completed_tail == g->field[TAIL_COUNT]);
    for (unsigned i = 0; i < 2; ++i) {
        assert(r->tail[i].source_pc == g->tail[i].source_pc &&
               r->tail[i].destination_address == g->tail[i].destination_address &&
               r->tail[i].value == g->tail[i].value);
    }
}

static void one(const Golden *g) {
    struct {
        uint64_t before;
        KiPaletteCommandState state;
        uint64_t after;
    } guarded = {UINT64_C(0x0123456789abcdef), initial(g), UINT64_C(0xfedcba9876543210)};

    Reader r = {&guarded.state, g, 0};
    KiPaletteBodyResult d = call(&guarded.state, &r);
    endpoint(&guarded.state, &d, g);
    assert(r.calls == g->field[READS]);
    assert(guarded.before == UINT64_C(0x0123456789abcdef) &&
           guarded.after == UINT64_C(0xfedcba9876543210));
    /* Restore caller's authoritative preimage before rebind; no product codec. */
    KiPaletteCommandState restored = initial(g);
    Reader rebound = {&restored, g, 0};
    d = call(&restored, &rebound);
    endpoint(&restored, &d, g);
    assert(rebound.calls == g->field[READS]);
}

static void missing(const Golden *row_fail, const Golden *gray) {
    KiPaletteCommandState s = initial(row_fail), saved = s;
    Reader r = {&s, row_fail, 0};
    KiPaletteBodyResult d = ki_palette_body_projection(NULL, 128, read64, &r);
    assert(d.status == KI_PALETTE_COMMAND_BAD_CONTEXT &&
           d.base.status == KI_PALETTE_COMMAND_BAD_CONTEXT && d.route == KI_PALETTE_BODY_NONE &&
           !d.source_pc && !d.read_address && !d.completed_tail && !r.calls);
    assert(!d.base.selected_source && d.base.last_publication == KI_PALETTE_PUBLICATION_NONE &&
           !d.tail[0].source_pc && !d.tail[1].source_pc);
    same(&s, &saved);
    d = ki_palette_body_projection(&s, (uint8_t)row_fail->field[RAW], NULL, NULL);
    endpoint(&s, &d, row_fail);
    assert(!r.calls);
    s = initial(gray);
    d = ki_palette_body_projection(&s, 255, NULL, NULL);
    endpoint(&s, &d, gray);
    assert(!r.calls);
}

static void interleave(const Golden *stopped, const Golden *other, const Golden *complete) {
    KiPaletteCommandState x = initial(stopped), y = initial(other), pre = x;
    Reader rx = {&x, stopped, 0}, ry = {&y, other, 0};
    KiPaletteBodyResult d = call(&x, &rx);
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
    assert(rx.calls == complete->field[READS]);
    same(&y, &done);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "r");
    assert(f);
    static Golden all[535];
    unsigned total = 0;
    for (unsigned i = 0; i < 535; ++i) {
        Golden *g = &all[i];
        for (unsigned j = 0; j < 23; ++j) {
            assert(fscanf(f, "%" SCNx32, &g->field[j]) == 1);
        }
        assert(g->field[RAW] <= 255 && g->field[READS] <= 34 && g->field[TAIL_COUNT] <= 2);
        for (unsigned j = 0; j < g->field[TAIL_COUNT]; ++j) {
            assert(fscanf(f, "%" SCNx32 " %" SCNx32 " %" SCNx64, &g->tail[j].source_pc,
                          &g->tail[j].destination_address, &g->tail[j].value) == 3);
        }
        for (unsigned j = 0; j < g->field[READS]; ++j) {
            Observation *o = &g->observation[j];
            assert(fscanf(f, "%" SCNx32 " %" SCNx64 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32,
                          &o->address, &o->value, &o->cache, &o->one, &o->fortynine,
                          &o->success) == 6);
        }
        one(g);
        ++total;
    }
    uint32_t trailing;
    assert(fscanf(f, "%" SCNx32, &trailing) == EOF);
    assert(!fclose(f));
    const Golden *row_fail = NULL, *tail_partial = NULL, *gray = NULL;
    for (unsigned i = 0; i < total; ++i) {
        const Golden *g = &all[i];
        if (g->field[RAW] == 128 && g->field[BASE_STATUS] == KI_PALETTE_COMMAND_STOPPED &&
            g->field[BASE_GROUPS] == 0) {
            row_fail = g;
        }
        if (g->field[RAW] == 195 && g->field[PC] == 0x88001bf0u) {
            tail_partial = g;
        }
        if (g->field[RAW] == 255 && g->field[PRE_CACHE] == 0x81234567u) {
            gray = g;
        }
    }
    assert(row_fail && tail_partial && gray);
    missing(row_fail, gray);
    interleave(tail_partial, gray, &all[195]);
    assert(all[534].tail[0].value == UINT64_C(0xf00ddeadbeefccaa) &&
           all[534].tail[1].value == UINT64_C(0x8000000000000000));
    puts("palette body projection: 532 original endpoints + 3 synthetic payload cases, "
         "NULL/poison/zero/fullword, repeated reads, partial tail, restore/interleave PASS");
    return 0;
}
