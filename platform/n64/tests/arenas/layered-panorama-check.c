#include "runtime/layered_stage.h"
#include "platform/n64/src/render/display/pitched_copy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef N64
#include <libdragon.h>
#include "platform/n64/src/diagnostics/rsp_overlay_slots.h"

bool ki_n64_rsp_overlay_slot_available(void) {
    return true;
}

#define say debugf

static uint64_t stamp(void) {
    return TIMER_MICROS(get_ticks());
}
#else
#define say printf

static uint64_t stamp(void) {
    return 0;
}
#endif
void ki_n64_layered_panorama(uint16_t *, const KiLayeredAsset *, const KiLayeredView *);

enum { N = 76800, B = 320000 };

static _Alignas(16) uint16_t old[N + 48], now[N + 48];
static _Alignas(16) uint8_t bank[B + 16], saved[B + 16];

static void put32(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(v >> (i * 8));
    }
}

static unsigned check(unsigned c) {
    unsigned offset = c & 7, dense = c >= 200, stage = dense ? ((c / 2) & 1) : ((c / 64) & 1),
             misalign = c >= 136 && c < 144 ? (c % 7) + 1 : 0;
    int stride = stage ? 1000 : 1280, height = stage ? 143 : 163, dest = stage ? 97 : 0,
        source_row = stage ? 37 : 10;
    if (c >= 128 && c < 136) {
        stride = 1004;
    }
    for (unsigned i = 0; i < sizeof bank; ++i) {
        bank[i] = (uint8_t)(i * 73u + (i >> 8));
    }
    put32(bank + offset + 4, 0x88600000u + 256);
    KiLayeredAsset a = {.bundle = bank + offset,
                        .bytes = B,
                        .fields = {[0] = stride, [1] = source_row, [2] = dest, [3] = height}};
    const int shakes[] = {-600, -200, -1, 0, 1, 120, 280, 480};
    KiLayeredView v = {.origin_x = (stride >> 2) + (int)((c >> 4) % 5) * 13 - 26,
                       .shake = dense ? 0 : shakes[(c / 8) % 8]};
    KiLayeredAsset original_asset = a;
    KiLayeredView original_view = v;
    memcpy(saved, bank, sizeof bank);
    for (unsigned i = 0; i < N + 48; ++i) {
        old[i] = now[i] = (uint16_t)(i * 4051u + c * 73u);
    }
    uint16_t *ref = ((c & 1) ? now : old) + 16 + misalign,
             *candidate = ((c & 1) ? old : now) + 16 + misalign;
#ifdef N64
    if (c == 144 || c == 145) {
        data_cache_writeback_invalidate_all();
        if (c == 144) {
            a.bundle = UncachedAddr(a.bundle);
        } else {
            ref = UncachedAddr(ref);
            candidate = UncachedAddr(candidate);
        }
    }
#endif
    original_asset = a;
    unsigned before[4], after[4];
    ki_n64_pitched_copy_stats(before);
    uint64_t cpu = 0, fast = 0;
    for (unsigned pass = 0; pass < 2; ++pass) {
        uint64_t t = stamp();
        if (((pass + c) & 1) == 0) {
            ki_layered_panorama(ref, &a, &v);
            cpu = stamp() - t;
        } else {
            ki_n64_layered_panorama(candidate, &a, &v);
            fast = stamp() - t;
        }
    }
    ki_n64_pitched_copy_stats(after);
    assert(!memcmp(old, now, sizeof old) && !memcmp(bank, saved, sizeof bank) &&
           !memcmp(&v, &original_view, sizeof v) && !memcmp(&a, &original_asset, sizeof a));
    for (unsigned i = 0; i < N + 48; ++i) {
        if (i < 16 + misalign || i >= 16 + misalign + N) {
            assert(old[i] == (uint16_t)(i * 4051u + c * 73u));
        }
    }
    if (dense) {
        assert(after[1] == before[1] + 1);
    }
#ifdef N64
    if (c == 144 || c == 145) {
        assert(after[1] == before[1]);
    }
#endif
    say("PITCHED_CASE sample=%u stage=%u dense=%u admitted=%u rows=%u old_us=%llu new_us=%llu "
        "exact=1 guards=1 immutable=1\n",
        c, stage ? 5 : 20, dense, after[1] - before[1], after[2] - before[2],
        (unsigned long long)cpu, (unsigned long long)fast);
    return 1;
}

static unsigned direct(void) {
    unsigned passed = 0;
    for (unsigned i = 0; i < N + 48; ++i) {
        old[i] = now[i] = (uint16_t)(i * 31u);
    }
    for (unsigned y = 0; y < 205; ++y) {
        for (unsigned x = 0; x < 320; ++x) {
            unsigned n = y * 320 + x;
            uint8_t *p = bank + 256 + 5 + y * 648 + x * 2;
            p[0] = n;
            p[1] = n >> 8;
            old[16 + n] = (uint16_t)n;
        }
    }
    memcpy(saved, bank, sizeof bank);
    assert(ki_n64_pitched_copy(now + 16, bank, sizeof bank, bank + 261, 0, 205, 648));
    assert(!memcmp(old, now, sizeof old) && !memcmp(bank, saved, sizeof bank));
    ++passed;
    const unsigned pitches[] = {648, 1000, 1280, 4096};
    for (unsigned pitch = 0; pitch < 4; ++pitch) {
        for (unsigned mode = 0; mode < 4; ++mode) {
            unsigned rows = mode < 3 ? mode + 1 : 1, first = mode == 3 ? 239 : 0;
            const uint8_t *source = bank + 256 + mode;
            for (unsigned i = 0; i < N + 48; ++i) {
                old[i] = now[i] = (uint16_t)(i * 73u + mode);
            }
            for (unsigned y = 0; y < rows; ++y) {
                for (unsigned x = 0; x < 320; ++x) {
                    const uint8_t *p = source + y * pitches[pitch] + x * 2;
                    old[16 + (first + y) * 320 + x] = (uint16_t)(p[0] | (unsigned)p[1] << 8);
                }
            }
            assert(ki_n64_pitched_copy(now + 16, bank, sizeof bank, source, first, rows,
                                       pitches[pitch]));
            assert(!memcmp(old, now, sizeof old));
            ++passed;
        }
    }
    for (unsigned kind = 0; kind < 12; ++kind) {
        for (unsigned i = 0; i < N + 48; ++i) {
            old[i] = now[i] = (uint16_t)(i * 71u);
        }
        uint16_t *frame = now + 16;
        const uint8_t *base = bank, *src = bank + 256;
        size_t bytes = sizeof bank;
        unsigned row = 0, rows = 1, pitch = 1000;
        switch (kind) {
        case 0:
            frame = NULL;
            break;
        case 1:
            base = NULL;
            break;
        case 2:
            src = NULL;
            break;
        case 3:
            ++frame;
            break;
        case 4:
            row = 240;
            break;
        case 5:
            rows = 241;
            break;
        case 6:
            pitch = 640;
            break;
        case 7:
            pitch = 1004;
            break;
        case 8:
            pitch = 4104;
            break;
        case 9:
            bytes = 256 + 647;
            break;
        case 10:
            base = (uint8_t *)now;
            src = base + 256;
            bytes = sizeof now;
            break;
        case 11:
            src = bank + sizeof bank - 639;
            break;
        }
        assert(!ki_n64_pitched_copy(frame, base, bytes, src, row, rows, pitch));
        assert(!memcmp(old, now, sizeof old));
        ++passed;
    }
    assert(ki_n64_pitched_copy(NULL, NULL, 0, NULL, 999, 0, 0));
    ++passed;
    return passed;
}

int main(void) {
#ifdef N64
    debug_init_isviewer();
    timer_init();
    assert_memory_expanded();
#endif
    ki_n64_pitched_copy_init();
    unsigned passed = 0;
    for (unsigned c = 0; c < 144; ++c) {
        passed += check(c);
    }
#ifdef N64
    passed += check(144);
    passed += check(145);
#endif
    for (unsigned c = 200; c < 204; ++c) {
        passed += check(c);
    }
    passed += direct();
    unsigned stats[4];
    ki_n64_pitched_copy_stats(stats);
    assert(stats[1] > 0 && stats[2] > 205 && stats[3] >= 12);
    say("PITCHED_COMPLETE cases=%u pixels=%u admitted=%u rows=%u rejected=%u colors=65536 guards=1 "
        "immutable=1\n",
        passed, passed * N, stats[1], stats[2], stats[3]);
#ifdef N64
    while (1) {
    }
#endif
    return 0;
}
