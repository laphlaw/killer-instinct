#include "core/render/palette_commands.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>

enum {
    PRE_REMAINING,
    LIMIT,
    PRE_DESTINATION,
    PRE_SECTOR,
    STATUS,
    ROUTE,
    PC,
    POST_REMAINING,
    POST_DESTINATION,
    POST_SECTOR,
    PLAN_DESTINATION,
    PLAN_SECTOR,
    PLAN_COUNT
};

typedef struct {
    uint32_t field[13];
} Golden;

static KiPalettePendingSceneLoad initial(const Golden *g) {
    return (KiPalettePendingSceneLoad){g->field[PRE_SECTOR], g->field[PRE_DESTINATION],
                                       g->field[PRE_REMAINING]};
}

static void same(const KiPalettePendingSceneLoad *a, const KiPalettePendingSceneLoad *b) {
    assert(a->next_sector == b->next_sector && a->next_destination == b->next_destination &&
           a->remaining_sectors == b->remaining_sectors);
}

static void endpoint(const KiPalettePendingSceneLoad *s, const KiPalettePendingLoadResult *r,
                     const Golden *g) {
    assert(s->remaining_sectors == g->field[POST_REMAINING] &&
           s->next_destination == g->field[POST_DESTINATION] &&
           s->next_sector == g->field[POST_SECTOR]);
    assert((unsigned)r->status == g->field[STATUS] && (unsigned)r->route == g->field[ROUTE]);
    assert(r->requested_limit == g->field[LIMIT] && r->source_pc == g->field[PC]);
    assert(r->load_destination == g->field[PLAN_DESTINATION] &&
           r->sector == g->field[PLAN_SECTOR] && r->sectors == g->field[PLAN_COUNT]);
}

static void one(const Golden *g) {
    struct {
        uint32_t before;
        KiPalettePendingSceneLoad owner;
        uint32_t after;
    } guarded = {UINT32_C(0x01234567), initial(g), UINT32_C(0xfedcba98)};

    KiPalettePendingLoadResult r =
        ki_palette_pending_scene_load_projection(&guarded.owner, g->field[LIMIT]);
    endpoint(&guarded.owner, &r, g);
    assert(guarded.before == UINT32_C(0x01234567) && guarded.after == UINT32_C(0xfedcba98));
    /* Pure caller-owned preimage restore/rebind, not Game codec or I/O retry. */
    KiPalettePendingSceneLoad restored = initial(g);
    r = ki_palette_pending_scene_load_projection(&restored, g->field[LIMIT]);
    endpoint(&restored, &r, g);
}

static void missing(void) {
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t limit = i ? UINT32_MAX : 0;
        KiPalettePendingLoadResult r = ki_palette_pending_scene_load_projection(NULL, limit);
        assert(r.status == KI_PALETTE_COMMAND_BAD_CONTEXT && r.route == KI_PALETTE_PENDING_NONE);
        assert(r.requested_limit == limit && !r.source_pc && !r.load_destination && !r.sector &&
               !r.sectors);
    }
}

static void interleave(const Golden *xg, const Golden *yg) {
    KiPalettePendingSceneLoad x = initial(xg), y = initial(yg), pre = x;
    KiPalettePendingLoadResult r = ki_palette_pending_scene_load_projection(&x, xg->field[LIMIT]);
    endpoint(&x, &r, xg);
    KiPalettePendingSceneLoad done = x;
    r = ki_palette_pending_scene_load_projection(&y, yg->field[LIMIT]);
    endpoint(&y, &r, yg);
    same(&x, &done);
    KiPalettePendingSceneLoad other = y;
    x = pre;
    r = ki_palette_pending_scene_load_projection(&x, xg->field[LIMIT]);
    endpoint(&x, &r, xg);
    same(&x, &done);
    same(&y, &other);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "r");
    assert(f);
    static Golden all[417];
    unsigned no_pending = 0, outbound = 0;
    for (unsigned i = 0; i < 417; ++i) {
        Golden *g = &all[i];
        for (unsigned j = 0; j < 13; ++j) {
            assert(fscanf(f, "%" SCNx32, &g->field[j]) == 1);
        }
        one(g);
        no_pending += g->field[ROUTE] == KI_PALETTE_PENDING_NO_PENDING;
        outbound += g->field[ROUTE] == KI_PALETTE_PENDING_OUTBOUND_PLAN;
    }
    uint32_t trailing;
    assert(fscanf(f, "%" SCNx32, &trailing) == EOF);
    assert(!fclose(f));
    assert(no_pending == 40 && outbound == 377);
    missing();
    interleave(&all[75], &all[400]);
    interleave(&all[37], &all[352]);
    /* Original raw SUBU/BGEZ counterexamples to unsigned min and zero sentinel. */
    assert(all[75].field[PRE_REMAINING] == 1 && all[75].field[LIMIT] == 0xffffffffu &&
           all[75].field[PLAN_COUNT] == 0xffffffffu && all[75].field[POST_REMAINING] == 2);
    assert(all[40].field[PRE_REMAINING] == 1 && !all[40].field[LIMIT] &&
           !all[40].field[PLAN_COUNT] && all[40].field[ROUTE] == KI_PALETTE_PENDING_OUTBOUND_PLAN);
    assert(all[200].field[PRE_REMAINING] == 0x80000000u && !all[200].field[LIMIT] &&
           all[200].field[PLAN_COUNT] == 0x80000000u && !all[200].field[POST_REMAINING]);
    assert(all[37].field[ROUTE] == KI_PALETTE_PENDING_NO_PENDING &&
           all[37].field[PC] == 0x8800d7c0u && all[37].field[POST_DESTINATION] == 0xffffffffu &&
           all[37].field[POST_SECTOR] == 0xffffffffu);
    puts("palette pending load: 417 original-word supplied-owner cases (400 raw boundaries +17 "
         "geometry metadata),40JR/377outbound, NULL/zero/highbits/wrap/oldplan/restore/interleave "
         "PASS");
    return 0;
}
