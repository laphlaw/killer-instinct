/* CONDITIONED first-consumer probe. Retained actual engine case1 owners and
 * actual Count samples; flat0 and rounded world coordinates are declared setup.
 * Sound uses the real immutable selector/callee and stops at unowned device3E44.
 * Function-entry instrumentation observes real Game getter/painter only. */
#define main historical_native_engine_main
#include "cpu_ai_native_engine.c"
#undef main
#include "core/game/game.c"
#include "core/audio/character_sound_data.h"
#include "audio_data.h"
#include <stdlib.h>
static KiCharacterSoundDataView sound_view = {ki_audio_entries, 539, ki_audio_commands,      823,
                                              ki_audio_ranges,  11,  ki_audio_source_tables, 11};

typedef struct {
    KiGame *g;
    Random rng;
    unsigned slot, working, painter, prefix, sounds;
    int32_t distance, axis_x, axis_z;
    uint32_t old_script, old_group;
    uint8_t old_base;
    bool observe, expect_bf;
} Probe;

static Probe *observed;
#ifdef INSTRUMENT
void __cyg_profile_func_enter(void *, void *) __attribute__((no_instrument_function));
void __cyg_profile_func_exit(void *, void *) __attribute__((no_instrument_function));

void __cyg_profile_func_enter(void *fn, void *caller) {
    (void)caller;
    Probe *p = observed;
    if (!p || !p->observe) {
        return;
    }
    if ((uintptr_t)fn == (uintptr_t)&ki_game_working_input_gates) {
        assert(p->g->simulation.separation_distance_q8 == p->distance);
        assert(p->g->simulation.axis_x == p->axis_x && p->g->simulation.axis_z == p->axis_z);
        if (p->expect_bf) {
            assert(p->g->combat.commands[p->slot].queued_action == 0x25);
        }
        ++p->working;
    }
    if ((uintptr_t)fn == (uintptr_t)&on_order) {
        unsigned s = p->slot;
        assert(p->g->combat.commands[s].queued_action == 0);
        assert(p->g->combat.players[s].script == p->old_script &&
               p->g->combat.players[s].group == p->old_group);
        assert(p->g->combat.base_group[s] == p->old_base);
        assert(p->g->combat.commands[s].action_tick == 0);
        ++p->painter;
    }
}

void __cyg_profile_func_exit(void *fn, void *caller) {
    (void)fn;
    (void)caller;
}
#endif
static bool bridge_random(void *u, uint32_t *out) {
    Probe *p = u;
    *out = recorded_random(&p->rng);
    return true;
}

static bool prefix(void *u, KiCombatSoundPrefix k, unsigned s, uint8_t *out) {
    Probe *p = u;
    assert(s == p->slot);
    ++p->prefix;
    assert(p->g->simulation.separation_distance_q8 == p->distance);
    assert(p->g->simulation.axis_x == p->axis_x && p->g->simulation.axis_z == p->axis_z);
    assert(p->g->combat.commands[s].queued_action == 0);
    if (p->observe) {
        fprintf(
            stderr,
            "Prefix %u slot%u group%u base%u script%08x frame%u F6%u work%u painter%u draws%u\n", k,
            s, p->g->combat.players[s].group, p->g->combat.base_group[s],
            p->g->combat.players[s].script, p->g->combat.players[s].frame,
            p->g->combat.commands[s].action_tick, p->working, p->painter, p->rng.index);
    }
    assert(p->g->combat.base_group[s] == 0x45 && p->g->combat.players[s].group == 0x45);
    assert(p->g->combat.players[s].script == 0x8806cb32u && p->g->combat.players[s].frame == 0);
    assert(p->g->combat.commands[s].action_tick == 80);
    switch (k) {
    case KI_SOUND_PREFIX_9F10:
        *out = p->g->cpu_ai_state.reserved[8];
        break;
    case KI_SOUND_PREFIX_ACTOR_E4:
        assert(p->g->combat.vitals[s].danger <= 255);
        *out = (uint8_t)p->g->combat.vitals[s].danger;
        break;
    case KI_SOUND_PREFIX_FIGHTER_00:
        *out = (uint8_t)ki_character_original(p->g->simulation.fighters[s].character);
        break;
    default:
        assert(0);
        return false;
    }
    return true;
}

static bool gate(void *u, KiCharacterSoundGate k, uint8_t *out) {
    Probe *p = u;
    *out = k == KI_SOUND_GATE_622B ? (uint8_t)p->g->combat.announcer.suppression : 0;
    return true;
}

static void setup(Probe *p, const char *path) {
    memset(p, 0, sizeof *p);
    p->g = calloc(1, sizeof *p->g);
    assert(p->g);
    KiGame *g = p->g;
    initialize(g);
    FILE *f = fopen(path, "rb");
    assert(f);
    ram_bytes(f, 0x88089cc8u, &g->cpu_ai_state, sizeof g->cpu_ai_state);
    ram_bytes(f, 0x88087280u, g->cpu_ai_output, 14);
    ram_bytes(f, 0x88089f10u, &g->cpu_ai_state.reserved[8], 4);
    uint8_t a[2][256];
    ram_bytes(f, 0x8808bc00u, a, sizeof a);
    for (unsigned s = 0; s < 2; ++s) {
        load_actor(g, s, a[s]);
        KiFighter *b = &g->simulation.fighters[s];
        KiCombatState *c = &g->combat.players[s];
        b->x_q8 = signed_word(word(a[s] + 4));
        b->depth_q8 = signed_word(word(a[s] + 8)) - 68608;
        b->elevation_q8 = signed_word(word(a[s] + 12));
        b->ground_q8 = signed_word(word(a[s] + 0xa0));
        b->gravity = signed_word(word(a[s] + 0x3c));
        b->motion_rate = half(a[s] + 0x40);
        b->script_rate = half(a[s] + 0x42);
        b->reaction_landing = !!(half(a[s] + 0x2e) & 1);
        b->recovery_protection = a[s][0xa5];
        b->motion_controls = false;
        c->group = word(a[s] + 0x34);
        c->frame = half(a[s] + 0x14);
        c->timer_q8 = signed_word(word(a[s] + 0x18));
        c->active = 1;
        c->air = 0;
        g->combat.base_group[s] = a[s][0x1c];
        g->combat.base_rate[s] = half(a[s] + 0x4c);
        g->combat.jump_gate[s] = a[s][0x46];
        g->combat.reaction_ticks[s] = a[s][0xf4];
        g->combat.commands[s].morph_character = a[s][0xbc];
        g->combat.commands[s].action_tick = half(a[s] + 0xf6);
    }
    g->simulation.stage = 0;
    g->combat.round_ticks = ram_value(f, 0x88086228u, 1);
    g->combat.finish_committed = ram_value(f, 0x88088520u, 1);
    g->combat.finishing.type = 0;
    g->combat.finishing.result_owner = ram_value(f, 0x88088522u, 1);
    g->combat.finishing.result_ticks = ram_value(f, 0x88088523u, 1);
    g->combat.danger_lock = (uint8_t)ram_value(f, 0x88088521u, 1);
    g->combat.round_6229 = (uint8_t)ram_value(f, 0x88086229u, 1);
    g->combat.round_loser = ram_value(f, 0x8808622au, 1);
    g->match_clock = ram_value(f, 0x880884f8u, 4);
    g->combat.announcer.suppression = ram_value(f, 0x8808622bu, 1);
    g->cpu_ai_globals.difficulty = (KiCpuAiDifficultyState){(uint8_t)ram_value(f, 0x8808dc2cu, 1),
                                                            (uint8_t)ram_value(f, 0x8808dc2eu, 1),
                                                            ram_value(f, 0x88088578u, 4)};
    g->cpu_ai_globals.global_danger = (uint8_t)ram_value(f, 0x8808623cu, 1);
    g->cpu_ai_globals.opponent_size = (uint8_t)ram_value(f, 0x88088518u, 1);
    ram_bytes(f, 0x88087b78u, g->cpu_ai_globals.selection_latch, 4);
    p->rng.state = ram_value(f, 0x88087268u, 4);
    assert(!fclose(f));
    p->rng.count = 3;
    p->rng.draws[0] = (Draw){0x3f5ccdf6u, 0x1d2e2215u, 0x8800f2ecu};
    p->rng.draws[1] = (Draw){0x3f5cce23u, 0x28fc7b27u, 0x8800f56cu};
    p->rng.draws[2] = (Draw){0x3f5cd227u, 0x8434d73du, 0x88003de4u};
    p->expect_bf = true;
    p->slot = 1;
    p->old_script = g->combat.players[1].script;
    p->old_group = g->combat.players[1].group;
    p->old_base = g->combat.base_group[1];
    /* Declared rounded-coordinate conditioning; no setup writes after call begins. */
    g->simulation.fighters[0].x_q8 = 1073741824;
    g->simulation.fighters[1].x_q8 = 1073790977;
    KiSimulation s = g->simulation;
    bool published = false;
    assert(ki_simulation_axis_original_flat_published(&s, &published) && published);
    p->distance = s.separation_distance_q8;
    p->axis_x = s.axis_x;
    p->axis_z = s.axis_z;
    g->simulation.separation_distance_q8 = 123456;
    g->simulation.axis_x = 17;
    g->simulation.axis_z = 23;
    fprintf(stderr, "Prepared distance=%d raw=%d axes=%d/%d\n", p->distance,
            g->simulation.fighters[1].x_q8 - g->simulation.fighters[0].x_q8, p->axis_x, p->axis_z);
}

static void mirror(Probe *p) {
    KiGame *g = p->g;
#define SWAP(a)                                                                                    \
    do {                                                                                           \
        unsigned char temporary[sizeof(a)[0]];                                                     \
        memcpy(temporary, &(a)[0], sizeof temporary);                                              \
        memcpy(&(a)[0], &(a)[1], sizeof temporary);                                                \
        memcpy(&(a)[1], temporary, sizeof temporary);                                              \
    } while (0)
    SWAP(g->simulation.fighters);
    SWAP(g->combat.players);
    SWAP(g->combat.vitals);
    SWAP(g->combat.guards);
    SWAP(g->combat.cancels);
    SWAP(g->combat.commands);
    SWAP(g->combat.ai_actors);
    SWAP(g->combat.base_group);
    SWAP(g->combat.base_rate);
    SWAP(g->combat.jump_gate);
    SWAP(g->combat.reaction_ticks);
    SWAP(g->combat.floor_refresh);
    SWAP(g->cpu_ai_state.records);
    SWAP(g->animation);
    SWAP(g->hud.players);
#undef SWAP
    uint8_t output[14];
    memcpy(output, g->cpu_ai_output, 14);
    memcpy(g->cpu_ai_output, output + 4, 4);
    memcpy(g->cpu_ai_output + 4, output, 4);
    memcpy(g->cpu_ai_output + 8, output + 12, 2);
    memcpy(g->cpu_ai_output + 12, output + 8, 2);
    /* Explicit mirrored source-conditioned pointer identity, not original capture. */
    g->cpu_ai_globals.difficulty.special_actor = 0x8808bd00u;
    KiSimulation axes = g->simulation;
    bool published = false;
    assert(ki_simulation_axis_original_flat_published(&axes, &published) && published);
    p->distance = axes.separation_distance_q8;
    p->axis_x = axes.axis_x;
    p->axis_z = axes.axis_z;
    p->slot = 0;
    p->old_script = g->combat.players[0].script;
    p->old_group = g->combat.players[0].group;
    p->old_base = g->combat.base_group[0];
}

static KiCpuAiNativeRawStepResult step(Probe *p, const uint8_t *bank, KiCombatRawActorHooks *raw,
                                       KiCharacterSoundCallResult *sound_result, unsigned mode,
                                       unsigned mask, const uint8_t *physical) {
    KiCpuAiNativeEngineContext e = {
        .boundary = {.game = p->g, .random_context = p, .random_checked = bridge_random}};
    KiCombatAiHintHooks ai = {.shared = &p->g->cpu_ai_state.hints,
                              .random_context = p,
                              .result_owner = 0,
                              .read_byte = ki_cpu_ai_data_read_byte,
                              .random_checked = bridge_random,
                              .action_checked = ki_cpu_ai_hint_action_to_checked,
                              .opcode60_checked = ki_cpu_ai_hint_opcode60_checked};
    KiCharacterSoundCallContext callee = {.read32 = ki_character_sound_data_read32,
                                          .read16 = ki_character_sound_data_read16,
                                          .read_context = &sound_view,
                                          .random = bridge_random,
                                          .random_context = p,
                                          .read_gate8 = gate,
                                          .gate_context = p};
    KiCombatSoundCalls calls = {.read_prefix8 = prefix,
                                .prefix_context = p,
                                .consume = ki_character_sound_call_checked,
                                .consume_context = &callee,
                                .result = sound_result};
    if (mode == 2) {
        calls.consume = NULL;
    }
    raw->sound_calls = mode == 1 ? NULL : &calls;
    int choices[2] = {-1, -1};
    unsigned tick = p->g->simulation.tick;
    if (mode == 10) {
        raw->geometry = (KiRawActorGeometry)99;
    }
    if (mode == 11) {
        raw->slots = 1;
    }
    if (mode == 12) {
        ai.read_byte = NULL;
    }
    if (mode == 13) {
        ai.shared = (KiCpuAiHints *)&p->g->cpu_ai_state.reserved;
    }
    if (mode == 14) {
        ai.random_context = raw;
    }
    if (mode == 15) {
        tick++;
    }
    if (mode == 16) {
        choices[0] = 99;
    }
    KiCombatRawActorHooks unchanged = *raw;
    KiCpuAiNativeRawStepResult r = ki_cpu_ai_native_step_raw_actors(
        &e, bank, tick, physical, mask, choices, NULL, NULL, NULL, NULL, &ai, raw);
    /* Only result storage is copied back; pointer is call-local and compared here
     * while still live, then deliberately cleared by this test wrapper. */
    memset(unchanged.results, 0, sizeof unchanged.results);
    KiCombatRawActorHooks after = *raw;
    memset(after.results, 0, sizeof after.results);
    assert(!memcmp(&after, &unchanged, sizeof after));
    raw->sound_calls = NULL;
    return r;
}

static void saved_game(const KiGame *g, uint8_t *out) {
    assert(ki_game_save(g, out, KI_GAME_STATE_CAPACITY) == STATE_BYTES);
}

static void scenarios(const Probe *base, const uint8_t *bank) {
    for (unsigned mode = 1; mode <= 24; ++mode) {
        Probe p = *base;
        p.g = malloc(sizeof *p.g);
        assert(p.g);
        *p.g = *base->g;
        p.observe = false;
        p.working = p.painter = p.prefix = 0;
        KiCombatRawActorHooks raw = {.slots = 3, .frame_clock = 80};
        KiCharacterSoundCallResult sr = {0};
        unsigned mask = 1u << p.slot;
        uint32_t stop = 0;
        bool no_effects = false;
        if (mode == 3) {
            p.g->combat.freeze_ticks = 1;
            stop = 0x88002a70u;
            no_effects = true;
        }
        if (mode == 4) {
            p.g->combat.players[p.slot].error = 0x88003e44u;
            stop = 0x88003e44u;
            no_effects = true;
        }
        if (mode == 5) {
            p.g->simulation.stage = 1;
            no_effects = true;
        }
        if (mode == 6) {
            p.g->simulation.fighters[1].depth_q8 = 1;
            no_effects = true;
        }
        if (mode == 7) {
            p.g->simulation.fighters[1].x_q8 = p.g->simulation.fighters[0].x_q8 + 2999;
            no_effects = true;
        }
        if (mode == 8) {
            mask = 0;
            p.expect_bf = false;
        }
        if (mode == 9) {
            mask = 4;
            no_effects = true;
        }
        if (mode >= 10 && mode <= 16) {
            no_effects = true;
        }
        if (mode == 17) {
            mask = 0;
            p.g->simulation.fighters[0].facing = 0;
            no_effects = true;
        }
        if (mode == 18) {
            mask = 0;
            p.g->simulation.stage = 1;
            no_effects = true;
        }
        if (mode == 19) {
            p.g->combat.input.cursor = 256;
            no_effects = true;
        }
        if (mode == 20) {
            p.g->combat.input.count = 257;
            no_effects = true;
        }
        if (mode == 21) {
            p.g->simulation.fighters[0].character = KI_CHARACTER_COUNT;
            no_effects = true;
        }
        if (mode == 22) {
            p.g->simulation.stage = 3;
        } /* Qualified identical X/Z mapping. */
        if (mode == 23) {
            p.g->combat.players[1 - p.slot].error = 0x88007548u;
            stop = 0x88007548u;
            no_effects = true;
        }
        if (mode == 24) {
            mask = 0;
            p.g->simulation.fighters[1].depth_q8 = 1;
            no_effects = true;
        }
        KiGame before = *p.g;
        Random rng = p.rng;
        unsigned count = before.combat.input.count, cursor = before.combat.input.cursor;
        if (mode == 8) {
            p.observe = true;
            observed = &p;
        }
        KiCpuAiNativeRawStepResult r = step(&p, bank, &raw, &sr, mode, mask, p.g->cpu_ai_output);
        p.observe = false;
        observed = NULL;
        if (no_effects) {
            assert(!memcmp(p.g, &before, sizeof before) && !memcmp(&p.rng, &rng, sizeof rng));
            assert(!r.called_slots);
            if (stop) {
                assert(r.status == KI_CPU_AI_RAW_STEP_GAME_STOPPED && r.source_address == stop);
            } else {
                assert(r.status == KI_CPU_AI_RAW_STEP_BAD_CONTEXT ||
                       r.status == KI_CPU_AI_RAW_STEP_UNBOUND);
            }
        } else if (mode == 8) {
            assert(r.status == KI_CPU_AI_RAW_STEP_COMPLETE && !r.called_slots && !p.rng.index &&
                   !p.prefix);
#ifdef INSTRUMENT
            assert(p.working == 2);
#endif
            assert(p.g->simulation.tick == before.simulation.tick + 1 &&
                   raw.results[0].status == KI_RAW_ACTOR_COMPLETE &&
                   raw.results[1].status == KI_RAW_ACTOR_COMPLETE);
            assert(p.g->combat.input.count == (count < 256 ? count + 1 : 256) &&
                   p.g->combat.input.cursor == ((cursor + 1) & 255));
        } else {
            stop = mode == 1 ? 0x88007664u : mode == 2 ? 0x8800767cu : 0x88003e44u;
            assert(r.status == KI_CPU_AI_RAW_STEP_GAME_STOPPED && r.source_address == stop &&
                   r.called_slots == mask);
            assert(r.engine[p.slot].event == KI_CPU_AI_ENGINE_RETURN_QUEUED);
            assert(p.rng.index == (mode <= 2 ? 2u : 3u));
            assert(raw.results[p.slot].direct.action == 0x25 &&
                   !p.g->combat.commands[p.slot].queued_action);
            assert(p.g->simulation.tick == before.simulation.tick &&
                   p.g->hud.tick == before.hud.tick);
            assert(p.g->combat.input.count == (count < 256 ? count + 1 : 256) &&
                   p.g->combat.input.cursor == ((cursor + 1) & 255));
            KiGame partial = *p.g;
            Random partial_rng = p.rng;
            unsigned prefixes = p.prefix;
            r = step(&p, bank, &raw, &sr, mode, mask, p.g->cpu_ai_output);
            assert(r.status == KI_CPU_AI_RAW_STEP_GAME_STOPPED && r.source_address == stop &&
                   !r.called_slots);
            assert(!memcmp(p.g, &partial, sizeof partial) &&
                   !memcmp(&p.rng, &partial_rng, sizeof partial_rng) && p.prefix == prefixes);
            /* Full pre-tick codec + external stream restore is the only valid retry. */
            uint8_t checkpoint[KI_GAME_STATE_CAPACITY];
            saved_game(&before, checkpoint);
            Probe other = *base;
            other.g = malloc(sizeof *other.g);
            assert(other.g);
            *other.g = before;
            other.rng = rng;
            other.observe = false;
            KiCombatRawActorHooks unrelated = {.slots = 3, .frame_clock = 80};
            KiCharacterSoundCallResult unrelated_sound = {0};
            (void)step(&other, bank, &unrelated, &unrelated_sound, mode, mask,
                       other.g->cpu_ai_output);
            free(other.g);
            assert(ki_game_load(p.g, checkpoint, STATE_BYTES));
            p.rng = rng;
            p.prefix = p.working = p.painter = 0;
            r = step(&p, bank, &raw, &sr, mode, mask, p.g->cpu_ai_output);
            assert(r.status == KI_CPU_AI_RAW_STEP_GAME_STOPPED && r.source_address == stop);
            assert(!memcmp(p.g, &partial, sizeof partial) &&
                   !memcmp(&p.rng, &partial_rng, sizeof partial_rng));
        }
        free(p.g);
    }
}

int main(int argc, char **argv) {
    assert(argc == 5);
    Probe p;
    setup(&p, argv[2]);
    assert(argv[4][0] == '0' || argv[4][0] == '1');
    if (argv[4][0] == '0') {
        mirror(&p);
    }
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank && fread(bank, 1, KI_FX_BYTES, f) == KI_FX_BYTES && !fclose(f));
    KiGame pre = *p.g;
    Probe pristine = p;
    pristine.g = &pre;
    KiCombatRawActorHooks raw = {.slots = 3, .frame_clock = 80};
    KiCharacterSoundCallResult sound_result = {0};
    unsigned tick = p.g->simulation.tick;
    observed = &p;
    p.observe = true;
    KiCpuAiNativeRawStepResult r =
        step(&p, bank, &raw, &sound_result, 0, 1u << p.slot, p.g->cpu_ai_output);
    p.observe = false;
    observed = NULL;
    assert(r.status == KI_CPU_AI_RAW_STEP_GAME_STOPPED && r.source_address == 0x88003e44u &&
           r.called_slots == (1u << p.slot));
    assert(r.engine[p.slot].event == KI_CPU_AI_ENGINE_RETURN_QUEUED &&
           raw.results[p.slot].direct.action == 0x25);
    assert(!p.g->combat.commands[p.slot].queued_action && p.rng.index == 3 &&
           sound_result.source_pc == 0x88003e44u);
    assert(p.g->simulation.tick == tick && p.g->hud.tick == pre.hud.tick && p.prefix == 3);
    assert(p.g->combat.input.count == pre.combat.input.count + 1 &&
           p.g->combat.input.cursor == ((pre.combat.input.cursor + 1) & 255));
    if (!p.slot) {
        KiFighter expected = pre.simulation.fighters[1];
        expected.forced_control = true;
        expected.forced_direction = 0;
        assert(raw.results[1].status == KI_RAW_ACTOR_UNRUN &&
               !memcmp(&p.g->simulation.fighters[1], &expected, sizeof expected));
    }
#ifdef INSTRUMENT
    assert(p.working == p.slot + 1 && p.painter == 1);
#endif
    uint8_t saved[KI_GAME_STATE_CAPACITY];
    saved_game(p.g, saved);
    f = fopen(argv[3], "wb");
    assert(f && fwrite(saved, 1, STATE_BYTES, f) == STATE_BYTES && !fclose(f));
    char rng_path[4096];
    assert(snprintf(rng_path, sizeof rng_path, "%s.rng", argv[3]) > 0);
    f = fopen(rng_path, "wb");
    assert(f && fwrite(&p.rng, 1, sizeof p.rng, f) == sizeof p.rng && !fclose(f));
    scenarios(&pristine, bank);
    puts(
        "RAW_ACTOR_FIRST_CONSUMER engine_BF25 prepared_axis working painter setup "
        "real_shared_selector consumed_draw device3E44 preflight24 retry_codec passed CONDITIONED");
    free(bank);
    free(p.g);
    return 0;
}
