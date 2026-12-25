/* Inactive adapter: actual KiGame owners, source-boundary contexts and one
 * CONDITIONED native mapping of a contiguous natural original entry/interrupt
 * pair. No native Count, autonomous CPU, actor pool or full actor image claim.
 * Optional CLI: entry-pre.bin interrupt-post.bin [accepted-v59-state.bin]
 * (slot1 original Sabre; both explicit and canonical game bindings). */
#include "checkpoint_version.h"
#include "core/ai/cpu_ai_native.h"
#include "core/ai/cpu_ai_data.h"
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    KiGame game;
    KiCpuAiState state;
    uint8_t output[14], danger, latch, size;
    KiCpuAiEntryGlobals entry_globals;
    KiCpuAiInterruptGlobals interrupt_globals;
    KiCpuAiNativeContext context;
} Fixture;

static uint32_t word(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put_word(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(value >> (8u * i));
    }
}

static int32_t signed_word(uint32_t value) {
    return value & 0x80000000u ? -1 - (int32_t)~value : (int32_t)value;
}

static void initialize(Fixture *f, unsigned slot) {
    memset(f, 0, sizeof(*f));
    assert(ki_game_reset_players(&f->game, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
    f->danger = 87;
    f->latch = 99;
    f->size = 77;
    memset(f->output, 0xa5, sizeof(f->output));
    f->entry_globals =
        (KiCpuAiEntryGlobals){.global_danger = &f->danger, .selection_latch = &f->latch};
    f->interrupt_globals =
        (KiCpuAiInterruptGlobals){.effective_level = 13, .opponent_size = &f->size};
    f->context = (KiCpuAiNativeContext){.combat = &f->game.combat,
                                        .simulation = &f->game.simulation,
                                        .state = &f->state,
                                        .output14 = f->output,
                                        .entry_globals = &f->entry_globals,
                                        .interrupt_globals = &f->interrupt_globals,
                                        .self_slot = slot};
}

static KiCpuAiInterruptResult run(Fixture *f, KiCpuAiInterruptEvent expected) {
    KiCpuAiNativeResult result = ki_cpu_ai_native_begin(&f->context);
    assert(result.entry.status == KI_CPU_AI_ENTRY_READY && result.interruption_ran);
    assert(result.interruption.event == expected);
    return result.interruption;
}

static void entry_and_freeze(void) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned retained = 0; retained < 2; ++retained) {
            Fixture f;
            initialize(&f, slot);
            f.game.combat.freeze_ticks = 5;
            f.game.simulation.freeze_actors = true;
            f.game.simulation.fighters[slot].frozen = true;
            f.game.combat.players[slot].flags = 0x1a5;
            f.game.combat.players[1 - slot].flags = 0x14a;
            f.game.combat.guards[slot] = (KiGuardState){
                .source = 257, .kind = 0x185, .ticks = 259, .source_air = retained ? 255 : 0};
            f.game.combat.ai_actors[slot].history_cursor = 255;
            f.game.combat.ai_actors[slot].hint = (KiCpuAiHint){17, 2, 1};
            f.game.combat.cancels[slot].mask = 0x8001;
            f.game.combat.cancels[slot].pressed = 0x1234;
            f.state.records[1].bytes[0x18] = 0xe1;
            run(&f, KI_CPU_AI_INTERRUPT_POLICY);
            assert(f.game.combat.ai_actors[slot].history_cursor == 0);
            assert(f.game.combat.ai_actors[1 - slot].history_cursor == 0);
            assert(f.state.records[slot].bytes[0x10] == 0xa5);
            assert(f.state.history[slot * 128] == (retained ? 0 : 0x95));
            assert(f.state.history[slot * 128 + 0x100] == 0xaa);
            if (!slot) {
                assert(f.state.selector.bytes[0x0c] == 0xe1); /* Unmasked alias. */
            }
            assert(f.game.combat.guards[slot].ticks == 259 && f.game.combat.freeze_ticks == 5);
            assert(f.game.combat.ai_actors[slot].hint.delay == 1);
            assert(f.game.combat.cancels[slot].mask == 0x8001 &&
                   f.game.combat.cancels[slot].pressed == 0x1234);
        }
    }
    for (unsigned gate = 0; gate < 3; ++gate) {
        Fixture f;
        initialize(&f, 1);
        if (gate == 0) {
            f.entry_globals.round_ticks = 33;
        }
        if (gate == 1) {
            f.entry_globals.result_owner = 1;
        }
        if (gate == 2) {
            f.state.reserved[8] = 1;
        }
        f.game.combat.ai_actors[1].history_cursor = 255;
        KiCpuAiNativeResult result = ki_cpu_ai_native_begin(&f.context);
        assert(result.entry.status == KI_CPU_AI_ENTRY_RETURN && !result.interruption_ran);
        assert(f.game.combat.ai_actors[1].history_cursor == 255 && !f.latch && !f.danger);
        for (unsigned i = 4; i < 8; ++i) {
            assert(f.output[i] == 0);
        }
        assert(!f.output[12] && !f.output[13] && f.output[8] == 0xa5);
    }
}

static void native_stops_and_writes(void) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        Fixture f;
        initialize(&f, slot);
        KiActorAiState *owner = &f.game.combat.ai_actors[slot];
        owner->hint = (KiCpuAiHint){17, 1, 7};
        f.game.combat.cancels[slot].mask = 0x7fff;
        f.game.combat.cancels[slot].pressed = 0xabcd;
        KiCpuAiInterruptResult result = run(&f, KI_CPU_AI_INTERRUPT_ACCEPT);
        assert(result.category == 17 && result.cooldown == 250);
        assert(!owner->hint.category && !owner->hint.delay && owner->hint.cooldown == 7);
        assert(!f.game.combat.cancels[slot].mask && !f.game.combat.cancels[slot].pressed);

        initialize(&f, slot);
        f.game.simulation.fighters[slot].character = KI_CHARACTER_EYEDOL;
        result = run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_READ);
        assert(result.source_address == 0x8800efc4u &&
               result.read_address == 0x8808bc34u + slot * 0x100u && f.size != 77);
        assert(f.game.combat.ai_actors[slot].history_cursor == 1);
        initialize(&f, slot);
        f.game.simulation.fighters[slot].character = KI_CHARACTER_EYEDOL;
        f.game.combat.vitals[slot].life_q8 = 0;
        result = run(&f, KI_CPU_AI_INTERRUPT_RETURN);
        assert(result.source_address == 0x8800eb98u && f.size == 77); /* Before group34. */
        initialize(&f, slot);
        f.context.interrupt_globals = NULL;
        result = run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_CONTEXT);
        assert(result.source_address == 0x8800efb0u && f.size == 77);
        initialize(&f, slot);
        f.game.combat.players[slot].flags = 0x10;
        f.game.combat.players[slot].command_gate = 9;
        result = run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_RANDOM);
        assert(result.source_address == 0x8800ee3cu && f.size == 77);

        for (unsigned classifier = 0; classifier < 2; ++classifier) {
            initialize(&f, slot);
            f.game.combat.players[1 - slot].flags = classifier ? 0 : 0x10;
            f.game.combat.guards[slot].ticks = 1;
            f.game.combat.cancels[slot].mask = 0x1234;
            f.game.combat.cancels[slot].pressed = 0xabcd;
            f.state.history[slot * 128 + 81] = classifier ? 0x1a : 0x11;
            f.state.records[slot].bytes[0x1a] = 4;    /* Skip separate category4 scan. */
            put_word(f.state.records[slot].bytes, 1); /* Preserve original low pointer. */
            result = run(&f, classifier ? KI_CPU_AI_INTERRUPT_UNSUPPORTED_CLASSIFIER
                                        : KI_CPU_AI_INTERRUPT_UNSUPPORTED_READ);
            assert(result.source_address == (classifier ? 0x8800f1f0u : 0x8800f22cu));
            if (!classifier) {
                assert(result.read_address == 1);
            }
            assert(!f.game.combat.cancels[slot].mask && !f.game.combat.cancels[slot].pressed);
        }
    }
    Fixture f;
    initialize(&f, 0);
    f.game.combat.players[1].flags = 1;
    f.game.simulation.separation_distance_q8 = 0;
    memset(f.state.history + 0x100, 1, 0x100);
    f.game.combat.cancels[0].mask = 0x1234;
    f.game.combat.cancels[0].pressed = 0xabcd;
    KiCpuAiInterruptResult result = run(&f, KI_CPU_AI_INTERRUPT_ACCEPT);
    assert(result.category == 4 && result.cooldown == 12);
    assert(!f.game.combat.cancels[0].mask && !f.game.combat.cancels[0].pressed);
}

typedef struct {
    KiCancelState cancel;
    unsigned reads, writes, peeks;
} Access;

static uint32_t read60(void *opaque) {
    Access *a = opaque;
    ++a->reads;
    return (a->cancel.mask & 0xffffu) | (uint32_t)(a->cancel.pressed & 0xffffu) << 16;
}

static void write60(void *opaque, uint32_t value) {
    Access *a = opaque;
    ++a->writes;
    a->cancel.mask = value & 0xffffu;
    a->cancel.pressed = value >> 16;
}

static bool observing_read(void *opaque, uint32_t address, uint8_t *value) {
    Access *a = opaque;
    if (address == 1) {
        ++a->peeks;
        assert(a->writes == 1 && !a->cancel.mask && !a->cancel.pressed);
        return false;
    }
    return ki_cpu_ai_data_read_byte(NULL, address, value);
}

static void accessors(void) {
    KiCpuAiState state = {0};
    uint8_t output[14] = {0}, size = 0;
    KiCpuAiVmActor actors[2] = {{.character = 2, .life = 0x7800},
                                {.character = 8, .life = 0x7800, .flags = 0x10}};
    KiCpuAiHint hint = {0};
    KiCpuAiVmGlobals globals = {.distance = 0x11000};
    KiCpuAiInterruptGlobals extra = {.effective_level = 13, .opponent_size = &size};
    Access access = {.cancel = {0x1234, 0xabcd, 0}};
    uint32_t fallback = 0xdeadbeef;
    KiCpuAiInterruptContext context = {.state = &state,
                                       .output = output,
                                       .actors = actors,
                                       .self_hint = &hint,
                                       .self_field_60 = &fallback,
                                       .globals = &globals,
                                       .interrupt_globals = &extra,
                                       .read_byte = observing_read,
                                       .read_context = &access,
                                       .read_field_60 = read60,
                                       .write_field_60 = write60,
                                       .field_60_context = &access};
    context.views[0].history_cursor = 1;
    context.views[0].threat_ticks = 1;
    state.history[81] = 0x11;
    state.records[0].bytes[0x1a] = 4;
    put_word(state.records[0].bytes, 1);
    KiCpuAiInterruptResult result = ki_cpu_ai_interrupt_evaluate(&context);
    assert(result.event == KI_CPU_AI_INTERRUPT_UNSUPPORTED_READ &&
           result.source_address == 0x8800f22cu);
    assert(access.reads == 1 && access.writes == 1 && access.peeks == 1 && fallback == 0xdeadbeef);
    /* A missing write form stops after D6/D7 expiry writes, preserving D8 and60. */
    hint = (KiCpuAiHint){17, 1, 7};
    context.self_field_60 = NULL;
    context.write_field_60 = NULL;
    access = (Access){.cancel = {0x1234, 0xabcd, 0}};
    result = ki_cpu_ai_interrupt_evaluate(&context);
    assert(result.event == KI_CPU_AI_INTERRUPT_UNSUPPORTED_CONTEXT &&
           result.source_address == 0x8800f064u);
    assert(!hint.category && !hint.delay && hint.cooldown == 7);
    assert(access.reads == 1 && !access.writes && access.cancel.mask == 0x1234);
}

static void restored_owner_isolation(void) {
    Fixture a, b;
    initialize(&a, 0);
    initialize(&b, 0);
    a.game.combat.ai_actors[0] = (KiActorAiState){127, 255, {17, 1, 7}};
    a.game.combat.guards[0].source_air = 231;
    a.game.combat.cancels[0].mask = 0x1234;
    a.game.combat.cancels[0].pressed = 0xabcd;
    uint8_t snapshot[KI_GAME_STATE_CAPACITY], x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t size = ki_game_save(&a.game, snapshot, sizeof snapshot);
    assert(size && ki_game_load(&b.game, snapshot, size));
    /* External AI state/output/globals are separately caller-owned, not claimed
     * as KiGame-serialized fields. Their initialized values already agree. */
    run(&a, KI_CPU_AI_INTERRUPT_ACCEPT);
    assert(ki_game_save(&b.game, y, sizeof y) == size && !memcmp(y, snapshot, size));
    run(&b, KI_CPU_AI_INTERRUPT_ACCEPT);
    assert(ki_game_save(&a.game, x, sizeof x) == size &&
           ki_game_save(&b.game, y, sizeof y) == size);
    assert(!memcmp(x, y, size) && !memcmp(&a.state, &b.state, sizeof a.state));
    assert(!memcmp(a.output, b.output, sizeof a.output));
    assert(a.game.combat.guards[0].source_air == 231 &&
           a.game.combat.ai_actors[0].reserved_d5 == 255);
}

/* Canonical game binding remains externally called and inactive. */
static KiCpuAiNativeGameContext bind_game(Fixture *f, unsigned slot) {
    f->game.cpu_ai_state = f->state;
    memcpy(f->game.cpu_ai_output, f->output, sizeof f->output);
    f->game.cpu_ai_globals =
        (KiCpuAiNativeSharedGlobals){.difficulty = {13, 0, 0},
                                     .global_danger = f->danger,
                                     .selection_latch = {f->latch, 0x8b, 0xde, 0xff},
                                     .opponent_size = f->size};
    return (KiCpuAiNativeGameContext){.game = &f->game, .self_slot = slot};
}

typedef struct {
    unsigned calls;
    uint32_t value;
} Draw;

static uint32_t recorded_draw(void *opaque) {
    Draw *draw = opaque;
    ++draw->calls;
    return draw->value;
}

static void canonical_binding(void) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned gate = 0; gate < 4; ++gate) {
            Fixture f;
            initialize(&f, slot);
            KiCpuAiNativeGameContext ctx = bind_game(&f, slot);
            /* Native round/result/commit deliberately contradict explicit views. */
            f.game.combat.round_ticks = gate ? 0 : 289;
            f.game.combat.finishing.result_owner = gate ? 0 : 255;
            f.game.combat.finish_committed = gate ? 0 : 1;
            ctx.round_ticks = gate == 1 ? 33 : gate == 2 ? 255 : 32;
            ctx.result_owner = gate == 3 ? 8 : 0;
            f.game.combat.ai_actors[slot].hint = (KiCpuAiHint){17, 1, 7};
            KiCpuAiNativeResult result = ki_cpu_ai_native_begin_game(&ctx);
            KiCpuAiNativeSharedGlobals *g = &f.game.cpu_ai_globals;
            assert(g->selection_latch[0] == 0 && g->global_danger == 0);
            assert(g->selection_latch[1] == 0x8b && g->selection_latch[2] == 0xde &&
                   g->selection_latch[3] == 255);
            if (gate) {
                assert(result.entry.status == KI_CPU_AI_ENTRY_RETURN && !result.interruption_ran);
                assert(g->opponent_size == 77 && f.game.combat.ai_actors[slot].hint.delay == 1);
            } else {
                assert(result.entry.status == KI_CPU_AI_ENTRY_READY && result.interruption_ran);
                assert(result.interruption.event == KI_CPU_AI_INTERRUPT_ACCEPT);
                assert(result.interruption.category == 17 && g->opponent_size != 77);
            }
            /* The old external owners are untouched by canonical binding. */
            assert(f.latch == 99 && f.danger == 87 && f.size == 77 && f.output[0] == 0xa5);
        }
        const uint8_t levels[] = {20, 21, 32, 33, 45, 46, 255};
        for (unsigned i = 0; i < sizeof levels; ++i) {
            for (unsigned adjustment = 0; adjustment < 4; ++adjustment) {
                Fixture f;
                initialize(&f, slot);
                KiCpuAiNativeGameContext ctx = bind_game(&f, slot);
                f.game.combat.players[slot].flags = 0x10;
                f.game.combat.players[slot].command_gate = 9;
                KiCpuAiDifficultyState *difficulty = &f.game.cpu_ai_globals.difficulty;
                difficulty->effective_level = levels[i];
                const uint8_t raw[] = {10, 11, 128, 255};
                difficulty->adjustment = raw[adjustment];
                difficulty->special_actor = 0x8808bd00u - slot * 0x100u;
                Draw draw = {0, 3};
                ctx.random = recorded_draw;
                ctx.random_context = &draw;
                unsigned threshold = levels[i] < 33 ? 2u : levels[i] < 46 ? 4u : 8u;
                if (raw[adjustment] == 11) {
                    threshold *= 4u;
                }
                KiCpuAiNativeResult result = ki_cpu_ai_native_begin_game(&ctx);
                assert(draw.calls == 1 && result.interruption_ran);
                bool accepted = levels[i] >= 21 && draw.value < threshold;
                assert(result.interruption.event ==
                       (accepted ? KI_CPU_AI_INTERRUPT_ACCEPT : KI_CPU_AI_INTERRUPT_RETURN));
                if (accepted) {
                    assert(result.interruption.category == 34);
                }
                assert(f.game.cpu_ai_globals.opponent_size == 77); /* Return before size read. */
            }
        }
        Fixture f;
        initialize(&f, slot);
        KiCpuAiNativeGameContext ctx = bind_game(&f, slot);
        f.game.combat.players[slot].flags = 0x10;
        f.game.combat.players[slot].command_gate = 9;
        KiCpuAiNativeResult result = ki_cpu_ai_native_begin_game(&ctx);
        assert(result.interruption.event == KI_CPU_AI_INTERRUPT_UNSUPPORTED_RANDOM &&
               result.interruption.source_address == 0x8800ee3cu);
        assert(f.game.cpu_ai_globals.opponent_size == 77);
    }
    Fixture a, b;
    initialize(&a, 0);
    initialize(&b, 1);
    KiCpuAiNativeGameContext ca = bind_game(&a, 0), cb = {.game = &b.game, .self_slot = 0};
    a.game.combat.ai_actors[0].hint = (KiCpuAiHint){17, 1, 7};
    uint8_t before[KI_GAME_STATE_CAPACITY], after[KI_GAME_STATE_CAPACITY];
    size_t count = ki_game_save(&a.game, before, sizeof before);
    assert(count == 94912 && ki_game_load(&b.game, before, count));
    (void)ki_cpu_ai_native_begin_game(&ca);
    assert(ki_game_save(&b.game, after, sizeof after) == count && !memcmp(before, after, count));
    (void)ki_cpu_ai_native_begin_game(&cb);
    assert(ki_game_save(&a.game, before, sizeof before) == count &&
           ki_game_save(&b.game, after, sizeof after) == count && !memcmp(before, after, count));
}

static uint32_t state_digest(const uint8_t *p, size_t size) {
    uint32_t digest = 2166136261u;
    for (size_t i = 0; i < size; ++i) {
        digest = (digest ^ p[i]) * 16777619u;
    }
    return digest;
}

static void globals_codec(const char *legacy_path) {
    KiGame a, b;
    assert(ki_game_reset_players(&a, 0, 1, 0));
    assert(ki_game_reset_players(&b, 1, 0, 0));
    uint8_t wire[KI_GAME_STATE_CAPACITY], copy[KI_GAME_STATE_CAPACITY];
    const uint32_t values[] = {255, 128, 0xfefdfc00u, 77, 0, 255, 17, 91, 255};
    a.cpu_ai_globals = (KiCpuAiNativeSharedGlobals){.difficulty = {255, 128, 0xfefdfc00u},
                                                    .global_danger = 77,
                                                    .selection_latch = {0, 255, 17, 91},
                                                    .opponent_size = 255};
    assert(ki_game_save(&a, wire, sizeof wire) == 94912 && word(wire + 4) == CHECKPOINT_VERSION);
    for (unsigned i = 0; i < 9; ++i) {
        assert(word(wire + 94480 + i * 4u) == values[i]);
    }
    assert(ki_game_load(&b, wire, 94912) && ki_game_save(&b, copy, sizeof copy) == 94912);
    assert(!memcmp(wire, copy, 94912));
    const unsigned invalid[] = {0, 1, 8};
    for (unsigned i = 0; i < 3; ++i) {
        memcpy(copy, wire, 94912);
        put_word(copy + 94480 + invalid[i] * 4u, 256);
        put_word(copy + 12, state_digest(copy + 16, 94516));
        KiGame original = b;
        assert(!ki_game_load(&b, copy, 94912) && !memcmp(&original, &b, sizeof b));
    }
    a.cpu_ai_globals = (KiCpuAiNativeSharedGlobals){.difficulty = {255, 255, 0xffffffffu},
                                                    .global_danger = 255,
                                                    .selection_latch = {255, 255, 255, 255},
                                                    .opponent_size = 255};
    assert(ki_game_save(&a, wire, sizeof wire) == 94912 && ki_game_load(&b, wire, 94912));
    assert(b.cpu_ai_globals.difficulty.special_actor == 0xffffffffu);
    for (unsigned i = 0; i < 9; ++i) {
        assert(word(wire + 94480 + i * 4u) == (i == 2 ? 0xffffffffu : 255));
    }
    if (legacy_path) {
        FILE *file = fopen(legacy_path, "rb");
        assert(file);
        assert(fread(copy, 1, 94480, file) == 94480 && fclose(file) == 0);
        assert(word(copy + 4) == 59 && word(copy + 8) == 94480);
        KiGame original = b;
        assert(!ki_game_load(&b, copy, 94480) && !memcmp(&original, &b, sizeof b));
    }
}

static void ram_bytes(FILE *file, uint32_t address, void *bytes, size_t count) {
    assert(address >= 0x88000000u && (size_t)(address - 0x88000000u) + count <= 0x800000u);
    assert(!fseek(file, (long)(address - 0x88000000u), SEEK_SET));
    assert(fread(bytes, 1, count, file) == count);
}

static uint32_t ram_value(FILE *file, uint32_t address, unsigned width) {
    uint8_t bytes[4] = {0};
    assert(width <= 4);
    ram_bytes(file, address, bytes, width);
    return word(bytes);
}

static void original_pair(const char *pre_path, const char *post_path, bool canonical) {
    Fixture f;
    initialize(&f, 1);
    FILE *pre = fopen(pre_path, "rb"), *post = fopen(post_path, "rb");
    assert(pre && post);
    ram_bytes(pre, 0x88089cc8u, &f.state, sizeof f.state);
    ram_bytes(pre, 0x88087280u, f.output, sizeof f.output);
    for (unsigned slot = 0; slot < 2; ++slot) {
        uint8_t raw[256];
        ram_bytes(pre, 0x8808bc00u + slot * 0x100u, raw, sizeof raw);
        KiFighter *fighter = &f.game.simulation.fighters[slot];
        fighter->character = (uint8_t)ki_character_native(raw[0]);
        assert(fighter->character < KI_CHARACTER_COUNT);
        fighter->action_mask = raw[0x50];
        fighter->shadow_height_q8 = signed_word(word(raw + 0x98));
        fighter->guard_interrupt = (raw[0x2e] & 2u) != 0;
        f.game.combat.players[slot].flags = raw[0x2c];
        f.game.combat.players[slot].command_gate = raw[0xa8];
        f.game.combat.players[slot].script = word(raw + 0x20);
        f.game.combat.vitals[slot].life_q8 = raw[0x54] | (unsigned)raw[0x55] << 8;
        f.game.combat.vitals[slot].second_bar = raw[0x8f];
        f.game.combat.vitals[slot].danger = raw[0xe4];
        f.game.combat.guards[slot].source = raw[0x5c];
        f.game.combat.guards[slot].kind = raw[0x5d];
        f.game.combat.guards[slot].ticks = raw[0x5f];
        f.game.combat.guards[slot].source_air = raw[0x27];
        f.game.combat.ai_actors[slot] =
            (KiActorAiState){raw[0xd4], 0, {raw[0xd6], raw[0xd7], raw[0xd8]}};
        f.game.combat.commands[slot].finish = raw[0x91];
        uint32_t cancel = word(raw + 0x60);
        f.game.combat.cancels[slot].mask = cancel & 0xffffu;
        f.game.combat.cancels[slot].pressed = cancel >> 16;
    }
    f.entry_globals.round_ticks = (uint8_t)ram_value(pre, 0x88086228u, 1);
    f.entry_globals.result_owner = (uint8_t)ram_value(pre, 0x88088522u, 1);
    f.danger = (uint8_t)ram_value(pre, 0x8808623cu, 1);
    f.latch = (uint8_t)ram_value(pre, 0x88087b78u, 1);
    f.size = (uint8_t)ram_value(pre, 0x88088518u, 1);
    f.interrupt_globals.effective_level = (uint8_t)ram_value(pre, 0x8808dc2cu, 1);
    unsigned adjustment = ram_value(pre, 0x8808dc2eu, 1);
    f.interrupt_globals.adjustment =
        (int8_t)(adjustment < 128 ? (int)adjustment : (int)adjustment - 256);
    f.interrupt_globals.special_actor = ram_value(pre, 0x88088578u, 4);
    f.game.simulation.separation_distance_q8 = signed_word(ram_value(pre, 0x880861f4u, 4));
    uint8_t latch_word[4];
    ram_bytes(pre, 0x88087b78u, latch_word, sizeof latch_word);
    KiCpuAiInterruptResult result;
    if (canonical) {
        KiCpuAiNativeGameContext ctx = bind_game(&f, 1);
        ctx.round_ticks = f.entry_globals.round_ticks;
        ctx.result_owner = f.entry_globals.result_owner;
        f.game.cpu_ai_globals.difficulty =
            (KiCpuAiDifficultyState){f.interrupt_globals.effective_level, (uint8_t)adjustment,
                                     f.interrupt_globals.special_actor};
        memcpy(f.game.cpu_ai_globals.selection_latch, latch_word, sizeof latch_word);
        KiCpuAiNativeResult bound = ki_cpu_ai_native_begin_game(&ctx);
        assert(bound.entry.status == KI_CPU_AI_ENTRY_READY && bound.interruption_ran);
        result = bound.interruption;
        f.state = f.game.cpu_ai_state;
        memcpy(f.output, f.game.cpu_ai_output, sizeof f.output);
        f.size = f.game.cpu_ai_globals.opponent_size;
        f.danger = f.game.cpu_ai_globals.global_danger;
        f.latch = f.game.cpu_ai_globals.selection_latch[0];
        ram_bytes(post, 0x88087b78u, latch_word, sizeof latch_word);
        assert(!memcmp(f.game.cpu_ai_globals.selection_latch, latch_word, sizeof latch_word));
        assert(f.game.cpu_ai_globals.difficulty.effective_level == ram_value(post, 0x8808dc2cu, 1));
        assert(f.game.cpu_ai_globals.difficulty.adjustment == ram_value(post, 0x8808dc2eu, 1));
        assert(f.game.cpu_ai_globals.difficulty.special_actor == ram_value(post, 0x88088578u, 4));
    } else {
        result = run(&f, KI_CPU_AI_INTERRUPT_POLICY);
    }
    assert(result.event == KI_CPU_AI_INTERRUPT_POLICY && result.source_address == 0x8800f238u &&
           result.local_pc == 0);
    KiCpuAiState expected;
    uint8_t output[14];
    ram_bytes(post, 0x88089cc8u, &expected, sizeof expected);
    ram_bytes(post, 0x88087280u, output, sizeof output);
    assert(!memcmp(&f.state, &expected, sizeof expected) &&
           !memcmp(f.output, output, sizeof output));
    assert(f.size == ram_value(post, 0x88088518u, 1) &&
           f.danger == ram_value(post, 0x8808623cu, 1));
    assert(f.latch == ram_value(post, 0x88087b78u, 1));
    for (unsigned slot = 0; slot < 2; ++slot) {
        uint32_t address = 0x8808bc00u + slot * 0x100u;
        const KiActorAiState *owner = &f.game.combat.ai_actors[slot];
        assert(owner->history_cursor == ram_value(post, address + 0xd4, 1));
        assert(owner->hint.category == ram_value(post, address + 0xd6, 1));
        assert(owner->hint.delay == ram_value(post, address + 0xd7, 1));
        assert(owner->hint.cooldown == ram_value(post, address + 0xd8, 1));
        uint32_t cancel = ram_value(post, address + 0x60, 4);
        assert(f.game.combat.cancels[slot].mask == (cancel & 0xffffu));
        assert(f.game.combat.cancels[slot].pressed == cancel >> 16);
        assert(f.game.combat.players[slot].script == ram_value(post, address + 0x20, 4));
    }
    assert(fclose(pre) == 0 && fclose(post) == 0);
    puts("CONDITIONED_NATIVE_PAIR state2368 output14 owners globals POLICY no_rng=1");
}

int main(int argc, char **argv) {
    assert(argc == 1 || argc == 3 || argc == 4);
    entry_and_freeze();
    native_stops_and_writes();
    accessors();
    restored_owner_isolation();
    canonical_binding();
    globals_codec(argc == 4 ? argv[3] : NULL);
    if (argc >= 3) {
        original_pair(argv[1], argv[2], false);
        original_pair(argv[1], argv[2], true);
    }
    puts("NATIVE_DISPOSITION owner_borrowing=1 split60_source_writes=1 unsupported_prefixes=1 "
         "actor_freeze_ignored=1 restored_owner_isolation=1 no_activation=1");
    return 0;
}
