#include "core/render/palette_commands.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>

enum {
    PRE_MODE,
    PRE_VARIANT,
    PRE_BYTE,
    PRE_SECTOR,
    PRE_DESTINATION,
    PRE_REMAINING,
    STATUS,
    POST_MODE,
    POST_VARIANT,
    POST_BYTE,
    POST_SECTOR,
    POST_DESTINATION,
    POST_REMAINING,
    INCOMING,
    DESCRIPTOR,
    PC,
    READ_ADDRESS,
    COMPLETED,
    META_BYTE,
    META_COUNT,
    META_SECTOR,
    META_DESTINATION,
    REQUEST,
    PUBLICATION,
    PUB_PC,
    PUB_ADDRESS,
    PUB_VALUE,
    PUB_WIDTH,
    CALLS
};

typedef struct {
    uint32_t width, address, word, success, mode, variant, byte, sector, destination, remaining;
} Observation;

typedef struct {
    uint32_t field[29];
    Observation observation[4];
} Golden;

typedef struct {
    KiPaletteSceneInitState *state;
    const Golden *golden;
    unsigned calls;
} Reader;

static KiPaletteSceneInitState initial(const Golden *g) {
    return (KiPaletteSceneInitState){
        g->field[PRE_MODE],
        (uint8_t)g->field[PRE_VARIANT],
        (uint8_t)g->field[PRE_BYTE],
        {g->field[PRE_SECTOR], g->field[PRE_DESTINATION], g->field[PRE_REMAINING]}};
}

static void same(const KiPaletteSceneInitState *x, const KiPaletteSceneInitState *y) {
    assert(x->stage_word == y->stage_word && x->variant == y->variant &&
           x->metadata_byte == y->metadata_byte);
    assert(x->pending.next_sector == y->pending.next_sector &&
           x->pending.next_destination == y->pending.next_destination &&
           x->pending.remaining_sectors == y->pending.remaining_sectors);
}

static const Observation *observe(Reader *r, uint32_t address, unsigned width) {
    assert(r && r->calls < r->golden->field[CALLS]);
    const Observation *o = &r->golden->observation[r->calls++];
    assert(address == o->address && width == o->width);
    assert(r->state->stage_word == o->mode && r->state->variant == o->variant &&
           r->state->metadata_byte == o->byte);
    assert(r->state->pending.next_sector == o->sector &&
           r->state->pending.next_destination == o->destination &&
           r->state->pending.remaining_sectors == o->remaining);
    return o;
}

static bool read8(void *context, uint32_t address, uint8_t *value) {
    const Observation *o = observe(context, address, 1);
    *value = o->success ? (uint8_t)o->word : 0xeeu;
    return o->success != 0;
}

static bool read32(void *context, uint32_t address, uint32_t *value) {
    const Observation *o = observe(context, address, 4);
    *value = o->success ? o->word : 0xf00dcafeu;
    return o->success != 0;
}

static KiPaletteSceneInitResult call(KiPaletteSceneInitState *s, Reader *r) {
    return ki_palette_scene_init_projection(s, read8, read32, r);
}

static void endpoint(const KiPaletteSceneInitState *s, const KiPaletteSceneInitResult *r,
                     const Golden *g) {
    assert(s->stage_word == g->field[POST_MODE] && s->variant == g->field[POST_VARIANT] &&
           s->metadata_byte == g->field[POST_BYTE]);
    assert(s->pending.next_sector == g->field[POST_SECTOR] &&
           s->pending.next_destination == g->field[POST_DESTINATION] &&
           s->pending.remaining_sectors == g->field[POST_REMAINING]);
    assert((unsigned)r->status == g->field[STATUS] && r->incoming_stage == g->field[INCOMING] &&
           r->descriptor_address == g->field[DESCRIPTOR]);
    assert(r->source_pc == g->field[PC] && r->read_address == g->field[READ_ADDRESS] &&
           r->completed_reads == g->field[COMPLETED]);
    assert(r->metadata_byte == g->field[META_BYTE] && r->metadata_count == g->field[META_COUNT] &&
           r->metadata_sector == g->field[META_SECTOR] &&
           r->metadata_destination == g->field[META_DESTINATION] &&
           r->requested_limit == g->field[REQUEST]);
    assert(
        (unsigned)r->last_publication == g->field[PUBLICATION] &&
        r->publication_pc == g->field[PUB_PC] && r->publication_address == g->field[PUB_ADDRESS] &&
        r->publication_value == g->field[PUB_VALUE] && r->publication_width == g->field[PUB_WIDTH]);
}

static void one(const Golden *g) {
    struct {
        uint32_t before;
        KiPaletteSceneInitState state;
        uint32_t after;
    } guarded = {0x01234567u, initial(g), 0xfedcba98u};

    Reader rr = {&guarded.state, g, 0};
    KiPaletteSceneInitResult r = call(&guarded.state, &rr);
    endpoint(&guarded.state, &r, g);
    assert(rr.calls == g->field[CALLS]);
    assert(guarded.before == 0x01234567u && guarded.after == 0xfedcba98u);
    /* Standalone caller preimage restore/rebind only, not Game codec. */
    KiPaletteSceneInitState restored = initial(g);
    Reader rd = {&restored, g, 0};
    r = call(&restored, &rd);
    endpoint(&restored, &r, g);
    assert(rd.calls == g->field[CALLS]);
}

static bool zero8(void *context, uint32_t address, uint8_t *value) {
    assert(!context && address == 0x8800e238u);
    *value = 0;
    return true;
}

static bool zero32(void *context, uint32_t address, uint32_t *value) {
    assert(!context &&
           (address == 0x8800e234u || address == 0x8800e230u || address == 0x8800e22cu));
    *value = 0;
    return true;
}

static void missing(const Golden *first, const Golden *second, const Golden *zero) {
    KiPaletteSceneInitState s = initial(first), saved = s;
    Reader rd = {&s, first, 0};
    KiPaletteSceneInitResult r = ki_palette_scene_init_projection(NULL, read8, read32, &rd);
    assert(r.status == KI_PALETTE_COMMAND_BAD_CONTEXT && !rd.calls && !r.incoming_stage &&
           !r.descriptor_address && !r.source_pc && !r.read_address && !r.completed_reads &&
           !r.requested_limit);
    assert(!r.metadata_byte && !r.metadata_count && !r.metadata_sector && !r.metadata_destination &&
           r.last_publication == KI_PALETTE_SCENE_INIT_NONE && !r.publication_pc &&
           !r.publication_address && !r.publication_value && !r.publication_width);
    same(&s, &saved);
    r = ki_palette_scene_init_projection(&s, NULL, read32, &rd);
    endpoint(&s, &r, first);
    assert(!rd.calls);
    s = initial(second);
    rd = (Reader){&s, second, 0};
    r = ki_palette_scene_init_projection(&s, read8, NULL, &rd);
    endpoint(&s, &r, second);
    assert(rd.calls == 1);
    s = initial(zero);
    r = ki_palette_scene_init_projection(&s, zero8, zero32, NULL);
    endpoint(&s, &r, zero);
}

static void interleave(const Golden *partial, const Golden *other, const Golden *complete) {
    KiPaletteSceneInitState x = initial(partial), y = initial(other), pre = x;
    Reader rx = {&x, partial, 0}, ry = {&y, other, 0};
    KiPaletteSceneInitResult r = call(&x, &rx);
    endpoint(&x, &r, partial);
    KiPaletteSceneInitState stopped = x;
    r = call(&y, &ry);
    endpoint(&y, &r, other);
    same(&x, &stopped);
    KiPaletteSceneInitState done = y;
    x = pre;
    rx = (Reader){&x, complete, 0};
    r = call(&x, &rx);
    endpoint(&x, &r, complete);
    assert(rx.calls == 4);
    same(&y, &done);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "r");
    assert(f);
    static Golden all[135];
    for (unsigned i = 0; i < 135; ++i) {
        Golden *g = &all[i];
        for (unsigned j = 0; j < 29; ++j) {
            assert(fscanf(f, "%" SCNx32, &g->field[j]) == 1);
        }
        assert(g->field[CALLS] >= 1 && g->field[CALLS] <= 4);
        for (unsigned j = 0; j < g->field[CALLS]; ++j) {
            Observation *o = &g->observation[j];
            assert(fscanf(f,
                          "%" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32
                          " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32,
                          &o->width, &o->address, &o->word, &o->success, &o->mode, &o->variant,
                          &o->byte, &o->sector, &o->destination, &o->remaining) == 10);
        }
        one(g);
    }
    uint32_t trailing;
    assert(fscanf(f, "%" SCNx32, &trailing) == EOF);
    assert(!fclose(f));
    missing(&all[101], &all[102], &all[120]);
    missing(&all[26], &all[27], &all[120]);
    missing(&all[16], &all[17], &all[120]);
    interleave(&all[104], &all[130], &all[100]);
    assert(all[105].field[PRE_MODE] == 0xa1b2c314u && all[105].field[POST_MODE] == 0xa1b2c305u &&
           all[105].field[INCOMING] == 20 && all[105].field[DESCRIPTOR] == 0x8800e36cu);
    assert(all[110].field[POST_MODE] == 0xffffee05u && !all[110].field[POST_VARIANT]);
    assert(all[115].field[POST_VARIANT] == 0xffu && all[115].field[POST_MODE] == 0x8000aa03u);
    assert(all[120].field[STATUS] == KI_PALETTE_COMMAND_COMPLETE &&
           all[120].field[COMPLETED] == 4 && !all[120].field[POST_REMAINING] &&
           !all[120].field[POST_DESTINATION]);
    assert(all[125].field[META_BYTE] == 0xffu && all[125].field[META_COUNT] == 0x80000000u &&
           all[125].field[META_SECTOR] == 0xffffffffu &&
           all[125].field[META_DESTINATION] == 0xfffffffcu);
    assert(all[130].field[INCOMING] == 255 && all[130].field[DESCRIPTOR] == 0x8800f21cu &&
           all[130].field[POST_MODE] == 0x7f0080ffu);
    puts(
        "palette scene init: 135 cases (105 retained +30 original-executed synthetic), "
        "packedbytes/readorder/partial/NULL/poison/zero/highmode/highbits/restore/interleave PASS");
    return 0;
}
