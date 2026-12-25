#include "core/render/palette_commands.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>

enum {
    MODE,
    PRE_ROOT,
    STATUS,
    POST_ROOT,
    TABLE_ADDRESS,
    DESCRIPTOR,
    COUNT,
    PC,
    READ_ADDRESS,
    COMPLETED,
    PUBLISHED,
    PUB_PC,
    PUB_ADDRESS,
    PUB_VALUE,
    CALLS
};

typedef struct {
    uint32_t address, word, root, success;
} Observation;

typedef struct {
    uint32_t field[15];
    Observation observation[2];
} Golden;

typedef struct {
    KiPaletteSceneRoot *owner;
    const Golden *golden;
    unsigned calls;
} Reader;

static bool read32(void *context, uint32_t address, uint32_t *word) {
    Reader *r = context;
    assert(r && r->calls < r->golden->field[CALLS]);
    const Observation *o = &r->golden->observation[r->calls++];
    assert(address == o->address && r->owner->scene_root_9013c == o->root);
    *word = o->success ? o->word : UINT32_C(0xf00dcafe);
    return o->success != 0;
}

static KiPaletteSceneResult call(KiPaletteSceneRoot *s, Reader *r) {
    return ki_palette_scene_root_projection(s, (uint8_t)r->golden->field[MODE], read32, r);
}

static void endpoint(const KiPaletteSceneRoot *s, const KiPaletteSceneResult *r, const Golden *g) {
    assert(s->scene_root_9013c == g->field[POST_ROOT]);
    assert((unsigned)r->status == g->field[STATUS] && r->stage == g->field[MODE]);
    assert(r->table_address == g->field[TABLE_ADDRESS] &&
           r->selected_descriptor == g->field[DESCRIPTOR] && r->actor_count == g->field[COUNT]);
    assert(r->source_pc == g->field[PC] && r->read_address == g->field[READ_ADDRESS] &&
           r->completed_reads == g->field[COMPLETED]);
    assert((unsigned)r->published_root == g->field[PUBLISHED] &&
           r->publication_pc == g->field[PUB_PC] &&
           r->publication_address == g->field[PUB_ADDRESS] &&
           r->publication_value == g->field[PUB_VALUE]);
}

static void one(const Golden *g) {
    struct {
        uint64_t before;
        KiPaletteSceneRoot owner;
        uint64_t after;
    } guarded = {UINT64_C(0x0123456789abcdef), {g->field[PRE_ROOT]}, UINT64_C(0xfedcba9876543210)};

    Reader r = {&guarded.owner, g, 0};
    KiPaletteSceneResult d = call(&guarded.owner, &r);
    endpoint(&guarded.owner, &d, g);
    assert(r.calls == g->field[CALLS]);
    assert(guarded.before == UINT64_C(0x0123456789abcdef) &&
           guarded.after == UINT64_C(0xfedcba9876543210));
    /* Standalone caller-owned preimage restore/rebind, not Game codec. */
    KiPaletteSceneRoot restored = {g->field[PRE_ROOT]};
    Reader rr = {&restored, g, 0};
    d = call(&restored, &rr);
    endpoint(&restored, &d, g);
    assert(rr.calls == g->field[CALLS]);
}

static bool zero_read(void *context, uint32_t address, uint32_t *word) {
    assert(!context && (address == 0x8800e888u || address == 4u));
    *word = 0;
    return true;
}

static void missing(const Golden *first_failure, const Golden *zero) {
    KiPaletteSceneRoot s = {first_failure->field[PRE_ROOT]};
    Reader r = {&s, first_failure, 0};
    KiPaletteSceneResult d =
        ki_palette_scene_root_projection(NULL, (uint8_t)first_failure->field[MODE], read32, &r);
    assert(d.status == KI_PALETTE_COMMAND_BAD_CONTEXT && !r.calls && !d.source_pc &&
           !d.read_address && !d.completed_reads);
    assert(!d.selected_descriptor && !d.actor_count && !d.published_root && !d.publication_pc &&
           !d.publication_address && !d.publication_value);
    assert(d.stage == first_failure->field[MODE] &&
           d.table_address == first_failure->field[TABLE_ADDRESS]);
    d = ki_palette_scene_root_projection(&s, (uint8_t)first_failure->field[MODE], NULL, NULL);
    endpoint(&s, &d, first_failure);
    assert(!r.calls);
    s = (KiPaletteSceneRoot){zero->field[PRE_ROOT]};
    d = ki_palette_scene_root_projection(&s, (uint8_t)zero->field[MODE], zero_read, NULL);
    endpoint(&s, &d, zero);
}

static void interleave(const Golden *partial, const Golden *other, const Golden *complete) {
    KiPaletteSceneRoot x = {partial->field[PRE_ROOT]}, y = {other->field[PRE_ROOT]}, pre = x;
    Reader rx = {&x, partial, 0}, ry = {&y, other, 0};
    KiPaletteSceneResult d = call(&x, &rx);
    endpoint(&x, &d, partial);
    KiPaletteSceneRoot stopped = x;
    d = call(&y, &ry);
    endpoint(&y, &d, other);
    assert(x.scene_root_9013c == stopped.scene_root_9013c);
    KiPaletteSceneRoot done = y;
    x = pre;
    rx = (Reader){&x, complete, 0};
    d = call(&x, &rx);
    endpoint(&x, &d, complete);
    assert(rx.calls == 2 && y.scene_root_9013c == done.scene_root_9013c);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "r");
    assert(f);
    static Golden all[210];
    for (unsigned i = 0; i < 210; ++i) {
        Golden *g = &all[i];
        for (unsigned j = 0; j < 15; ++j) {
            assert(fscanf(f, "%" SCNx32, &g->field[j]) == 1);
        }
        assert(g->field[MODE] <= 255 && g->field[CALLS] > 0 && g->field[CALLS] <= 2);
        for (unsigned j = 0; j < g->field[CALLS]; ++j) {
            Observation *o = &g->observation[j];
            assert(fscanf(f, "%" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32, &o->address, &o->word,
                          &o->root, &o->success) == 4);
        }
        one(g);
    }
    uint32_t trailing;
    assert(fscanf(f, "%" SCNx32, &trailing) == EOF);
    assert(!fclose(f));
    missing(&all[1], &all[192]);
    interleave(&all[2], &all[195], &all[0]);
    assert(all[24].field[COUNT] == 2 && all[24].field[POST_ROOT] == 0 && !all[24].field[PUBLISHED]);
    assert(all[195].field[MODE] == 255 && all[195].field[DESCRIPTOR] == 0x80000000u &&
           all[195].field[COUNT] == 2);
    assert(all[198].field[DESCRIPTOR] == 0xfffffffcu && all[198].field[READ_ADDRESS] == 0 &&
           all[198].field[COUNT] == 0xffffffffu);
    assert(all[201].field[COUNT] == 0x80000000u && all[201].field[PUBLISHED]);
    for (unsigned i = 207; i < 210; ++i) {
        assert(all[i].field[COMPLETED] == 1 && all[i].field[CALLS] == 1 &&
               all[i].field[PC] == 0x8800e78cu && (all[i].field[READ_ADDRESS] & 3u));
    }
    puts("palette scene projection: 192 original-eligible + 15 synthetic aligned + 3 alignment "
         "stops; checked "
         "order/preserve/NULL/poison/zero/highbits/wrap/unclamped/restore/interleave PASS");
    return 0;
}
