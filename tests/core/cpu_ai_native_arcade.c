/* Functional native-combat stage admission, not original scene/clock parity.
 * Reuse every old binding assertion and inspect the same private field readers
 * that the complete call installs. No scene or default provider is invented. */
#include "core/ai/cpu_ai_lifecycle.h"
#define main old_native_engine_main
#include "cpu_ai_native_engine.c"
#undef main
#include "core/ai/cpu_ai_native.c"
#include "core/stages.h"

static const unsigned arcade_stages[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15, 20};

static bool mirror(unsigned stage) {
    return stage == KI1_STAGE_CASTLE_ROOFTOP || stage == KI1_STAGE_CHICAGO_ROOFTOP ||
           stage == KI1_STAGE_DESERT_ROOFTOP;
}

static void mapping(void) {
    const int32_t xs[] = {INT32_MIN, INT32_MAX, -24576, 0, 24576};
    const int32_t zs[] = {INT32_MIN, INT32_MAX, -68608, -3437, 2571};
    for (unsigned n = 0; n < sizeof(arcade_stages) / sizeof(*arcade_stages); ++n) {
        KiGame g;
        initialize(&g);
        g.simulation.stage = arcade_stages[n];
        for (unsigned i = 0; i < sizeof(xs) / sizeof(*xs); ++i) {
            for (unsigned p = 0; p < 2; ++p) {
                g.simulation.fighters[p].x_q8 = xs[i];
                g.simulation.fighters[p].depth_q8 = zs[i];
                g.simulation.fighters[p].screen_x_q16 = (int32_t)(0x12345678u + p);
                KiCpuAiObjectReadField read = mirror(g.simulation.stage)
                                                  ? engine_projected_object_field
                                                  : engine_read_object_field;
                uint32_t v = 0;
                assert(read(&g, p, 4, 4, &v) &&
                       v == (mirror(g.simulation.stage) ? 0u - (uint32_t)xs[i] : (uint32_t)xs[i]));
                assert(read(&g, p, 8, 4, &v) &&
                       v == (mirror(g.simulation.stage) ? 0u - (uint32_t)zs[i]
                                                        : (uint32_t)zs[i] + 68608u));
                assert(read(&g, p, 0x68, 4, &v) &&
                       v == (uint32_t)g.simulation.fighters[p].screen_x_q16);
            }
        }
        assert(g.simulation.stage == arcade_stages[n]);
    }
}

static void admitted_calls(void) {
    for (unsigned n = 0; n < sizeof(arcade_stages) / sizeof(*arcade_stages); ++n) {
        for (unsigned slot = 0; slot < 2; ++slot) {
            for (unsigned kind = 0; kind < 3; ++kind) {
                KiGame g;
                initialize(&g);
                KiCpuAiNativeEngineContext c = bind(&g, slot);
                g.simulation.stage = arcade_stages[n];
                if (kind == 1) {
                    uint8_t *r = g.cpu_ai_state.records[slot].bytes;
                    r[4] = 8;
                    r[5] = 7;
                    put_word(r + 8, 0x81234567u);
                }
                if (kind == 2) {
                    put_word(g.cpu_ai_state.records[slot].bytes, 0x8807fbf2u);
                }
                KiGame ref = g;
                ref.simulation.stage = mirror(g.simulation.stage) ? 6 : 0;
                KiCpuAiNativeEngineContext rc = c;
                rc.boundary.game = &ref;
                KiCpuAiEngineResult expected =
                    mirror(g.simulation.stage)
                        ? ki_cpu_ai_native_engine_castle_rooftop(&rc, NULL, NULL)
                        : ki_cpu_ai_native_engine_game(&rc);
                KiGame before = g;
                KiCpuAiEngineResult got =
                    ki_cpu_ai_native_engine_arcade(&c, NULL, NULL, NULL, NULL);
                exact_diagnostics(&got, &expected);
                ref.simulation.stage = g.simulation.stage;
                exact_game(&g, &ref);
                assert(g.simulation.stage == arcade_stages[n]);
                KiGame timed = before;
                KiCpuAiNativeEngineContext tc = c;
                tc.boundary.game = &timed;
                KiCpuAiClock clock = {.entry_cycles = 101, .count_epoch = 10};
                KiCpuAiEngineResult measured =
                    ki_cpu_ai_native_engine_arcade_clocked(&tc, &clock, NULL, NULL);
                exact_diagnostics(&got, &measured);
                exact_game(&g, &timed);
                assert(!clock.draws && !clock.failure_pc);
                if (kind == 2) {
                    assert(!clock.return_cycles);
                } else {
                    assert(clock.return_cycles > clock.entry_cycles);
                }
                if (!kind) {
                    assert(got.event == KI_CPU_AI_ENGINE_RETURN_QUEUED &&
                           g.combat.commands[slot].queued_action == 0x25);
                    assert((uint32_t)g.simulation.fighters[slot].motion_axis_x ==
                           (mirror(g.simulation.stage) ? 0u - c.world_axis_x : c.world_axis_x));
                    assert((uint32_t)g.simulation.fighters[slot].motion_axis_z ==
                           (mirror(g.simulation.stage) ? 0u - c.world_axis_z : c.world_axis_z));
                }
                if (kind == 2) {
                    assert(got.event == KI_CPU_AI_ENGINE_UNSUPPORTED &&
                           got.source_address == 0x8800fb30u);
                }
                /* Actual codec/rebind and interleaving in admitted flat scenes. Projected
                 * construction/restore stays in existing scene6/8 acceptance fixtures. */
                if (!mirror(g.simulation.stage) && g.simulation.stage != KI1_STAGE_CANYON &&
                    g.simulation.stage != KI1_STAGE_COLISEUM) {
                    uint8_t wire[KI_GAME_STATE_CAPACITY];
                    KiGame restored, noise;
                    initialize(&restored);
                    initialize(&noise);
                    assert(ki_game_save(&before, wire, sizeof wire) == STATE_BYTES &&
                           ki_game_load(&restored, wire, STATE_BYTES));
                    KiCpuAiNativeEngineContext replay = c, nc = bind(&noise, 1u - slot);
                    replay.boundary.game = &restored;
                    (void)ki_cpu_ai_native_engine_arcade(&nc, NULL, NULL, NULL, NULL);
                    KiCpuAiEngineResult again =
                        ki_cpu_ai_native_engine_arcade(&replay, NULL, NULL, NULL, NULL);
                    exact_diagnostics(&got, &again);
                    exact_game(&g, &restored);
                }
            }
        }
    }
}

typedef struct {
    unsigned calls;
    bool available;
} Input;

static bool input(void *ctx, uint32_t addr, uint8_t *v) {
    Input *i = ctx;
    assert(addr == 1);
    ++i->calls;
    *v = 0xa5;
    return i->available;
}

static bool policy_input(void *ctx, uint32_t pc, uint32_t addr, uint8_t *v) {
    if (addr == 1) {
        assert(pc == 0x8800f29cu || pc == 0x8800f368u);
        return input(ctx, addr, v);
    }
    return ki_cpu_ai_data_read_byte(NULL, addr, v);
}

static uint32_t draws(void *ctx) {
    unsigned *n = ctx;
    return ++*n * 0x13579bdu;
}

static void external_inputs(void) {
    for (unsigned n = 0; n < sizeof(arcade_stages) / sizeof(*arcade_stages); ++n) {
        for (unsigned slot = 0; slot < 2; ++slot) {
            KiGame g;
            initialize(&g);
            g.simulation.stage = arcade_stages[n];
            ki_cpu_ai_state_reset_projection(&g.cpu_ai_state);
            ki_cpu_ai_hints_initialize(&g.cpu_ai_state.hints, 13);
            g.combat.ai_actors[slot].hint = (KiCpuAiHint){0};
            g.cpu_ai_globals.difficulty.special_actor = 0;
            unsigned count = 0;
            KiCpuAiNativeEngineContext c = {.boundary = {.game = &g,
                                                         .self_slot = slot,
                                                         .random = draws,
                                                         .random_context = &count},
                                            .world_axis_x = 256};
            KiGame before = g;
            KiCpuAiEngineResult missing =
                ki_cpu_ai_native_engine_arcade(&c, NULL, NULL, NULL, NULL);
            assert(missing.event == KI_CPU_AI_ENGINE_UNSUPPORTED && missing.read_address == 1);
            assert(missing.source_address == 0x8800f29cu || missing.source_address == 0x8800f368u);
            KiGame absent = before;
            c.boundary.game = &absent;
            count = 0;
            Input poison = {0};
            KiCpuAiEngineResult denied =
                ki_cpu_ai_native_engine_arcade(&c, input, &poison, NULL, NULL);
            exact_diagnostics(&missing, &denied);
            exact_game(&g, &absent);
            assert(poison.calls == 1);
            /* Explicit source-aware policy read is forwarded unchanged and owns policy
             * availability; a denied source read never falls through to the VM reader. */
            KiGame policy = before;
            c.boundary.game = &policy;
            count = 0;
            Input normal = {0}, phase = {0};
            KiCpuAiEngineResult pr =
                ki_cpu_ai_native_engine_arcade(&c, input, &normal, policy_input, &phase);
            exact_diagnostics(&missing, &pr);
            exact_game(&g, &policy);
            assert(phase.calls == 1 && !normal.calls);
        }
    }
}

/* This explicitly borrowed first-SD window is Arcade-only. The old projected
 * reader continues to delegate logical01 alone; immutable addresses stay bank
 * owned and never reach the caller's low-window callback. */
typedef struct {
    unsigned calls;
    uint32_t address;
    bool available;
} Window;

static bool window_byte(void *ctx, uint32_t address, uint8_t *value) {
    Window *w = ctx;
    ++w->calls;
    w->address = address;
    *value = (uint8_t)(0xa0u + address);
    return w->available;
}

static void palette_window(void) {
    Window w = {.available = true};
    ProjectedLogicalRead read = {window_byte, &w};
    for (uint32_t address = 0; address < 8; ++address) {
        uint8_t value = 0;
        unsigned before = w.calls;
        assert(engine_arcade_read_byte(&read, address, &value) &&
               value == (uint8_t)(0xa0u + address) && w.calls == before + 1 &&
               w.address == address);
        w.available = false;
        value = 0x5a;
        before = w.calls;
        assert(!engine_arcade_read_byte(&read, address, &value) &&
               w.calls == before + 1); /* false poison unavailable */
        w.available = true;
        read.read = NULL;
        value = 0x5a;
        before = w.calls;
        assert(!engine_arcade_read_byte(&read, address, &value) && value == 0x5a &&
               w.calls == before);
        read.read = window_byte;
        before = w.calls;
        value = 0x5a;
        if (address == 1) {
            assert(engine_projected_read_byte(&read, address, &value) && value == 0xa1 &&
                   w.calls == before + 1);
        } else {
            assert(!engine_projected_read_byte(&read, address, &value) && value == 0x5a &&
                   w.calls == before);
        }
    }
    const uint32_t addresses[] = {8, 0x88082b4e};
    for (unsigned i = 0; i < sizeof addresses / sizeof addresses[0]; ++i) {
        uint8_t expected = 0x5a, value = 0x5a;
        bool available = ki_cpu_ai_data_read_byte(NULL, addresses[i], &expected);
        unsigned before = w.calls;
        assert(engine_arcade_read_byte(&read, addresses[i], &value) == available &&
               value == expected && w.calls == before);
    }
    puts(
        "NATIVE_ARCADE_PALETTE_WINDOW_PASS borrowed0to7 strict01 denied_poison outside8_immutable");
}

static void unsupported(void) {
    const unsigned stages[] = {9, 16, 17, 18, 19, UINT_MAX};
    for (unsigned n = 0; n < sizeof(stages) / sizeof(*stages); ++n) {
        for (unsigned p = 0; p < 2; ++p) {
            KiGame g;
            initialize(&g);
            KiCpuAiNativeEngineContext c = bind(&g, p);
            g.simulation.stage = stages[n];
            KiGame before = g;
            Input read = {0};
            KiCpuAiEngineResult r = ki_cpu_ai_native_engine_arcade(&c, input, &read, NULL, NULL);
            assert(r.event == KI_CPU_AI_ENGINE_UNSUPPORTED && r.stage == KI_CPU_AI_ENGINE_ENTRY &&
                   r.source_address == 0x88000854 && r.read_address == 0x88086238);
            KiCpuAiClock clock = {.entry_cycles = 101, .count_epoch = 10, .return_cycles = 42};
            KiCpuAiEngineResult measured =
                ki_cpu_ai_native_engine_arcade_clocked(&c, &clock, input, &read);
            exact_diagnostics(&r, &measured);
            assert(!clock.return_cycles && !clock.draws && !clock.failure_pc);
            exact_game(&g, &before);
            assert(!read.calls);
        }
    }
}

int main(void) {
    char name[] = "native_arcade";
    char *args[] = {name, NULL};
    assert(!old_native_engine_main(1, args));
    mapping();
    admitted_calls();
    external_inputs();
    palette_window();
    unsupported();
    puts("NATIVE_ARCADE_PASS sixteen_stages both_slots explicit_inputs exact_mapping "
         "old_binding_assertions restore_interleave no_default_activation");
    return 0;
}
