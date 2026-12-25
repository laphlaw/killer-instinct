#include "core/render/palette_commands.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>

enum {
    INDEX,
    LOAD_BASE,
    PRE_BODY,
    PRE_SECONDARY,
    STATUS,
    POST_BODY,
    POST_SECONDARY,
    DESCRIPTOR,
    BODY_ADDRESS,
    SECONDARY_ADDRESS,
    PC,
    READ_ADDRESS,
    COMPLETED,
    OFFSET,
    SECTOR,
    SECTORS,
    PUBLICATION,
    PUBLICATION_PC,
    PUBLICATION_ADDRESS,
    PUBLICATION_VALUE,
    CALLS
};

typedef struct {
    uint32_t address, word, body, secondary, success;
} Observation;

typedef struct {
    uint32_t field[21];
    Observation observation[3];
} Golden;

typedef struct {
    KiPaletteAssetLoadSlots *slots;
    const Golden *golden;
    unsigned calls;
} Reader;

static KiPaletteAssetLoadSlots initial(const Golden *g) {
    return (KiPaletteAssetLoadSlots){g->field[PRE_BODY], g->field[PRE_SECONDARY]};
}

static void same(const KiPaletteAssetLoadSlots *a, const KiPaletteAssetLoadSlots *b) {
    assert(a->body_base_90100 == b->body_base_90100 &&
           a->secondary_base_90144 == b->secondary_base_90144);
}

static bool read32(void *context, uint32_t address, uint32_t *word) {
    Reader *r = context;
    assert(r && r->calls < r->golden->field[CALLS]);
    const Observation *o = &r->golden->observation[r->calls++];
    assert(address == o->address);
    assert(r->slots->body_base_90100 == o->body && r->slots->secondary_base_90144 == o->secondary);
    *word = o->success ? o->word : UINT32_C(0xf00dcafe);
    return o->success != 0;
}

static KiPaletteAssetLoadResult call(KiPaletteAssetLoadSlots *s, Reader *r) {
    return ki_palette_asset_load_projection(s, r->golden->field[INDEX], r->golden->field[LOAD_BASE],
                                            read32, r);
}

static void endpoint(const KiPaletteAssetLoadSlots *s, const KiPaletteAssetLoadResult *r,
                     const Golden *g) {
    assert(s->body_base_90100 == g->field[POST_BODY] &&
           s->secondary_base_90144 == g->field[POST_SECONDARY]);
    assert((unsigned)r->status == g->field[STATUS] && r->raw_asset_index == g->field[INDEX] &&
           r->load_base == g->field[LOAD_BASE]);
    assert(r->descriptor_address == g->field[DESCRIPTOR] &&
           r->body_slot_address == g->field[BODY_ADDRESS] &&
           r->secondary_slot_address == g->field[SECONDARY_ADDRESS]);
    assert(r->source_pc == g->field[PC] && r->read_address == g->field[READ_ADDRESS] &&
           r->completed_reads == g->field[COMPLETED]);
    assert(r->descriptor_offset == g->field[OFFSET] && r->sector == g->field[SECTOR] &&
           r->sectors == g->field[SECTORS]);
    assert((unsigned)r->last_publication == g->field[PUBLICATION] &&
           r->publication_pc == g->field[PUBLICATION_PC] &&
           r->publication_address == g->field[PUBLICATION_ADDRESS] &&
           r->publication_value == g->field[PUBLICATION_VALUE]);
}

static void one(const Golden *g) {
    struct {
        uint64_t before;
        KiPaletteAssetLoadSlots slots;
        uint64_t after;
    } guarded = {UINT64_C(0x0123456789abcdef), initial(g), UINT64_C(0xfedcba9876543210)};

    Reader r = {&guarded.slots, g, 0};
    KiPaletteAssetLoadResult d = call(&guarded.slots, &r);
    endpoint(&guarded.slots, &d, g);
    assert(r.calls == g->field[CALLS]);
    assert(guarded.before == UINT64_C(0x0123456789abcdef) &&
           guarded.after == UINT64_C(0xfedcba9876543210));
    /* Caller-owned restore/rebind only: this type has no product codec. */
    KiPaletteAssetLoadSlots restored = initial(g);
    Reader rr = {&restored, g, 0};
    d = call(&restored, &rr);
    endpoint(&restored, &d, g);
    assert(rr.calls == g->field[CALLS]);
}

static bool zero_read(void *context, uint32_t address, uint32_t *word) {
    assert(!context &&
           (address == 0x8800d874u || address == 0x8800d86cu || address == 0x8800d870u));
    *word = 0;
    return true;
}

static void missing(const Golden *first_fail, const Golden *zero) {
    KiPaletteAssetLoadSlots s = initial(first_fail), saved = s;
    Reader r = {&s, first_fail, 0};
    KiPaletteAssetLoadResult d = ki_palette_asset_load_projection(
        NULL, first_fail->field[INDEX], first_fail->field[LOAD_BASE], read32, &r);
    assert(d.status == KI_PALETTE_COMMAND_BAD_CONTEXT && !d.source_pc && !d.read_address &&
           !d.completed_reads && !r.calls);
    assert(d.last_publication == KI_PALETTE_ASSET_PUBLICATION_NONE && !d.publication_pc &&
           !d.publication_address && !d.publication_value && !d.descriptor_offset && !d.sector &&
           !d.sectors);
    same(&s, &saved);
    d = ki_palette_asset_load_projection(&s, first_fail->field[INDEX], first_fail->field[LOAD_BASE],
                                         NULL, NULL);
    endpoint(&s, &d, first_fail);
    assert(!r.calls);
    s = initial(zero);
    d = ki_palette_asset_load_projection(&s, 0, 0, zero_read, NULL);
    endpoint(&s, &d, zero);
}

static void interleave(const Golden *partial, const Golden *other, const Golden *complete) {
    KiPaletteAssetLoadSlots x = initial(partial), y = initial(other), pre = x;
    Reader rx = {&x, partial, 0}, ry = {&y, other, 0};
    KiPaletteAssetLoadResult d = call(&x, &rx);
    endpoint(&x, &d, partial);
    KiPaletteAssetLoadSlots stopped = x;
    d = call(&y, &ry);
    endpoint(&y, &d, other);
    same(&x, &stopped);
    KiPaletteAssetLoadSlots done = y;
    x = pre;
    rx = (Reader){&x, complete, 0};
    d = call(&x, &rx);
    endpoint(&x, &d, complete);
    assert(rx.calls == 3);
    same(&y, &done);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "r");
    assert(f);
    static Golden all[128];
    for (unsigned i = 0; i < 128; ++i) {
        Golden *g = &all[i];
        for (unsigned j = 0; j < 21; ++j) {
            assert(fscanf(f, "%" SCNx32, &g->field[j]) == 1);
        }
        assert(g->field[CALLS] > 0 && g->field[CALLS] <= 3);
        for (unsigned j = 0; j < g->field[CALLS]; ++j) {
            Observation *o = &g->observation[j];
            assert(fscanf(f, "%" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32,
                          &o->address, &o->word, &o->body, &o->secondary, &o->success) == 5);
        }
        one(g);
    }
    uint32_t trailing;
    assert(fscanf(f, "%" SCNx32, &trailing) == EOF);
    assert(!fclose(f));
    const Golden *first = NULL, *partial = NULL, *complete = NULL;
    for (unsigned i = 0; i < 110; ++i) {
        const Golden *g = &all[i];
        if (g->field[INDEX] == 7 && g->field[LOAD_BASE] == 0x88331000u) {
            if (g->field[PC] == 0x8800d850u) {
                first = g;
            }
            if (g->field[PC] == 0x8800d860u) {
                partial = g;
            }
            if (g->field[STATUS] == KI_PALETTE_COMMAND_COMPLETE) {
                complete = g;
            }
        }
    }
    assert(first && partial && complete);
    missing(first, &all[125]);
    interleave(partial, &all[126], complete);
    assert(all[117].field[INDEX] == 0x40000007u &&
           all[117].field[STATUS] == KI_PALETTE_COMMAND_COMPLETE);
    assert(all[124].field[INDEX] == 0xffffffffu && all[124].field[DESCRIPTOR] == 0x8800d860u);
    assert(all[125].field[SECTOR] == 0 && all[125].field[SECTORS] == 0 &&
           all[125].field[COMPLETED] == 3);
    assert(all[126].field[SECTOR] == 0xffffffffu && all[126].field[SECTORS] == 0x80000000u &&
           all[126].field[POST_SECONDARY] == 0x80000010u);
    assert(all[127].field[INDEX] == 11 && all[127].field[COMPLETED] == 0 &&
           all[127].field[STATUS] == KI_PALETTE_COMMAND_STOPPED);
    puts("palette asset load projection: 110 original + 18 synthetic cases, checked "
         "order/partial/NULL/poison/zero/highbits/wrap/restore/interleave PASS");
    return 0;
}
