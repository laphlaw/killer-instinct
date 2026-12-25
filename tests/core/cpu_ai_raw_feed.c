/* AI07.20 public engine→raw32 history feed. Physical ports/setup/Counts are
 * explicit conditioned inputs; no Count provider, final-control callback or
 * synthetic special-motion generator. Only the new public feed drives ticks. */
#include "core/ai/cpu_ai_native.h"
#include "core/ai/cpu_ai_lifecycle.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <limits.h>
#include <fenv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const uint8_t *bank;
static uint32_t initial_rng, counts[2], original_results[2];
static uint8_t wa[KI_GAME_STATE_CAPACITY], wb[KI_GAME_STATE_CAPACITY];

static uint32_t word(const uint8_t *b) {
    return b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static void put(uint8_t *b, uint32_t x) {
    for (unsigned n = 0; n < 4; ++n) {
        b[n] = (uint8_t)(x >> (8 * n));
    }
}

static void equal_game(const KiGame *a, const KiGame *b) {
    size_t n = ki_game_save(a, wa, sizeof wa);
    assert(n == 94912 && ki_game_save(b, wb, sizeof wb) == n && !memcmp(wa, wb, n));
}

static void restore(const KiGame *a, KiGame *b) {
    size_t n = ki_game_save(a, wa, sizeof wa);
    assert(n == 94912 && ki_game_load(b, wa, n));
    equal_game(a, b);
}

typedef struct {
    uint32_t state;
    unsigned draws, fail;
} Rng;

/* Actual original case1 preimage and Count inputs; reused as conditioned draw
 * inputs to a different control path. They do not establish natural scheduling. */
static bool checked(void *u, uint32_t *out) {
    Rng *r = u;
    assert(r->draws < 2);
    unsigned n = r->draws++;
    if (n == r->fail) {
        *out = 0xdeadbeef;
        return false;
    }
    *out = ki_cpu_ai_random_advance(&r->state, counts[n]);
    assert(*out == original_results[n]);
    return true;
}

static unsigned legacy_calls;

static uint32_t legacy(void *u) {
    (void)u;
    ++legacy_calls;
    return 0;
}

static void init(KiGame *g, unsigned mask, bool boss) {
    assert(ki_game_reset_players(g, boss ? KI_CHARACTER_EYEDOL : KI_CHARACTER_COMBO,
                                 boss ? KI_CHARACTER_EYEDOL : KI_CHARACTER_SABREWULF, mask));
    ki_cpu_ai_state_reset_projection(&g->cpu_ai_state);
    ki_cpu_ai_hints_initialize(&g->cpu_ai_state.hints, 13);
    g->cpu_ai_globals.difficulty.effective_level = 13;
    g->cpu_ai_globals.difficulty.adjustment = 0;
    for (unsigned p = 0; p < 2; ++p) {
        uint8_t *r = g->cpu_ai_state.records[p].bytes;
        put(r, 0x88082a82);
        r[0x1a] = 4; /* First call INITIAL4 reads actual82A82; no cached controls seed. */
        assert(!word(r + 8) && !r[4] && !r[5]);
    }
}

static KiCpuAiNativeEngineContext context(KiGame *g, Rng *r) {
    return (KiCpuAiNativeEngineContext){.boundary = {.game = g,
                                                     .self_slot = 99,
                                                     .random = legacy,
                                                     .random_checked = checked,
                                                     .random_context = r},
                                        .world_axis_x = 0xdeadbeef,
                                        .world_axis_z = 0x12345678,
                                        .danger_lock = 99,
                                        .result_ticks = 99};
}

static KiCpuAiNativeRawStepResult step(KiCpuAiNativeEngineContext *c, const uint8_t in[14],
                                       unsigned mask) {
    return ki_cpu_ai_native_step_raw(c, bank, c->boundary.game->simulation.tick, in, mask, NULL,
                                     NULL, NULL, NULL, NULL);
}

static uint32_t latest(const KiGame *g, unsigned p) {
    return g->combat.input.samples[p][(g->combat.input.cursor + 255u) & 255u];
}

static void result_equal(KiCpuAiNativeRawStepResult a, KiCpuAiNativeRawStepResult b) {
    assert(a.status == b.status && a.called_slots == b.called_slots &&
           a.failed_slot == b.failed_slot && a.source_address == b.source_address &&
           a.read_address == b.read_address);
    for (unsigned p = 0; p < 2; ++p) {
        if (a.called_slots & (1u << p)) {
            KiCpuAiEngineResult x = a.engine[p], y = b.engine[p];
            assert(x.event == y.event && x.stage == y.stage && x.stage_status == y.stage_status &&
                   x.source_address == y.source_address && x.read_address == y.read_address &&
                   x.local_pc == y.local_pc);
        }
    }
}

static void physical(uint8_t b[14]) {
    memset(b, 0, 14);
    put(b, 0xfc00ff00);
    put(b + 4, 0xa5000c00);
    b[8] = 0x3f;
    b[9] = 0x80;
    b[10] = 0x5a;
    b[11] = 0xa5;
    b[12] = 0xcd;
    b[13] = 0xab;
}

static void repeat(unsigned mask) {
    KiGame g, other, restored, first;
    init(&g, mask, false);
    Rng rng = {initial_rng, 0, UINT_MAX};
    KiCpuAiNativeEngineContext c = context(&g, &rng), untouched = c;
    uint8_t in[14];
    physical(in);
    g.combat.input.cursor = 255;
    g.combat.input.count = 256;
    first = g;
    Rng first_rng = rng;
    for (unsigned t = 0; t < 5; ++t) {
        unsigned at = g.combat.input.cursor;
        uint32_t tick = g.simulation.tick;
        KiCpuAiNativeRawStepResult r = step(&c, in, mask);
        assert(r.status == KI_CPU_AI_RAW_STEP_COMPLETE && r.called_slots == mask &&
               r.failed_slot == UINT_MAX && !r.source_address && !r.read_address);
        assert(!memcmp(&c, &untouched, sizeof c));
        assert(g.simulation.tick == tick + 1 && g.combat.input.cursor == ((at + 1) & 255) &&
               g.combat.input.count == 256);
        for (unsigned p = 0; p < 2; ++p) {
            uint32_t expected =
                (mask & (1u << p)) ? (p ? 0x00020180u : 0x00020280u) : word(in + 4 * p);
            assert(latest(&g, p) == expected);
            assert(g.combat.input.samples[p][at] == expected);
            assert(g.combat.input.held[p] == (uint16_t)expected &&
                   g.combat.input.pressed[p] == expected >> 16);
            assert(word(g.cpu_ai_output + 4 * p) == expected);
            uint16_t release =
                (mask & (1u << p)) ? 0u : (uint16_t)(in[8 + 4 * p] | (unsigned)in[9 + 4 * p] << 8);
            assert(g.combat.input.released[p] == release &&
                   g.cpu_ai_output[8 + 4 * p] == (uint8_t)release &&
                   g.cpu_ai_output[9 + 4 * p] == release >> 8);
            if (mask & (1u << p)) {
                uint8_t *b = g.cpu_ai_state.records[p].bytes;
                assert(b[4] == 4 && b[5] == 29 - t && word(b) == 0x88082a86 &&
                       word(b + 8) == expected); /* MP remains pressed though never held. */
                assert(!(expected & 2u) && (expected & 0x20000u));
                assert(r.engine[p].event == KI_CPU_AI_ENGINE_RETURN &&
                       r.engine[p].stage == KI_CPU_AI_ENGINE_TIMED);
            }
        }
        assert(g.cpu_ai_output[10] == 0x5a && g.cpu_ai_output[11] == 0xa5);
        assert(rng.draws == ((mask & 1u) != 0) + ((mask & 2u) != 0));
        assert(!legacy_calls);
    }
    /* Full Game and consumed external RNG replay: restore pre-first-call, run
     * unrelated game, then replay the same FIVE ticks without per-tick reseed. */
    restore(&first, &restored);
    Rng rr = first_rng;
    KiCpuAiNativeEngineContext cr = context(&restored, &rr);
    init(&other, 0, false);
    Rng noise = {initial_rng, 0, UINT_MAX};
    KiCpuAiNativeEngineContext cn = context(&other, &noise);
    assert(step(&cn, in, 0).status == KI_CPU_AI_RAW_STEP_COMPLETE);
    for (unsigned t = 0; t < 5; ++t) {
        assert(step(&cr, in, mask).status == KI_CPU_AI_RAW_STEP_COMPLETE);
    }
    equal_game(&g, &restored);
    assert(!memcmp(&rng, &rr, sizeof rng));
    /* The canonical owner may be the sampler input; distinct instances continue
     * identically. Existing cached engine state persists, no reset/finalword feed. */
    uint8_t alias[14];
    physical(alias);
    memcpy(g.cpu_ai_output, alias, 14);
    memcpy(restored.cpu_ai_output, alias, 14);
    KiCpuAiNativeRawStepResult x = step(&c, g.cpu_ai_output, mask), y = step(&cr, alias, mask);
    result_equal(x, y);
    equal_game(&g, &restored);
    assert(!memcmp(&rng, &rr, sizeof rng));
    printf("RAW_FEED mask%u repeat5+alias; enabled lanes actual82A82 INITIAL4→timed4, "
           "historywrap/full32human/codec/externalRNG PASS\n",
           mask);
}

typedef struct {
    KiGame *g;
    uint8_t sampled[14];
    KiCommandHistory before;
    uint32_t tick;
    unsigned calls, slots[2], fail;
} Group;

static bool group(void *u, unsigned slot, uint8_t *out) {
    Group *q = u;
    assert(q->calls < 2 && slot == q->calls);
    assert(!memcmp(&q->g->combat.input, &q->before, sizeof q->before) &&
           q->g->simulation.tick == q->tick);
    q->slots[q->calls++] = slot;
    if (!slot) {
        assert(!word(q->g->cpu_ai_output) && word(q->g->cpu_ai_output + 4) == word(q->sampled + 4));
        assert(!q->g->cpu_ai_state.records[1].bytes[4]);
    } else {
        assert(word(q->g->cpu_ai_output) == 0x00020280 &&
               q->g->cpu_ai_state.records[0].bytes[5] == 29 && !word(q->g->cpu_ai_output + 4));
    }
    *out = slot == q->fail ? 0xee : 0;
    return slot != q->fail;
}

static void order_and_reads(void) {
    for (unsigned fail = 0; fail < 3; ++fail) {
        KiGame g, pre;
        init(&g, 3, true);
        pre = g;
        Rng rng = {initial_rng, 0, UINT_MAX};
        uint8_t in[14];
        physical(in);
        Group q = {.g = &g, .before = g.combat.input, .tick = g.simulation.tick, .fail = fail};
        memcpy(q.sampled, in, 14);
        KiCpuAiNativeEngineContext c = context(&g, &rng);
        c.boundary.read_group_34 = group;
        c.boundary.group_read_context = &q;
        KiCpuAiNativeRawStepResult r = step(&c, in, 3);
        if (fail < 2) {
            assert(r.status == KI_CPU_AI_RAW_STEP_ENGINE_STOPPED && r.failed_slot == fail &&
                   r.called_slots == (fail ? 3u : 1u));
            assert(r.source_address == 0x8800efc4 && r.read_address == 0x8808bc34 + fail * 256);
            assert(q.calls == fail + 1 && rng.draws == fail);
            assert(!memcmp(&g.combat.input, &pre.combat.input, sizeof pre.combat.input) &&
                   g.simulation.tick == pre.simulation.tick && g.hud.tick == pre.hud.tick);
            if (fail) {
                assert(word(g.cpu_ai_output) == 0x00020280 &&
                       g.cpu_ai_state.records[0].bytes[5] == 29);
            } else {
                assert(word(g.cpu_ai_output + 4) == word(in + 4) &&
                       !g.cpu_ai_state.records[1].bytes[4]);
            }
        } else {
            assert(r.status == KI_CPU_AI_RAW_STEP_COMPLETE && q.calls == 2 && q.slots[0] == 0 &&
                   q.slots[1] == 1 && rng.draws == 2);
            assert(latest(&g, 0) == 0x00020280 && latest(&g, 1) == 0x00020180);
        }
    }
    puts("RAW_FEED source-phase group reads/actual0→1/late failure-before-history-actors PASS");
}

static void draw_failures(void) {
    for (unsigned fail = 0; fail < 2; ++fail) {
        KiGame g, pre, restored;
        init(&g, 3, false);
        pre = g;
        Rng rng = {initial_rng, 0, fail}, old = rng;
        uint8_t in[14];
        physical(in);
        KiCpuAiNativeEngineContext c = context(&g, &rng);
        KiCpuAiNativeRawStepResult r = step(&c, in, 3);
        assert(r.status == KI_CPU_AI_RAW_STEP_ENGINE_STOPPED && r.failed_slot == fail &&
               r.called_slots == (fail ? 3u : 1u) && r.source_address == 0x8800f8c0 &&
               !r.read_address);
        assert(rng.draws == fail + 1 && !legacy_calls);
        assert(!memcmp(&g.combat.input, &pre.combat.input, sizeof pre.combat.input) &&
               g.simulation.tick == pre.simulation.tick && g.hud.tick == pre.hud.tick);
        uint8_t *record = g.cpu_ai_state.records[fail].bytes;
        assert(record[4] == 4 && record[0x0e] == 2 && !record[5] && !word(record + 8));
        if (fail) {
            assert(word(g.cpu_ai_output) == 0x00020280 &&
                   g.cpu_ai_state.records[0].bytes[5] == 29 && rng.state == original_results[0]);
        } else {
            assert(word(g.cpu_ai_output + 4) == word(in + 4) &&
                   !g.cpu_ai_state.records[1].bytes[4] && rng.state == old.state);
        }
        restore(&pre, &restored);
        Rng rr = old;
        KiCpuAiNativeEngineContext cr = context(&restored, &rr);
        result_equal(r, step(&cr, in, 3));
        equal_game(&g, &restored);
        assert(!memcmp(&rng, &rr, sizeof rng));
        restore(&g, &restored);
        equal_game(&g, &restored);
    }
    KiGame g, pre;
    init(&g, 1, false);
    pre = g;
    uint8_t in[14];
    physical(in);
    KiCpuAiNativeEngineContext c = {.boundary = {.game = &g, .random = legacy}};
    KiCpuAiNativeRawStepResult r = step(&c, in, 1);
    assert(r.status == KI_CPU_AI_RAW_STEP_ENGINE_STOPPED && r.source_address == 0x8800f8c0 &&
           r.called_slots == 1 && !legacy_calls);
    assert(!memcmp(&g.combat.input, &pre.combat.input, sizeof pre.combat.input));
    puts("RAW_FEED first/second checked failure+poison/NULL/nolegacy/partial "
         "codec/externalRNGrestore PASS");
}

static void invalid_and_mask0(void) {
    KiGame g, pre;
    init(&g, 3, false);
    Rng rng = {initial_rng, 0, UINT_MAX};
    KiCpuAiNativeEngineContext c = context(&g, &rng);
    uint8_t in[14];
    physical(in);
    for (unsigned n = 0; n < 9; ++n) {
        init(&g, 3, false);
        c = context(&g, &rng);
        uint32_t tick = g.simulation.tick;
        const uint8_t *src = in;
        const KiCpuAiNativeEngineContext *cp = &c;
        const uint8_t *data = bank;
        unsigned mask = 3;
        int choices[] = {-1, -1};
        if (n == 0) {
            cp = NULL;
        }
        if (n == 1) {
            src = NULL;
        }
        if (n == 2) {
            data = NULL;
        }
        if (n == 3) {
            ++tick;
        }
        if (n == 4) {
            mask = 4;
        }
        if (n == 5) {
            choices[1] = 2;
        }
        if (n == 6) {
            g.simulation.stage = 2;
        }
        if (n == 7) {
            g.simulation.fighters[0].facing = 0;
        }
        if (n == 8) {
            g.combat.input.cursor = 256;
        }
        pre = g;
        unsigned draws = rng.draws;
        KiCpuAiNativeRawStepResult r =
            ki_cpu_ai_native_step_raw(cp, data, tick, src, mask, choices, NULL, NULL, NULL, NULL);
        assert(r.status == KI_CPU_AI_RAW_STEP_BAD_CONTEXT && !r.called_slots &&
               r.failed_slot == UINT_MAX && !r.source_address);
        assert(!memcmp(&g, &pre, sizeof g) && rng.draws == draws);
    }
    init(&g, 3, false);
    g.simulation.fighters[1].depth_q8 += 1;
    pre = g;
    c = context(&g, &rng);
    assert(step(&c, in, 3).status == KI_CPU_AI_RAW_STEP_UNBOUND && !memcmp(&g, &pre, sizeof g));
    init(&g, 0, false);
    g.simulation.stage = 2;
    g.simulation.fighters[1].depth_q8 += 1;
    c = (KiCpuAiNativeEngineContext){.boundary = {.game = &g}};
    assert(step(&c, in, 0).status == KI_CPU_AI_RAW_STEP_COMPLETE);
    assert(latest(&g, 0) == word(in) && latest(&g, 1) == word(in + 4));
    puts("RAW_FEED routine rejects before-sampling/UNBOUND/mask0 no AI/binder/RNG dependency PASS");
}

static void working_and_eligibility(void) {
    for (unsigned freeze = 0; freeze < 2; ++freeze) {
        KiGame g;
        init(&g, 2, false);
        g.combat.finish_committed = 43;
        g.combat.freeze_ticks = freeze;
        uint8_t in[14];
        physical(in);
        Rng rng = {initial_rng, 0, UINT_MAX};
        KiCpuAiNativeEngineContext c = context(&g, &rng);
        assert(step(&c, in, 2).status == KI_CPU_AI_RAW_STEP_COMPLETE);
        assert(latest(&g, 1) == 0x00020180);
        assert(word(g.cpu_ai_output + 4) == (freeze ? 0u : 0x00020180u));
        assert(!g.cpu_ai_output[10] && !g.cpu_ai_output[11]);
        assert(!g.combat.input.released[0] && !g.combat.input.released[1]);
        if (freeze) {
            assert(!g.combat.input.held[1] && !g.combat.input.pressed[1]);
        }
    }
    KiGame g;
    init(&g, 3, false);
    g.combat.round_ticks = 33;
    uint8_t in[14];
    physical(in);
    KiCpuAiNativeEngineContext c = {.boundary = {.game = &g, .random = legacy}};
    assert(step(&c, in, 3).status == KI_CPU_AI_RAW_STEP_COMPLETE);
    assert(!latest(&g, 0) && !latest(&g, 1) && !word(g.cpu_ai_output) &&
           !word(g.cpu_ai_output + 4));
    assert(!g.combat.input.released[0] && !g.combat.input.released[1] && !legacy_calls);
    puts("RAW_FEED paired working/suppression/restore/frozen skip+eligibility SW0/SH0 PASS; freeze "
         "ownership conditioned");
}

static void source_inputs(const char *pre, const char *draws) {
    FILE *f = fopen(pre, "rb");
    assert(f && fseek(f, 0x87268, SEEK_SET) == 0);
    uint8_t bytes[7];
    assert(fread(bytes, 1, 4, f) == 4);
    initial_rng = word(bytes);
    assert(initial_rng == 0x6042ce84);
    assert(fseek(f, 0x82a82, SEEK_SET) == 0 && fread(bytes, 1, 7, f) == 7 &&
           !memcmp(bytes, (uint8_t[]){4, 9, 30, 2, 5, 40, 0}, 7) && fclose(f) == 0);
    f = fopen(draws, "r");
    assert(f);
    char marker[40];
    unsigned n, pc;
    assert(fscanf(f, "%39s%u", marker, &n) == 2 && !strcmp(marker, "CPU_AI_ENGINE_COUNTS_V1") &&
           n == 2);
    for (unsigned i = 0; i < 2; ++i) {
        assert(fscanf(f, "%x%x%x", &counts[i], &original_results[i], &pc) == 3 &&
               pc == (i ? 0x8800f56cu : 0x8800f2ecu));
    }
    unsigned extra;
    assert(fscanf(f, "%x", &extra) == EOF && feof(f) && fclose(f) == 0);
    puts("RAW_FEED immutable82A82/preRNG+two retainedCount inputs verified; conditioned path reuse "
         "only");
}

typedef struct {
    KiGame *g;
    uint8_t sampled[14];
    KiCommandHistory history;
    unsigned slot, stage, reads;
    int round, flags;
} AxisSeen;

static bool axis_seen(void *u, unsigned slot, uint8_t *out) {
    AxisSeen *q = u;
    KiSimulation *s = &q->g->simulation;
    assert(slot == q->slot && s->stage == q->stage && s->tick == 0);
    assert(s->separation_distance_q8 == 16384 && s->axis_x == 256 && s->axis_z == 0);
    assert(fegetround() == q->round && fetestexcept(FE_ALL_EXCEPT) == q->flags);
    assert(!memcmp(&q->history, &q->g->combat.input, sizeof q->history));
    for (unsigned p = 0; p < 2; ++p) {
        assert(word(q->g->cpu_ai_output + 4 * p) == (p == slot ? 0u : word(q->sampled + 4 * p)));
    }
    ++q->reads;
    *out = 0xee;
    return false;
}

static void axis_phase(void) {
    const int modes[] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
    fenv_t saved;
    assert(!fegetenv(&saved));
    unsigned n = 0;
    for (unsigned stage = 0; stage <= 3; stage += 3) {
        for (unsigned slot = 0; slot < 2; ++slot) {
            for (unsigned m = 0; m < 4; ++m) {
                KiGame g, pre, restored;
                init(&g, 1u << slot, true);
                g.simulation.stage = stage;
                g.simulation.fighters[0].x_q8 = 100000;
                g.simulation.fighters[1].x_q8 = 116384;
                g.simulation.fighters[0].depth_q8 = g.simulation.fighters[1].depth_q8 = 0;
                g.simulation.separation_distance_q8 = 123456;
                g.simulation.axis_x = -123;
                g.simulation.axis_z = 77;
                pre = g;
                uint8_t in[14];
                physical(in);
                assert(!fesetround(modes[m]) && !feclearexcept(FE_ALL_EXCEPT) &&
                       !feraiseexcept(FE_INVALID | FE_DIVBYZERO | FE_INEXACT));
                AxisSeen q = {.g = &g,
                              .history = g.combat.input,
                              .slot = slot,
                              .stage = stage,
                              .round = modes[m],
                              .flags = fetestexcept(FE_ALL_EXCEPT)};
                memcpy(q.sampled, in, 14);
                KiCpuAiNativeEngineContext c = {
                    .boundary = {.game = &g, .read_group_34 = axis_seen, .group_read_context = &q}};
                KiCpuAiNativeRawStepResult r = step(&c, in, 1u << slot);
                assert(r.status == KI_CPU_AI_RAW_STEP_ENGINE_STOPPED && r.failed_slot == slot &&
                       r.source_address == 0x8800efc4 && q.reads == 1);
                assert(!memcmp(&g.combat.input, &pre.combat.input, sizeof pre.combat.input) &&
                       g.hud.tick == pre.hud.tick && g.simulation.stage == stage);
                restore(&g, &restored);
                equal_game(&g, &restored);
                restore(&pre, &restored);
                q.g = &restored;
                q.reads = 0;
                c.boundary.game = &restored;
                result_equal(r, step(&c, in, 1u << slot));
                assert(q.reads == 1);
                equal_game(&g, &restored);
                ++n;
            }
        }
    }
    assert(n == 16 && !fesetenv(&saved));
    for (unsigned stage = 0; stage <= 3; stage += 3) {
        for (unsigned kind = 0; kind < 2; ++kind) {
            KiGame g, pre;
            init(&g, 3, false);
            g.simulation.stage = stage;
            g.simulation.separation_distance_q8 = 123456;
            g.simulation.axis_x = -123;
            g.simulation.axis_z = 77;
            if (!kind) {
                g.simulation.fighters[0].x_q8 = 1073741824;
                g.simulation.fighters[1].x_q8 =
                    1073744824; /* raw3000→nearest binary32 gap2944: original retains, not a
                                   fabricated refresh. */
            } else {
                g.simulation.fighters[0].x_q8 = INT32_MIN;
                g.simulation.fighters[1].x_q8 = 0;
            }
            g.simulation.fighters[0].depth_q8 = g.simulation.fighters[1].depth_q8 = 0;
            pre = g;
            Rng rng = {initial_rng, 0, UINT_MAX};
            KiCpuAiNativeEngineContext c = context(&g, &rng);
            uint8_t in[14];
            physical(in);
            KiCpuAiNativeRawStepResult r = step(&c, in, 3);
            assert(r.status == KI_CPU_AI_RAW_STEP_UNBOUND && !r.called_slots &&
                   r.source_address == 0x88000854 && rng.draws == 0 && !memcmp(&g, &pre, sizeof g));
        }
    }
    puts("RAW_FEED exact three-owner preAI phase16 stage0/3×slots×FENV, "
         "source-rounded-retention/invalid-conversion rejects4, partial codec PASS");
}

int main(int argc, char **argv) {
    assert(argc == 4);
    source_inputs(argv[2], argv[3]);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    uint8_t *b = malloc(KI_FX_BYTES);
    assert(b && fread(b, 1, KI_FX_BYTES, f) == KI_FX_BYTES && !ferror(f) && fgetc(f) == EOF &&
           fclose(f) == 0);
    bank = b;
    for (unsigned m = 0; m < 4; ++m) {
        repeat(m);
    }
    order_and_reads();
    draw_failures();
    invalid_and_mask0();
    working_and_eligibility();
    axis_phase();
    assert(!legacy_calls);
    free(b);
    puts(
        "RAW_FEED_PASS actual82A82 repeat5 masks0/1/2/3 "
        "raw32/historyonce/working/codec/checkedfailure exactaxisphase no_synthesis/default/Count");
    return 0;
}
