/* Inactive complete native binding: actual KiGame owners, source boundaries,
 * and optional CONDITIONED replay of retained engine-runtime-v1 case1.
 * CLI: pre-1.bin post-1.bin counts-1.txt [output-postqueue.state]
 * (slot1 Sabre, recorded Count only).
 * No raw RAM reader, actor image, clock or scheduler enters production. */
#include "checkpoint_version.h"
#include "core/ai/cpu_ai_native.h"
#include "core/ai/cpu_ai_timed.h"
#include "core/ai/cpu_ai_data.h"
#include "core/stages.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

enum { STATE_BYTES = 94912, MAX_DRAWS = 4 };

static const uint32_t DIRECT = 0x88082b4eu;

typedef struct {
    uint32_t count, result, caller;
} Draw;

typedef struct {
    uint32_t state;
    Draw draws[MAX_DRAWS];
    unsigned count, index;
} Random;

static uint32_t word(const uint8_t *b) {
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static uint16_t half(const uint8_t *b) {
    return (uint16_t)((unsigned)b[0] | (unsigned)b[1] << 8);
}

static int32_t signed_word(uint32_t v) {
    return v & 0x80000000u ? -1 - (int32_t)~v : (int32_t)v;
}

static void put_word(uint8_t *b, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        b[i] = (uint8_t)(v >> (8u * i));
    }
}

static uint32_t recorded_random(void *opaque) {
    Random *r = opaque;
    assert(r->index < r->count);
    const Draw *d = &r->draws[r->index++];
    uint32_t value = ki_cpu_ai_random_advance(&r->state, d->count);
    assert(value == d->result);
    return value;
}

static void initialize(KiGame *g) {
    memset(g, 0, sizeof(*g));
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
    g->simulation.stage = 0; /* Explicit inactive adapter stage boundary. */
    g->simulation.tick = 123;
    g->simulation.separation_distance_q8 = 0x11000;
    g->combat.round_ticks = 77;
    g->combat.finish_committed = 1;
    g->combat.finishing.type = 99;
    g->combat.finishing.result_ticks = 255;
    g->combat.announcer.ultra_mode = 2;
    g->previous_held[0] = 0x155;
    g->previous_held[1] = 0x2aa;
    for (unsigned p = 0; p < 2; ++p) {
        KiFighter *f = &g->simulation.fighters[p];
        f->action_mask = 0xff;
        f->velocity_y_q8 = f->shadow_height_q8 = 0;
        f->screen_x_q16 = (int32_t)(p * 0x10000u);
        f->motion_axis_x = 11;
        f->motion_axis_z = 22;
        g->combat.players[p].flags = g->combat.players[p].command_gate = 0;
        g->combat.players[p].script = 0x88040000u + p * 4u;
        g->combat.commands[p].received_metadata = (uint8_t)(0x5au + p);
        g->combat.commands[p].queued_action = 0;
        g->combat.commands[p].hits = 0;
        g->combat.vitals[p].life_q8 = 0x7000;
        g->combat.vitals[p].second_bar = 0;
        g->combat.vitals[p].danger = 1;
        g->combat.ai_actors[p] = (KiActorAiState){17, 0xcc, {0, 0, 2}};
        g->combat.guards[p] = (KiGuardState){0};
        g->combat.cancels[p] = (KiCancelState){0x7fff, 0xffff, 0xdeadbeefu};
    }
    memset(g->cpu_ai_output, 0xa5, sizeof(g->cpu_ai_output));
    g->cpu_ai_globals = (KiCpuAiNativeSharedGlobals){.difficulty = {13, 0xfc, 0x8808bc00u},
                                                     .global_danger = 87,
                                                     .selection_latch = {99, 0x12, 0x34, 0x56},
                                                     .opponent_size = 77};
}

static KiCpuAiNativeEngineContext bind(KiGame *g, unsigned slot) {
    put_word(g->cpu_ai_state.records[slot].bytes, DIRECT);
    return (KiCpuAiNativeEngineContext){.boundary = {.game = g, .self_slot = slot},
                                        .world_axis_x = 0x81234567u,
                                        .world_axis_z = 0x7abcdeffu};
}

/* Allow the shared state changes already source-tested by lower-level modules;
 * all remaining KiGame bytes must match these explicit source owner effects. */
static KiGame entry_expected(const KiGame *before, const KiGame *after, unsigned slot) {
    KiGame e = *before;
    e.cpu_ai_state = after->cpu_ai_state;
    memset(e.cpu_ai_output + slot * 4u, 0, 4);
    e.cpu_ai_output[slot * 4u + 8u] = e.cpu_ai_output[slot * 4u + 9u] = 0;
    const KiVitalState *v = &before->combat.vitals[1u - slot];
    e.cpu_ai_globals.global_danger = (uint8_t)(v->second_bar && v->life_q8 < 0x2000);
    e.cpu_ai_globals.selection_latch[0] = 0;
    /* Existing pinned source size table: original TJ2=5, Sabre8=11. */
    e.cpu_ai_globals.opponent_size = (uint8_t)(slot ? 5 : 11);
    e.combat.ai_actors[slot].history_cursor =
        (uint8_t)(((unsigned)before->combat.ai_actors[slot].history_cursor + 1u) & 127u);
    e.combat.ai_actors[slot].hint.cooldown = 1;
    return e;
}

static void exact_game(const KiGame *actual, const KiGame *expected) {
    if (memcmp(actual, expected, sizeof(*actual))) {
        const unsigned char *a = (const unsigned char *)actual,
                            *e = (const unsigned char *)expected;
        for (size_t i = 0; i < sizeof(*actual); ++i) {
            if (a[i] != e[i]) {
                fprintf(stderr, "KiGame first difference at native offset %zu: %02x != %02x\n", i,
                        a[i], e[i]);
                break;
            }
        }
        assert(0 && "actual game owner or unrelated canary differs");
    }
}

static void codec_roundtrip(const KiGame *game) {
    uint8_t saved[KI_GAME_STATE_CAPACITY], again[KI_GAME_STATE_CAPACITY];
    KiGame restored;
    initialize(&restored);
    assert(ki_game_save(game, saved, sizeof(saved)) == STATE_BYTES &&
           word(saved + 4) == CHECKPOINT_VERSION);
    assert(ki_game_load(&restored, saved, STATE_BYTES));
    assert(ki_game_save(&restored, again, sizeof(again)) == STATE_BYTES);
    assert(!memcmp(saved, again, STATE_BYTES));
}

static void queue_codec(const KiGame *game, unsigned slot) {
    codec_roundtrip(game); /* Legitimate AI BF25 with no morph survives restore. */
    assert(!game->combat.commands[slot].morph_character &&
           game->combat.commands[slot].queued_action == 0x25);
    for (unsigned invalid = 0; invalid < 2; ++invalid) {
        KiGame source = *game, destination;
        initialize(&destination);
        KiGame untouched = destination;
        if (!invalid) {
            unsigned count = ki_combat_action_count(source.simulation.fighters[slot].character);
            assert(count <= UINT8_MAX);
            source.combat.commands[slot].queued_action = (uint8_t)count;
        } else {
            source.combat.commands[slot].morph_palette = 1;
        }
        uint8_t saved[KI_GAME_STATE_CAPACITY];
        /* Encoder supplies an authentic current header/digest; only the native
         * owner admission is invalid, not the transport or checksum. */
        assert(ki_game_save(&source, saved, sizeof(saved)) == STATE_BYTES);
        assert(!ki_game_load(&destination, saved, STATE_BYTES));
        exact_game(&destination, &untouched);
    }
}

static void exact_diagnostics(const KiCpuAiEngineResult *a, const KiCpuAiEngineResult *b) {
    assert(a->event == b->event && a->stage == b->stage && a->stage_status == b->stage_status &&
           a->source_address == b->source_address && a->read_address == b->read_address &&
           a->local_pc == b->local_pc);
}

static void exact_decision(const KiCpuAiNativeDecisionResult *a,
                           const KiCpuAiNativeDecisionResult *b) {
    exact_diagnostics(&a->engine, &b->engine);
    assert(a->self_slot == b->self_slot && !memcmp(a->output14, b->output14, sizeof(a->output14)) &&
           !memcmp(a->queued_action, b->queued_action, sizeof(a->queued_action)));
}

static void canonical_decision(const KiCpuAiNativeDecisionResult *r, const KiGame *game,
                               unsigned selected) {
    assert(r->self_slot == selected && !memcmp(r->output14, game->cpu_ai_output, 14));
    for (unsigned slot = 0; slot < 2; ++slot) {
        assert(r->queued_action[slot] == game->combat.commands[slot].queued_action);
        assert(ki_cpu_ai_native_decision_controls(r, slot) ==
               word(game->cpu_ai_output + slot * 4u));
        assert(ki_cpu_ai_native_decision_releases(r, slot) ==
               half(game->cpu_ai_output + 8u + slot * 4u));
    }
}

/* Both output forms and both unsupported forms replay from the actual codec.
 * No RNG is reached in these cases; the original fixture below separately
 * restores its caller-owned recorded Count/RNG stream. */
static void decision_results(void) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned kind = 0; kind < 4; ++kind) {
            KiGame game;
            initialize(&game);
            KiCpuAiNativeEngineContext ctx = bind(&game, slot);
            if (kind == 1) { /* Timed8 emits the full cached word, including upper bits. */
                uint8_t *record = game.cpu_ai_state.records[slot].bytes;
                record[4] = 8;
                record[5] = 7;
                put_word(record + 8, 0x81234567u);
            } else if (kind == 2) { /* BF is written before the missing RNG stop. */
                game.combat.commands[slot].hits = 3;
                game.combat.players[1u - slot].flags = 0x10;
                game.combat.vitals[1u - slot].danger = 0;
                game.combat.vitals[1u - slot].second_bar = 1;
                game.combat.vitals[1u - slot].life_q8 = 0x1fff;
            } else if (kind == 3) { /* A nonzero failed read address must survive. */
                put_word(game.cpu_ai_state.records[slot].bytes, 0x8807fbf2u);
            }
            KiGame bare = game, restored, unrelated;
            initialize(&restored);
            initialize(&unrelated);
            uint8_t checkpoint[KI_GAME_STATE_CAPACITY], after[KI_GAME_STATE_CAPACITY],
                again[KI_GAME_STATE_CAPACITY];
            assert(ki_game_save(&game, checkpoint, sizeof(checkpoint)) == STATE_BYTES);
            assert(ki_game_load(&restored, checkpoint, STATE_BYTES));
            KiCpuAiNativeEngineContext cb = ctx, cr = ctx, cu = bind(&unrelated, 1u - slot);
            cb.boundary.game = &bare;
            cr.boundary.game = &restored;
            KiCpuAiEngineResult diagnostics = ki_cpu_ai_native_engine_game(&cb);
            KiCpuAiNativeDecisionResult first = ki_cpu_ai_native_decide_game(&ctx);
            exact_diagnostics(&first.engine, &diagnostics);
            exact_game(&game, &bare);
            canonical_decision(&first, &game, slot);
            assert(first.output14[10] == 0xa5 && first.output14[11] == 0xa5);
            assert(ki_cpu_ai_native_decision_releases(&first, 1u - slot) == 0xa5a5);
            if (kind == 1) {
                assert(first.engine.event == KI_CPU_AI_ENGINE_RETURN &&
                       ki_cpu_ai_native_decision_controls(&first, slot) == 0x81234567u);
            }
            if (kind == 0 || kind == 2) {
                assert(first.queued_action[slot] == 0x25);
            }
            if (kind >= 2) {
                assert(first.engine.event == KI_CPU_AI_ENGINE_UNSUPPORTED);
            }
            (void)ki_cpu_ai_native_decide_game(&cu);
            KiCpuAiNativeDecisionResult replay = ki_cpu_ai_native_decide_game(&cr);
            canonical_decision(&replay, &restored, slot);
            exact_decision(&first, &replay);
            assert(ki_game_save(&game, after, sizeof(after)) == STATE_BYTES);
            assert(ki_game_save(&restored, again, sizeof(again)) == STATE_BYTES &&
                   !memcmp(after, again, STATE_BYTES));
        }
    }
}

/* AI-07.41: actual original Mountain Temple stage3 (the reset value) runs the same call
 * as stage0; only the stage owner differs afterwards. */
static void stage3_admission(void) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        KiGame zero, three;
        initialize(&zero);
        initialize(&three);
        three.simulation.stage = 3;
        KiCpuAiNativeEngineContext cz = bind(&zero, slot), c3 = bind(&three, slot);
        KiCpuAiEngineResult rz = ki_cpu_ai_native_engine_game(&cz);
        KiCpuAiEngineResult r3 = ki_cpu_ai_native_engine_game(&c3);
        assert(rz.event == r3.event && rz.stage == r3.stage && rz.stage_status == r3.stage_status &&
               rz.source_address == r3.source_address && rz.local_pc == r3.local_pc &&
               rz.read_address == r3.read_address);
        three.simulation.stage = 0;
        exact_game(&three, &zero);
    }
    KiGame reset;
    assert(ki_game_reset_players(&reset, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
    assert(reset.simulation.stage == KI1_STAGE_MOUNTAIN_TEMPLE);
}

/* Original predicate at7F1C8: op2,+2C,mask40,expected0,branch7F1D6.
 * Taken reaches policy/RNG; untaken sets control4/value0E=20 before its missing
 * RNG stop. Contradictory self/opponent flags reject a wrong owner/slot;
 * upper scalar bits must not change the original byte predicate. */
static void actor_byte_binding(void) {
    static const uint32_t flags[] = {0, 0x40, 0x100, 0x140, 0x1ff};
    static const uint8_t program[] = {2, 0x2c, 0x40, 0, 0xd6, 0xf1, 7, 0x88};
    for (unsigned i = 0; i < sizeof(program); ++i) {
        uint8_t byte = 0;
        assert(ki_cpu_ai_data_read_byte(NULL, 0x8807f1c8u + i, &byte) && byte == program[i]);
    }
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned i = 0; i < sizeof(flags) / sizeof(*flags); ++i) {
            KiGame g;
            initialize(&g);
            KiCpuAiNativeEngineContext ctx = bind(&g, slot);
            put_word(g.cpu_ai_state.records[slot].bytes, 0x8807f1c8u);
            bool taken = !(flags[i] & 0x40u);
            g.combat.players[1u - slot].flags = flags[i];
            g.combat.players[slot].flags = taken ? 0x40 : 0;
            g.simulation.fighters[1u - slot].animation = taken ? 0x40 : 0;
            KiGame before = g;
            KiCpuAiEngineResult r = ki_cpu_ai_native_engine_game(&ctx);
            assert(r.event == KI_CPU_AI_ENGINE_UNSUPPORTED && !r.read_address);
            assert(r.local_pc == (taken ? 0x8807f1d6u : 0x8807f1d0u));
            assert(r.source_address == (taken ? 0x8800f2e4u : 0x8800f8c0u));
            assert(r.stage == (taken ? KI_CPU_AI_ENGINE_POLICY : KI_CPU_AI_ENGINE_INITIAL));
            const uint8_t *record = g.cpu_ai_state.records[slot].bytes;
            assert(word(record) == (taken ? 0x8807f1c8u : 0x8807f1d0u));
            assert(record[4] == (taken ? 2 : 4) && record[0x0e] == (taken ? 0 : 0x20));
            KiGame expected = entry_expected(&before, &g, slot);
            if (taken) {
                expected.combat.ai_actors[slot].hint.cooldown = 0; /* f23c */
            }
            exact_game(&g, &expected);
        }
        /* An original op2 predicate requesting +00 still stops at FB30, even
         * though character00 has a typed VM projection for other consumers. */
        KiGame g;
        initialize(&g);
        KiCpuAiNativeEngineContext ctx = bind(&g, slot);
        put_word(g.cpu_ai_state.records[slot].bytes, 0x8807fbf2u);
        KiGame before = g;
        KiCpuAiEngineResult r = ki_cpu_ai_native_engine_game(&ctx);
        assert(r.event == KI_CPU_AI_ENGINE_UNSUPPORTED && r.stage == KI_CPU_AI_ENGINE_INITIAL);
        assert(r.stage_status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ &&
               r.source_address == 0x8800fb30u && r.local_pc == 0x8807fbf2u);
        assert(r.read_address == 0x8808bc00u + (1u - slot) * 0x100u);
        assert(word(g.cpu_ai_state.records[slot].bytes) == 0x8807fbf2u &&
               g.cpu_ai_state.records[slot].bytes[4] == 2);
        KiGame expected = entry_expected(&before, &g, slot);
        exact_game(&g, &expected);
    }
}

static void source_boundaries(void) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        KiGame g;
        initialize(&g);
        KiCpuAiNativeEngineContext ctx = bind(&g, slot);
        int target_facing = slot ? -1 : 1;
        g.simulation.fighters[slot].facing = -target_facing;
        KiGame before = g;
        KiCpuAiEngineResult r = ki_cpu_ai_native_engine_game(&ctx);
        assert(r.event == KI_CPU_AI_ENGINE_RETURN_QUEUED && r.stage == KI_CPU_AI_ENGINE_INITIAL);
        assert(r.source_address == 0x8800f3ecu && r.local_pc == DIRECT + 2u && !r.read_address);
        KiGame e = entry_expected(&before, &g, slot);
        e.combat.commands[slot].queued_action = 0x25;
        e.simulation.fighters[slot].facing = target_facing;
        e.simulation.fighters[slot].motion_axis_x = signed_word(ctx.world_axis_x);
        e.simulation.fighters[slot].motion_axis_z = signed_word(ctx.world_axis_z);
        exact_game(&g, &e);
        assert(word(g.cpu_ai_state.records[slot].bytes) == DIRECT + 2u);
        assert(g.cpu_ai_state.records[slot].bytes[4] == 6 &&
               !g.cpu_ai_state.records[slot].bytes[5]);
        assert(g.cpu_ai_state.selector.bytes[0x66e] == 1);
        queue_codec(&g, slot);

        const uint32_t stops[] = {0x8800f990u, 0x8800f980u, 0x8800f960u, 0x8800f970u};
        for (unsigned gate = 0; gate < 4; ++gate) {
            initialize(&g);
            ctx = bind(&g, slot);
            g.combat.finishing.type = 0;
            g.combat.announcer.ultra_mode = 0;
            if (gate == 0) {
                g.cpu_ai_state.reserved[9] = 1; /* Entry LBU passes; LHU blocks. */
            }
            if (gate == 1) {
                g.cpu_ai_state.reserved[11] = 0x80; /* High9F12 is authoritative. */
            }
            if (gate == 2) {
                ctx.danger_lock = 1;
            }
            if (gate == 3) {
                ctx.result_ticks = 1;
            }
            before = g;
            r = ki_cpu_ai_native_engine_game(&ctx);
            assert(r.event == KI_CPU_AI_ENGINE_RETURN_WAIT && r.stage == KI_CPU_AI_ENGINE_INITIAL);
            assert(r.source_address == stops[gate] && r.local_pc == DIRECT && !r.read_address);
            e = entry_expected(&before, &g, slot);
            exact_game(&g, &e);
            assert(g.cpu_ai_state.reserved[8] == 0 &&
                   g.cpu_ai_state.reserved[9] == before.cpu_ai_state.reserved[9] &&
                   g.cpu_ai_state.reserved[11] == before.cpu_ai_state.reserved[11]);
        }
    }
    KiGame g;
    initialize(&g);
    KiCpuAiNativeEngineContext ctx = bind(&g, 1);
    g.combat.commands[1].hits = 3;
    g.combat.players[0].flags = 0x10;
    g.combat.vitals[0].danger = 0;
    g.combat.vitals[0].second_bar = 1;
    g.combat.vitals[0].life_q8 = 0x1fff;
    KiGame before = g;
    KiCpuAiEngineResult r = ki_cpu_ai_native_engine_game(&ctx);
    assert(r.event == KI_CPU_AI_ENGINE_UNSUPPORTED && r.stage == KI_CPU_AI_ENGINE_INITIAL);
    assert(r.stage_status == KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM &&
           r.source_address == 0x8800fa68u);
    assert(r.local_pc == DIRECT && !r.read_address);
    KiGame e = entry_expected(&before, &g, 1);
    e.combat.commands[1].queued_action = 0x25;
    exact_game(&g, &e); /* BF published; opponent47/facing/points still untouched. */

    initialize(&g);
    ctx = bind(&g, 1);
    uint8_t *record = g.cpu_ai_state.records[1].bytes;
    record[4] = 4;
    record[5] = 7;
    record[0x0a] = 1;
    record[0x15] = 35;
    before = g;
    r = ki_cpu_ai_native_engine_game(&ctx);
    assert(r.event == KI_CPU_AI_ENGINE_RETURN && r.stage == KI_CPU_AI_ENGINE_TIMED);
    assert(r.source_address == 0x8800f3ecu && r.local_pc == DIRECT && !r.read_address);
    assert(record[0x15] == 36 && !record[5]);
    e = entry_expected(&before, &g, 1);
    e.combat.cancels[1].mask = e.combat.cancels[1].pressed = 0;
    exact_game(&g, &e); /* Shared engine callbacks clear both halves, preserve +64. */
}

static void hit_counter_binding(void) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned hits = 0; hits <= UINT8_MAX; ++hits) {
            KiGame game;
            initialize(&game);
            KiCpuAiNativeEngineContext ctx = bind(&game, slot);
            game.combat.commands[slot].hits = hits;
            game.combat.commands[1 - slot].hits = UINT8_MAX - hits;
            game.combat.players[1 - slot].flags = 0x10;
            game.combat.vitals[1 - slot].danger = 0;
            game.combat.vitals[1 - slot].second_bar = 1;
            game.combat.vitals[1 - slot].life_q8 = 0x1fff;
            KiCpuAiEngineResult r = ki_cpu_ai_native_engine_game(&ctx);
            assert(game.combat.commands[slot].queued_action == 0x25);
            assert(r.stage == KI_CPU_AI_ENGINE_INITIAL);
            if (hits < 3) {
                assert(r.event == KI_CPU_AI_ENGINE_RETURN_QUEUED);
            } else {
                assert(r.event == KI_CPU_AI_ENGINE_UNSUPPORTED &&
                       r.stage_status == KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM &&
                       r.source_address == 0x8800fa68u);
            }
        }
    }
}

static void danger_timer_binding(void) {
    const unsigned timers[] = {79, 80, UINT16_MAX, 65536, 65536 + 80, UINT32_MAX};
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned guard = 0; guard < 3; ++guard) {
            for (unsigned i = 0; i < sizeof timers / sizeof *timers; ++i) {
                KiGame game;
                initialize(&game);
                KiCpuAiNativeEngineContext ctx = bind(&game, slot);
                uint8_t *record = game.cpu_ai_state.records[slot].bytes;
                record[4] = 39;
                record[5] = 7;
                record[0x0a] = 1;
                record[0x15] = 0;
                game.combat.commands[1 - slot].finish = guard != 0;
                game.combat.vitals[1 - slot].danger = guard != 1;
                game.combat.vitals[1 - slot].danger_ticks = timers[i];
                KiCpuAiEngineResult r = ki_cpu_ai_native_engine_game(&ctx);
                assert(game.combat.vitals[1 - slot].danger_ticks == timers[i]);
                if (guard != 2 || timers[i] < 80) {
                    /* Skip the finisher and advance to DIRECT. */
                    assert(r.event == KI_CPU_AI_ENGINE_RETURN_QUEUED &&
                           r.stage == KI_CPU_AI_ENGINE_INITIAL && !record[5]);
                } else if (timers[i] <= UINT16_MAX) {
                    assert(r.event == KI_CPU_AI_ENGINE_RETURN &&
                           r.stage == KI_CPU_AI_ENGINE_TIMED && record[5] == 6);
                } else {
                    assert(r.event == KI_CPU_AI_ENGINE_UNSUPPORTED &&
                           r.stage == KI_CPU_AI_ENGINE_TIMED && record[5] == 7);
                    assert(r.stage_status == KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT &&
                           r.source_address == 0x88010494u);
                }
            }
        }
    }
}

static void restore_interleave(void) {
    KiGame a, b, other;
    initialize(&a);
    KiCpuAiNativeEngineContext ca = bind(&a, 1);
    uint8_t saved[KI_GAME_STATE_CAPACITY], expected[KI_GAME_STATE_CAPACITY],
        actual[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(&a, saved, sizeof(saved)) == STATE_BYTES &&
           word(saved + 4) == CHECKPOINT_VERSION);
    initialize(&b);
    assert(ki_game_load(&b, saved, STATE_BYTES));
    KiCpuAiNativeEngineContext cb = ca;
    cb.boundary.game = &b;
    initialize(&other);
    KiCpuAiNativeEngineContext co = bind(&other, 0);
    co.world_axis_x = 123;
    co.world_axis_z = 456;
    KiCpuAiEngineResult ra = ki_cpu_ai_native_engine_game(&ca);
    (void)ki_cpu_ai_native_engine_game(&co);
    KiCpuAiEngineResult rb = ki_cpu_ai_native_engine_game(&cb);
    exact_diagnostics(&ra, &rb);
    assert(ki_game_save(&a, expected, sizeof(expected)) == STATE_BYTES);
    assert(ki_game_save(&b, actual, sizeof(actual)) == STATE_BYTES &&
           !memcmp(actual, expected, STATE_BYTES));
    assert(other.combat.commands[0].queued_action == 0x25 &&
           other.simulation.fighters[0].motion_axis_x == 123 &&
           a.simulation.fighters[1].motion_axis_x != 123);
}

static void ram_bytes(FILE *file, uint32_t address, void *bytes, size_t count) {
    assert(address >= 0x88000000u && (size_t)(address - 0x88000000u) + count <= 0x800000u);
    assert(!fseek(file, (long)(address - 0x88000000u), SEEK_SET));
    assert(fread(bytes, 1, count, file) == count);
}

static uint32_t ram_value(FILE *file, uint32_t address, unsigned width) {
    uint8_t b[4] = {0};
    assert(width <= 4);
    ram_bytes(file, address, b, width);
    return word(b);
}

static void load_actor(KiGame *g, unsigned p, const uint8_t *b) {
    KiFighter *f = &g->simulation.fighters[p];
    unsigned character = ki_character_native(b[0]);
    assert(character < KI_CHARACTER_COUNT);
    f->character = (uint8_t)character;
    assert(b[0x24] == 2 || b[0x24] == 0xfe);
    f->facing = b[0x24] == 2 ? 1 : -1;
    f->screen_x_q16 = signed_word(word(b + 0x68));
    f->velocity_y_q8 = signed_word(word(b + 0x10));
    f->shadow_height_q8 = signed_word(word(b + 0x98));
    f->velocity_x_q8 = signed_word(word(b + 0x28));
    f->motion_axis_x = signed_word(word(b + 0x74));
    f->motion_axis_z = signed_word(word(b + 0x78));
    f->action_mask = half(b + 0x50);
    f->command_mask = half(b + 0x52);
    f->guard_interrupt = (b[0x2e] & 2u) != 0;
    f->boundary_hold = b[0xde];
    g->combat.players[p].flags = b[0x2c];
    g->combat.players[p].command_gate = b[0xa8];
    g->combat.players[p].script = word(b + 0x20);
    g->combat.vitals[p].life_q8 = half(b + 0x54);
    g->combat.vitals[p].second_bar = b[0x8f];
    g->combat.vitals[p].danger = b[0xe4];
    g->combat.vitals[p].danger_ticks = half(b + 0x92);
    g->combat.guards[p] =
        (KiGuardState){.source = b[0x5c], .kind = b[0x5d], .ticks = b[0x5f], .source_air = b[0x27]};
    g->combat.ai_actors[p] = (KiActorAiState){b[0xd4], b[0xd5], {b[0xd6], b[0xd7], b[0xd8]}};
    g->combat.commands[p].finish = b[0x91];
    g->combat.commands[p].hits = b[0x8d];
    g->combat.commands[p].received_metadata = b[0x47];
    g->combat.commands[p].queued_action = b[0xbf];
    g->combat.cancels[p].mask = half(b + 0x60);
    g->combat.cancels[p].pressed = half(b + 0x62);
}

static void load_counts(Random *r, const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    char tag[40];
    assert(fscanf(file, "%39s %x", tag, &r->count) == 2 && !strcmp(tag, "CPU_AI_ENGINE_COUNTS_V1"));
    assert(r->count == 2 && r->count <= MAX_DRAWS);
    for (unsigned i = 0; i < r->count; ++i) {
        Draw *d = &r->draws[i];
        assert(fscanf(file, "%" SCNx32 " %" SCNx32 " %" SCNx32, &d->count, &d->result,
                      &d->caller) == 3);
    }
    assert(r->draws[0].caller == 0x8800f2ecu && r->draws[1].caller == 0x8800f56cu);
    char extra[2];
    assert(fscanf(file, "%1s", extra) == EOF && !ferror(file) && !fclose(file));
}

static void original(const char *pre_path, const char *post_path, const char *counts_path,
                     const char *export_path) {
    FILE *pre = fopen(pre_path, "rb"), *post = fopen(post_path, "rb");
    assert(pre && post);
    KiGame g;
    initialize(&g);
    KiCpuAiNativeEngineContext ctx = bind(&g, 1);
    ram_bytes(pre, 0x88089cc8u, &g.cpu_ai_state, sizeof(g.cpu_ai_state));
    ram_bytes(pre, 0x88087280u, g.cpu_ai_output, sizeof(g.cpu_ai_output));
    uint8_t raw[2][256];
    ram_bytes(pre, 0x8808bc00u, raw, sizeof(raw));
    for (unsigned p = 0; p < 2; ++p) {
        load_actor(&g, p, raw[p]);
    }
    ctx.boundary.round_ticks = (uint8_t)ram_value(pre, 0x88086228u, 1);
    ctx.boundary.result_owner = (uint8_t)ram_value(pre, 0x88088522u, 1);
    ctx.danger_lock = (uint8_t)ram_value(pre, 0x88088521u, 1);
    ctx.result_ticks = (uint8_t)ram_value(pre, 0x88088523u, 1);
    ctx.world_axis_x = ram_value(pre, 0x88087b4cu, 4);
    ctx.world_axis_z = ram_value(pre, 0x88087b50u, 4);
    g.simulation.separation_distance_q8 = signed_word(ram_value(pre, 0x880861f4u, 4));
    KiCpuAiNativeSharedGlobals *shared = &g.cpu_ai_globals;
    shared->difficulty = (KiCpuAiDifficultyState){(uint8_t)ram_value(pre, 0x8808dc2cu, 1),
                                                  (uint8_t)ram_value(pre, 0x8808dc2eu, 1),
                                                  ram_value(pre, 0x88088578u, 4)};
    shared->global_danger = (uint8_t)ram_value(pre, 0x8808623cu, 1);
    shared->opponent_size = (uint8_t)ram_value(pre, 0x88088518u, 1);
    ram_bytes(pre, 0x88087b78u, shared->selection_latch, 4);
    Random rng = {.state = ram_value(pre, 0x88087268u, 4)};
    load_counts(&rng, counts_path);
    ctx.boundary.random = recorded_random;
    ctx.boundary.random_context = &rng;
    codec_roundtrip(&g); /* The conditioned native pre-call owners are codec-valid. */
    uint8_t checkpoint[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(&g, checkpoint, sizeof(checkpoint)) == STATE_BYTES);
    Random replay_rng = rng; /* External RNG/Count ownership is not in KiGame. */
    KiGame expected = g;
    ram_bytes(post, 0x88089cc8u, &expected.cpu_ai_state, sizeof(expected.cpu_ai_state));
    ram_bytes(post, 0x88087280u, expected.cpu_ai_output, sizeof(expected.cpu_ai_output));
    expected.cpu_ai_globals.global_danger = (uint8_t)ram_value(post, 0x8808623cu, 1);
    expected.cpu_ai_globals.opponent_size = (uint8_t)ram_value(post, 0x88088518u, 1);
    ram_bytes(post, 0x88087b78u, expected.cpu_ai_globals.selection_latch, 4);
    ram_bytes(post, 0x8808bc00u, raw, sizeof(raw));
    for (unsigned p = 0; p < 2; ++p) {
        const uint8_t *b = raw[p];
        KiFighter *f = &expected.simulation.fighters[p];
        f->facing = b[0x24] == 2 ? 1 : -1;
        f->motion_axis_x = signed_word(word(b + 0x74));
        f->motion_axis_z = signed_word(word(b + 0x78));
        expected.combat.commands[p].received_metadata = b[0x47];
        expected.combat.commands[p].queued_action = b[0xbf];
        expected.combat.ai_actors[p].history_cursor = b[0xd4];
        expected.combat.ai_actors[p].hint = (KiCpuAiHint){b[0xd6], b[0xd7], b[0xd8]};
        expected.combat.players[p].script = word(b + 0x20);
        expected.combat.cancels[p].mask = half(b + 0x60);
        expected.combat.cancels[p].pressed = half(b + 0x62);
    }
    KiCpuAiNativeDecisionResult decision = ki_cpu_ai_native_decide_game(&ctx);
    KiCpuAiEngineResult r = decision.engine;
    assert(r.event == KI_CPU_AI_ENGINE_RETURN_QUEUED && r.stage == KI_CPU_AI_ENGINE_INITIAL);
    assert(r.local_pc == DIRECT + 2u && r.source_address == 0x8800f3ecu && !r.read_address);
    assert(rng.index == 2 && rng.state == ram_value(post, 0x88087268u, 4));
    exact_game(&g, &expected);
    canonical_decision(&decision, &g, 1);
    KiGame replay_game, other;
    initialize(&replay_game);
    initialize(&other);
    assert(ki_game_load(&replay_game, checkpoint, STATE_BYTES));
    KiCpuAiNativeEngineContext replay_context = ctx, other_context = bind(&other, 0);
    replay_context.boundary.game = &replay_game;
    replay_context.boundary.random_context = &replay_rng;
    (void)ki_cpu_ai_native_decide_game(&other_context);
    KiCpuAiNativeDecisionResult replay = ki_cpu_ai_native_decide_game(&replay_context);
    exact_decision(&decision, &replay);
    exact_game(&replay_game, &expected);
    assert(replay_rng.index == rng.index && replay_rng.state == rng.state);
    codec_roundtrip(&g); /* Queue state is real persistent game state too. */
    assert(shared->difficulty.effective_level == ram_value(post, 0x8808dc2cu, 1));
    assert(shared->difficulty.adjustment == ram_value(post, 0x8808dc2eu, 1));
    assert(shared->difficulty.special_actor == ram_value(post, 0x88088578u, 4));
    assert(fclose(pre) == 0 && fclose(post) == 0);
    if (export_path) {
        uint8_t saved[KI_GAME_STATE_CAPACITY];
        assert(ki_game_save(&g, saved, sizeof(saved)) == STATE_BYTES);
        FILE *file = fopen(export_path, "wb");
        assert(file);
        assert(fwrite(saved, 1, STATE_BYTES, file) == STATE_BYTES && !fclose(file));
    }
    puts("CONDITIONED_NATIVE_ENGINE slot1 state2368 output14 canonical_globals typed_actor_writes "
         "canaries exact actualCount_draws2 no_live_clock");
}

int main(int argc, char **argv) {
    assert(argc == 1 || argc == 4 || argc == 5);
    source_boundaries();
    stage3_admission();
    actor_byte_binding();
    decision_results();
    hit_counter_binding();
    danger_timer_binding();
    restore_interleave();
    if (argc >= 4) {
        original(argv[1], argv[2], argv[3], argc == 5 ? argv[4] : NULL);
    }
    puts("NATIVE_ENGINE_BOUNDARIES both_slots changed_facing_points canonical_locks partial_BF "
         "split60 restore_interleave passed AI_inactive");
    return 0;
}
