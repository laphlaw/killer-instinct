/* Source-qualified arithmetic plus separately compiled eight-arena baseline.
 * Street799 remains an explicit current-host guard, not original800 parity. */
#define KiArenaSpec KiLegacyArenaSpec
#define ki_arena_spec ki_legacy_arena_spec
#define ki_arena_scroll ki_legacy_arena_scroll
#include KI_VARIABLE_BASELINE_HEADER
#undef KiArenaSpec
#undef ki_arena_spec
#undef ki_arena_scroll
#ifndef KI_VARIABLE_CATALOG_HEADER
#define KI_VARIABLE_CATALOG_HEADER "platform/n64/src/arenas/arena_catalog.h"
#endif
#include KI_VARIABLE_CATALOG_HEADER
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned original_scroll(unsigned id, int32_t camera) {
    unsigned d = id == 4 ? 360 : id == 13 ? 350 : 240;
    int64_t quotient = (int64_t)camera / d;
    if (id == 13) {
        uint64_t bits = quotient < 0 ? (uint64_t)(quotient + 4294967296LL) : (uint64_t)quotient;
        return (unsigned)(bits % 160);
    }
    if (quotient < 0) {
        return 0;
    }
    unsigned last = id == 4 ? 712 : 799;
    return (uint64_t)quotient > last ? last : (unsigned)quotient;
}

int main(void) {
    const unsigned old_ids[] = {0, 3, 15, 10, 12, 14, 1, 11};
    unsigned old_cases = 0, new_cases = 0, normalizations = 0;
    for (unsigned i = 0; i < sizeof old_ids / sizeof *old_ids; ++i) {
        unsigned id = old_ids[i];
        const KiArenaSpec *a = ki_arena_spec(id);
        const KiLegacyArenaSpec *b = ki_legacy_arena_spec(id);
        assert(a && b && !a->wrap && !a->guard_last_view);
        assert(a->id == b->id && !strcmp(a->label, b->label) && !strcmp(a->path, b->path) &&
               a->divisor == b->divisor && a->frames == b->frames && a->maps == b->maps &&
               !memcmp(a->music, b->music, 4));
        for (uint32_t sample = 0; sample < 65536; ++sample) {
            uint32_t bits = sample * 65537u;
            int32_t camera;
            memcpy(&camera, &bits, 4);
            assert(ki_arena_scroll(a, camera) == ki_legacy_arena_scroll(b, camera));
            ++old_cases;
        }
    }
    const unsigned ids[] = {4, 13, 2}, frames[] = {91, 20, 100}, maps[] = {89, 20, 100},
                   divisors[] = {360, 350, 240};
    const char *paths[] = {"/ruins/cache.bin", "/skull/cache.bin", "/street/cache.bin"};
    const uint8_t music[][4] = {{39, 40, 40, 43}, {24, 25, 25, 26}, {15, 16, 16, 17}};
    for (unsigned i = 0; i < 3; ++i) {
        const KiArenaSpec *a = ki_arena_spec(ids[i]);
        assert(a && a->id == ids[i] && a->divisor == divisors[i] && !strcmp(a->path, paths[i]) &&
               a->frames == frames[i] && a->maps == maps[i] && !memcmp(a->music, music[i], 4));
        assert(a->wrap == (ids[i] == 13) && a->guard_last_view == (ids[i] == 2));
        for (uint32_t sample = 0; sample < 65536; ++sample) {
            uint32_t bits = sample * 65537u;
            int32_t camera;
            memcpy(&camera, &bits, 4);
            assert(ki_arena_scroll(a, camera) == original_scroll(ids[i], camera));
            ++new_cases;
            unsigned expected = ids[i] == 13 ? (unsigned)((uint64_t)bits % 160)
                                : bits > (ids[i] == 4 ? 712u : 799u) ? (ids[i] == 4 ? 712u : 799u)
                                                                     : bits;
            assert(ki_arena_normalize(a, bits) == expected);
            ++normalizations;
        }
        int32_t d = (int32_t)a->divisor, limit = (int32_t)a->maps * 8;
        const int32_t edges[] = {
            INT32_MIN, -limit * d - 1,    -d,       -1, 0, d - 1, d, limit * d - 1,
            limit * d, limit * d + d - 1, INT32_MAX};
        for (unsigned j = 0; j < sizeof edges / sizeof *edges; ++j) {
            assert(ki_arena_scroll(a, edges[j]) == original_scroll(ids[i], edges[j]));
            ++new_cases;
        }
    }
    assert(ki_arena_normalize(ki_arena_spec(4), 720) == 712);
    assert(ki_arena_normalize(ki_arena_spec(13), 160) == 0 &&
           ki_arena_normalize(ki_arena_spec(13), 159) == 159);
    assert(ki_arena_scroll(ki_arena_spec(13), -350) == 95);
    assert(ki_arena_scroll(ki_arena_spec(13), -56001) == 96);
    assert(ki_arena_scroll(ki_arena_spec(13), INT32_MIN) == 109);
    assert(ki_arena_scroll(ki_arena_spec(2), 191993) == 799);
    assert(ki_arena_normalize(ki_arena_spec(2), 800) == 799 && ki_arena_spec(2)->maps == 100);
    assert(KI_ARENA_BANK_CAPACITY == 2344064);
    const unsigned rejected[] = {5, 6, 7, 8, 9, 20, ~0u};
    for (unsigned i = 0; i < sizeof rejected / sizeof *rejected; ++i) {
        assert(!ki_arena_spec(rejected[i]));
    }
    printf("VARIABLE_CATALOG passed=1 old_arenas=8 old_camera_comparisons=%u new_arenas=3 "
           "new_camera_comparisons=%u scroll_normalizations=%u unknown_rejections=7 "
           "street_guard_provisional=1\n",
           old_cases, new_cases, normalizations);
}
