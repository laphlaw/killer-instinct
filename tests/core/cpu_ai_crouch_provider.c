#include "core/ai/cpu_ai_crouch_pose.h"
#include "core/combat/combat.c"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t before[12];
    KiCpuAiCrouchPoseOwners owner;
    uint8_t after[12];
    uint32_t rng, guard, cancel, base_group;
} Envelope;

typedef struct {
    uint32_t address, byte, available, group, phase, frame, glow, timer;
} Event;

typedef struct {
    Envelope *envelope;
    Envelope pre;
    Event events[16];
    unsigned count, calls;
    bool deny_probe;
} Reader;

static void owners_equal(const KiCpuAiCrouchPoseOwners *a, const KiCpuAiCrouchPoseOwners *b) {
    assert(a->group_34 == b->group_34 && a->phase == b->phase && a->frame == b->frame &&
           a->glow == b->glow && a->timer == b->timer);
}

static bool read_byte(void *context, uint32_t address, uint8_t *value) {
    Reader *r = context;
    assert(r && r->calls < r->count);
    Event *e = &r->events[r->calls++];
    assert(address == e->address);
    Envelope expected = r->pre;
    expected.owner = (KiCpuAiCrouchPoseOwners){e->group, (uint16_t)e->phase, (uint8_t)e->frame,
                                               (uint8_t)e->glow, e->timer};
    assert(!memcmp(r->envelope, &expected,
                   sizeof expected)); /* Exact preceding stores and all unrelated canaries. */
    uint8_t actual = 0xa5;
    bool available =
        ki_combat_crouch_pose_read_byte(r, address, &actual); /* context ignored, no fallback. */
    if (r->deny_probe && !e->available) {
        assert(available); /* Explicit denial wrapper over an otherwise available real byte. */
        *value = (uint8_t)e->byte;
        return false;
    }
    assert(available == (e->available != 0));
    if (available) {
        assert(actual == (uint8_t)e->byte);
    } else {
        assert(actual == 0xa5);
    }
    *value = actual;
    return available;
}

static void result_equal(KiCpuAiCrouchPoseResult a, KiCpuAiCrouchPoseResult b) {
    assert(a.status == b.status && a.source_address == b.source_address &&
           a.read_address == b.read_address && a.local_cursor == b.local_cursor &&
           a.stored_script == b.stored_script);
}

static void word(uint8_t *b, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        b[i] = (uint8_t)(v >> (i * 8u));
    }
}

static uint32_t load_word(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

/* Test-owned standalone raw tuple image, NOT the production Game codec. */
static void save_tuple(const KiCpuAiCrouchPoseOwners *o, uint8_t b[12]) {
    word(b, o->group_34);
    b[4] = (uint8_t)o->phase;
    b[5] = (uint8_t)(o->phase >> 8);
    b[6] = o->frame;
    b[7] = o->glow;
    word(b + 8, o->timer);
}

static void load_tuple(KiCpuAiCrouchPoseOwners *o, const uint8_t b[12]) {
    *o = (KiCpuAiCrouchPoseOwners){load_word(b), (uint16_t)((uint16_t)b[4] | ((uint16_t)b[5] << 8)),
                                   b[6], b[7], load_word(b + 8)};
}

static void field(FILE *f, uint32_t *v) {
    assert(fscanf(f, "%" SCNx32, v) == 1);
}

static void corpus(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    char magic[16];
    unsigned retained, extra;
    assert(fscanf(f, "%15s %u %u", magic, &retained, &extra) == 3 && !strcmp(magic, "CROUCH3") &&
           retained == 374 && extra == 56);
    unsigned holes = 0, boss = 0, deny_cases = 0;
    for (unsigned row = 0; row < retained + extra; ++row) {
        uint32_t h[18];
        for (unsigned i = 0; i < 18; ++i) {
            field(f, &h[i]);
        }
        assert(h[0] < 2 && h[1] >= 1 && h[1] <= 11 && h[17] <= 16);
        Envelope g;
        memset(&g, 0xa5, sizeof g);
        g.owner = (KiCpuAiCrouchPoseOwners){h[4], (uint16_t)h[5], (uint8_t)h[3], 0x77, h[6]};
        Envelope pre = g, expected = g, resumed = g, other = g;
        expected.owner = (KiCpuAiCrouchPoseOwners){h[12], (uint16_t)h[13], (uint8_t)h[14],
                                                   (uint8_t)h[15], h[16]};
        Reader reader = {.envelope = &g,
                         .pre = pre,
                         .count = h[17],
                         .deny_probe = row >= 374 && ((row - 374u) % 28u) < 16u};
        deny_cases += reader.deny_probe; /* Exporter: each slot16denials, then12highword cases. */
        for (unsigned i = 0; i < reader.count; ++i) {
            uint32_t v[8];
            for (unsigned j = 0; j < 8; ++j) {
                field(f, &v[j]);
            }
            reader.events[i] = (Event){v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]};
        }
        KiCpuAiCrouchPoseResult r = ki_cpu_ai_crouch_pose_checked(&g.owner, (uint8_t)h[1], h[2],
                                                                  h[7], h[8], read_byte, &reader);
        assert((unsigned)r.status == h[9] && r.source_address == h[10] && r.read_address == h[11] &&
               r.local_cursor == h[7] && r.stored_script == h[8]);
        assert(reader.calls == reader.count && !memcmp(&g, &expected, sizeof g));
        if (row < retained && r.status == KI_CPU_AI_CROUCH_STOPPED &&
            r.source_address == 0x88006914u) {
            ++holes;
        }
        if (row < retained && h[1] == 11) {
            ++boss;
        }
        uint8_t wire[12], wire2[12];
        save_tuple(&pre.owner, wire);
        memset(&resumed.owner, 0, sizeof resumed.owner);
        load_tuple(&resumed.owner, wire);
        owners_equal(&pre.owner, &resumed.owner);
        save_tuple(&resumed.owner, wire2);
        assert(!memcmp(wire, wire2, 12));
        /* An unrelated tuple call cannot alter either instance or reader position. */
        Reader unrelated = reader;
        unrelated.envelope = &other;
        unrelated.pre = other;
        unrelated.calls = 0;
        KiCpuAiCrouchPoseResult u = ki_cpu_ai_crouch_pose_checked(
            &other.owner, (uint8_t)h[1], h[2], UINT32_MAX, 0, read_byte, &unrelated);
        assert(u.local_cursor == UINT32_MAX && !u.stored_script &&
               unrelated.calls == unrelated.count && !memcmp(&other, &expected, sizeof other));
        Reader rebound = reader;
        rebound.envelope = &resumed;
        rebound.pre = resumed;
        rebound.calls = 0;
        KiCpuAiCrouchPoseResult again = ki_cpu_ai_crouch_pose_checked(
            &resumed.owner, (uint8_t)h[1], h[2], h[7], h[8], read_byte, &rebound);
        result_equal(r, again);
        assert(rebound.calls == rebound.count && !memcmp(&g, &resumed, sizeof g));
    }
    assert(holes == 42 && boss == 34 && deny_cases == 32 && retained + extra - deny_cases == 398);
    uint32_t tail;
    assert(fscanf(f, "%" SCNx32, &tail) == EOF && !ferror(f) && !fclose(f));
    puts("CROUCH_PROVIDER 398real-provider cases/42holes +32explicit-deny-wrapper "
         "probes/11alias/readorder/partial/standalone_restore_interleave PASS");
}

static unsigned null_calls;

static bool false_null_context(void *context, uint32_t address, uint8_t *value) {
    assert(!context && address == 0x88033c98u + 6u * 4u);
    ++null_calls;
    *value = 255;
    return false;
}

static void missing_and_raw_cursors(void) {
    KiCpuAiCrouchPoseOwners o = {UINT32_MAX, UINT16_MAX, 255, 128, UINT32_MAX}, pre = o;
    for (unsigned i = 0; i < 2; ++i) {
        KiCpuAiCrouchPoseResult r = ki_cpu_ai_crouch_pose_checked(NULL, 255, UINT32_MAX, UINT32_MAX,
                                                                  0, false_null_context, NULL);
        assert(r.status == KI_CPU_AI_CROUCH_BAD_CONTEXT && r.local_cursor == UINT32_MAX &&
               !r.stored_script && null_calls == i);
        r = ki_cpu_ai_crouch_pose_checked(&o, 6, UINT32_MAX, UINT32_MAX, 0, NULL, NULL);
        assert(r.status == KI_CPU_AI_CROUCH_STOPPED && r.source_address == 0x88006848u &&
               r.read_address == 0x88033cb0u && r.local_cursor == UINT32_MAX && !r.stored_script);
        owners_equal(&o, &pre);
        r = ki_cpu_ai_crouch_pose_checked(&o, 6, UINT32_MAX, 0, UINT32_MAX, false_null_context,
                                          NULL);
        assert(r.status == KI_CPU_AI_CROUCH_STOPPED && r.source_address == 0x88006848u &&
               r.read_address == 0x88033cb0u && !r.local_cursor && r.stored_script == UINT32_MAX);
        owners_equal(&o, &pre);
    }
    assert(null_calls == 2);
    for (unsigned character = 0; character <= 255; character += 255) {
        Envelope g;
        memset(&g, 0x5a, sizeof g);
        g.owner = pre;
        Reader r = {.envelope = &g,
                    .pre = g,
                    .count = 1,
                    .events = {{0x88033c98u + character * 4u, 0xa5, 0, UINT32_MAX, UINT16_MAX, 255,
                                128, UINT32_MAX}}};
        KiCpuAiCrouchPoseResult result =
            ki_cpu_ai_crouch_pose_checked(&g.owner, (uint8_t)character, 0, 7, 8, read_byte, &r);
        assert(result.status == KI_CPU_AI_CROUCH_STOPPED && result.source_address == 0x88006848u &&
               result.read_address == 0x88033c98u + character * 4u && r.calls == 1);
        owners_equal(&g.owner, &pre);
    }
    puts("CROUCH3 NULLowners/NULLprovider/NULLcontextfalsepoison/rawcursors/unknownIDs reachedroot "
         "PASS");
}

static unsigned hint_fallback_calls;

static bool poison_hint(void *context, uint32_t address, uint8_t *value) {
    (void)context;
    (void)address;
    ++hint_fallback_calls;
    *value = 0;
    return true;
}

static void provider_data(void) {
    static const uint32_t original_roots[11] = {0x88041587u, 0x880474dfu, 0x8804c9e5u, 0x88052f05u,
                                                0x8805879fu, 0x8805efd3u, 0x88065343u, 0x8806b2b3u,
                                                0x880765b5u, 0x88070ae1u, 0x8804720fu};
    KiCombatAiHintHooks poison = {.read_byte = poison_hint};
    for (unsigned i = 0; i < 44; ++i) {
        uint8_t v = 0xa5;
        assert(ki_combat_crouch_pose_read_byte(&poison, 0x88033c9cu + i, &v));
        assert(v == (uint8_t)(original_roots[i / 4u] >> ((i & 3u) * 8u)));
    }
    assert(!ki_combat_crouch_pose_read_byte(NULL, 0x88033c9cu, NULL));
    for (unsigned c = 0; c < KI_CHARACTER_COUNT; ++c) {
        uint32_t a = script_base[c], z = a + script_size[c];
        uint8_t v = 0xa5;
        assert(ki_combat_crouch_pose_read_byte(NULL, a, &v) && v == script_data[c][0]);
        assert(ki_combat_crouch_pose_read_byte(&poison, z - 1u, &v) &&
               v == script_data[c][script_size[c] - 1u]);
        for (unsigned other = 0; other < c; ++other) {
            uint32_t lo = a > script_base[other] ? a : script_base[other];
            uint32_t hi = z < script_base[other] + script_size[other]
                              ? z
                              : script_base[other] + script_size[other];
            for (uint32_t p = lo; p < hi; ++p) {
                assert(ki_combat_crouch_pose_read_byte(NULL, p, &v) && v == script_data[c][p - a] &&
                       v == script_data[other][p - script_base[other]]);
            }
        }
    }
    const uint32_t missing[] = {0,           UINT32_MAX,  0x88033c98u, 0x88033cc8u,
                                0x880413ffu, 0x88064600u, 0x880651ffu, 0x8807e800u};
    for (unsigned i = 0; i < sizeof missing / sizeof *missing; ++i) {
        uint8_t v = 0xa5;
        assert(!ki_combat_crouch_pose_read_byte(&poison, missing[i], &v) && v == 0xa5);
    }
    uint8_t v = 0xa5;
    assert(ki_combat_crouch_pose_read_byte(NULL, 0x8804720fu, &v) && v == 0);
    assert(!hint_fallback_calls); /* context never becomes AI/RAM fallback, even on a hole. */
    puts("CROUCH_PROVIDER "
         "44rootbytes/allbankends/1312overlapbytes/ID11zero/NULLout/contextpoison/falsepreserve "
         "PASS");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    missing_and_raw_cursors();
    provider_data();
    puts("CROUCH_PROVIDER_PASS onecompiledbank/44roots/398real+32deny/unusedonly");
    return 0;
}
