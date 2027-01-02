/* Functional experiment: recovered strategy, provisional deterministic clock,
 * native actors. No claim of arcade Count/full actor/session parity. */
#include "runtime/arcade_ai.h"
#include "runtime/ai_clock/castle_cost.h"
#include "core/generated/hit_effects_data.h"
#include "runtime/projected_stage.h"
#include "runtime/session.h"
#include "core/ai/cpu_ai_native.h"
#include "core/combat/combat.c"
#include "core/stages.h"
#include "core/effects/shadow_draw.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t word(const uint8_t *b) {
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static KiProjectedScene6 castle_rooftop_seed;
static KiProjectedScene8 desert_rooftop_seed;
static uint8_t hud74_be[256];

static void reset_spinal(KiGame *g, const KiProjectedMotion *motion) {
    assert(ki_game_reset_castle_rooftop_players_from(g, KI_CHARACTER_COMBO, KI_CHARACTER_SPINAL, 2,
                                                     motion));
    assert(ki_game_castle_rooftop_scene_init(g, &castle_rooftop_seed));
}

static void reset_cinder(KiGame *g) {
    assert(ki_game_reset_desert_rooftop_players_from(g, KI_CHARACTER_COMBO, KI_CHARACTER_CINDER, 2,
                                                     NULL));
    assert(ki_game_desert_rooftop_scene_init(g, &desert_rooftop_seed));
}

static unsigned human(unsigned t) {
    unsigned phase = t % 240;
    if (phase < 60) {
        return 2; /* approach */
    }
    if (phase < 90) {
        return phase % 8 < 2 ? 16 : 0; /* LP taps */
    }
    if (phase < 120) {
        return 8 | (phase % 12 < 2 ? 64 : 0); /* crouch HP */
    }
    if (phase < 145) {
        return 2 | (phase == 120 ? 4 : 0); /* jump approach */
    }
    if (phase < 190) {
        return phase % 10 < 3 ? 128 : 0; /* LK */
    }
    return phase % 12 < 3 ? 64 : 0; /* standing HP */
}

static void glacius(const uint8_t *bank, FILE *trace) {
    assert(KI_CHARACTER_GLACIUS == 6 && ki_character_original(KI_CHARACTER_GLACIUS) == 5);
    KiGame g;
    assert(ki_game_reset_players(&g, KI_CHARACTER_COMBO, KI_CHARACTER_GLACIUS, 2));
    g.simulation.stage = 3;
    KiArcadeAiConfig config = ki_arcade_ai_glacius_config;
    KiArcadeAi e;
    assert(ki_arcade_ai_init_config(&e, &g, &config, trace));
    assert(!strcmp(ki_arcade_ai_cpu_name(&e), "Glacius") &&
           g.simulation.stage == KI1_STAGE_MOUNTAIN_TEMPLE);
    config.cpu_character = KI_CHARACTER_EYEDOL; /* Init owns its configuration copy. */
    unsigned previous = 0, changes = 0, repeats = 0, queued = 0, matched = 0, contacts = 0,
             cpu_hits = 0, human_hits = 0, last_serial = 0;
    uint32_t last_word = 0;
    for (unsigned t = 0; t < 1800; ++t) {
        unsigned held = human(t);
        KiTickInput in = {
            .tick = g.simulation.tick, .held = {held, 0}, .pressed = {held & ~previous, 0}};
        previous = held;
        unsigned cursor = g.combat.input.cursor, count = g.combat.input.count;
        bool ok = ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL);
        if (!ok) {
            fprintf(stderr,
                    "GLACIUS first stop t=%u reason=%s source=%08x read=%08x event=%u stage=%u "
                    "raw=%08x action=%u pc=%08x\n",
                    t, e.stop_reason, e.source_pc, e.read_address, e.last_decision.event,
                    e.last_decision.stage, word(e.published + 4), e.native_action, e.script);
            assert(ok);
        }
        assert(g.simulation.stage == KI1_STAGE_MOUNTAIN_TEMPLE &&
               g.simulation.fighters[1].character == KI_CHARACTER_GLACIUS);
        assert(g.combat.input.count == (count < 256 ? count + 1 : 256) &&
               g.combat.input.cursor == ((cursor + 1) & 255));
        assert(g.combat.input.samples[0][cursor] == word(e.published) &&
               g.combat.input.samples[1][cursor] == word(e.published + 4));
        uint32_t w = word(e.published + 4);
        changes += w != last_word;
        repeats += w && w == last_word;
        last_word = w;
        queued += e.queued_BF != 0;
        matched += e.queued_BF && !e.after_BF && e.native_action == e.queued_BF;
        if (g.combat.hit_event.serial != last_serial) {
            ++contacts;
            cpu_hits += g.combat.hit_event.attacker == 1;
            human_hits += g.combat.hit_event.attacker == 0;
            last_serial = g.combat.hit_event.serial;
        }
    }
    fprintf(stderr,
            "GLACIUS ticks=%u calls=%u draws=%u changes=%u repeats=%u queued=%u matched=%u "
            "contacts=%u human_hits=%u cpu_hits=%u life=%u/%u\n",
            e.ticks, e.calls, e.draws, changes, repeats, queued, matched, contacts, human_hits,
            cpu_hits, g.combat.vitals[0].life_q8, g.combat.vitals[1].life_q8);
    assert(e.calls == 1800 && e.ticks == 1800 && changes && contacts && human_hits && cpu_hits &&
           queued && matched == queued);
    /* Invalid configurations cannot mutate Game or draw; a copied config can
     * also be supplied from the previous experiment when explicitly resetting. */
    for (unsigned kind = 0; kind < 4; ++kind) {
        KiGame invalid;
        assert(ki_game_reset_players(&invalid, KI_CHARACTER_COMBO, KI_CHARACTER_GLACIUS, 2));
        invalid.simulation.stage = 3;
        KiGame before = invalid;
        KiArcadeAi failed;
        KiArcadeAiConfig bad = ki_arcade_ai_glacius_config;
        if (kind == 0) {
            bad.cpu_character = KI_CHARACTER_FULGORE;
        }
        if (kind == 1) {
            bad.stage = 15;
        }
        if (kind == 2) {
            bad.effective_level = 12;
        }
        assert(!ki_arcade_ai_init_config(&failed, &invalid, kind == 3 ? NULL : &bad, trace));
        assert(failed.stopped && !failed.initialized && !failed.draws && !failed.calls &&
               !memcmp(&invalid, &before, sizeof before));
    }
    assert(ki_game_reset_players(&g, KI_CHARACTER_COMBO, KI_CHARACTER_GLACIUS, 2));
    g.simulation.stage = 3;
    assert(ki_arcade_ai_init_config(&e, &g, &e.config, trace) &&
           !strcmp(ki_arcade_ai_cpu_name(&e), "Glacius"));
    /* The new matchup retains the original reached unsupported-dispatch latch. */
    g.cpu_ai_state.records[1].bytes[4] = 255;
    g.cpu_ai_state.records[1].bytes[5] = 1;
    g.combat.ai_actors[1].hint.cooldown = 2;
    KiCommandHistory history = g.combat.input;
    KiTickInput in = {0};
    assert(!ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
    assert(e.stopped && e.calls == 1 && !e.ticks &&
           e.last_decision.event == KI_CPU_AI_ENGINE_UNSUPPORTED && e.source_pc &&
           !memcmp(&history, &g.combat.input, sizeof history));
    KiGame partial = g;
    KiArcadeAi latched = e;
    assert(!ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
    assert(!memcmp(&partial, &g, sizeof g) && !memcmp(&latched, &e, sizeof e));
}

static bool castle_rooftop_logical1(void *context, uint32_t address, uint8_t *value) {
    assert(address == 1);
    ++*(unsigned *)context;
    *value = 0;
    return true; /* Conditioned first-EBAC observation, not palette-lifetime proof. */
}

static bool castle_rooftop_unavailable(void *context, uint32_t address, uint8_t *value) {
    assert(address == 1);
    ++*(unsigned *)context;
    *value = 0xee;
    return false;
}

static void spinal_canaries(const uint8_t *bank, FILE *trace) {
    /* Source1A1E8 binary32 per-load conversions, original-word kernel proof reused.
     * Row1 reproduces the native371 depth drift; row2 uses final original CSV
     * rawZ(-3437,+2571); row3 crosses the transient depth preimage's signed wrap;
     * row4 would wrap just one rawZ if68608 were incorrectly left in the domain. */
    static const int32_t cases[][7] = {
        {-24576, 24576, 198, 0, 49152, -256, 1},
        {-24576, 24576, 3437, -2571, 49518, -254, 31},
        {-2147400000, -2147350848, 2147483600, 2147477592, 49519, -254, 31},
        {-24576, 24576, -2147483600, -2147400000, 97075, -130, -221}};
    for (unsigned k = 0; k < sizeof cases / sizeof cases[0]; ++k) {
        KiGame g;
        reset_spinal(&g, NULL);
        KiProjectedScene6 scene = g.projected_scene6;
        for (unsigned p = 0; p < 2; ++p) {
            g.simulation.fighters[p].x_q8 = cases[k][p];
            g.simulation.fighters[p].depth_q8 = cases[k][2 + p];
        }
        KiArcadeAi e;
        assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_spinal_config, trace));
        assert(e.retained_distance == cases[k][4] && e.axis_x == cases[k][5] &&
               e.axis_z == cases[k][6]);
        assert(g.simulation.axis_x == -e.axis_x && g.simulation.axis_z == -e.axis_z &&
               g.simulation.stage == KI1_STAGE_CASTLE_ROOFTOP);
        assert(!memcmp(&scene, &g.projected_scene6, sizeof scene));
        for (unsigned p = 0; p < 2; ++p) {
            assert(g.simulation.fighters[p].x_q8 == cases[k][p] &&
                   g.simulation.fighters[p].depth_q8 == cases[k][2 + p]);
        }
    }
    /* Exact existing native53/54 bodies, conditioned at immutable source bytes.
     * This is a producer/consumer test, not a naturally selected morph claim. */
    KiGame g;
    reset_spinal(&g, NULL);
    KiArcadeAi e;
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_spinal_config, trace));
    unsigned reads = 0;
    ki_arcade_ai_bind_castle_rooftop_logical1(&e, castle_rooftop_logical1, &reads);
    g.combat.players[1] =
        (KiCombatState){.script = 0x8804fcf2, .frame = 9, .active = 1, .flags = 16};
    g.combat.commands[1].received_metadata = 1;
    KiInput idle = {0};
    advance_fighter_script(&g.combat, NULL, &g.simulation, 1, &idle);
    assert(!g.combat.players[1].error && g.simulation.fighters[1].character == KI_CHARACTER_COMBO &&
           g.combat.commands[1].morph_character == 3 && g.combat.commands[1].morph_palette == 13 &&
           g.combat.commands[1].body_palette == (g.combat.commands[0].body_palette | 128u) &&
           g.combat.commands[1].queued_action);
    KiGame producer = g;
    KiArcadeAi producer_context = e;
    KiTickInput input = {0};
    assert(ki_arcade_ai_step(&e, &g, bank, &input, NULL, NULL) &&
           g.simulation.stage == KI1_STAGE_CASTLE_ROOFTOP);
    g = producer;
    e = producer_context;
    g.combat.players[1].script = 0x8804f7d0;
    g.combat.players[1].timer_q8 = 0;
    advance_fighter_script(&g.combat, NULL, &g.simulation, 1, &idle);
    assert(!g.combat.players[1].error &&
           g.simulation.fighters[1].character == KI_CHARACTER_SPINAL &&
           !g.combat.commands[1].morph_character && !g.combat.commands[1].morph_palette &&
           g.combat.commands[1].body_palette == 13);
    assert(ki_arcade_ai_step(&e, &g, bank, &input, NULL, NULL));
    g = producer;
    e = producer_context;
    /* A reaction that cuts the copied ender short restores Spinal at
     * 030F8. The 03838 continuation bypasses 03594 for exactly one update. */
    g.combat.players[1] = (KiCombatState){0};
    g.combat.commands[1].previous_reaction = 16;
    g.combat.commands[1].queued_action = 0;
    g.combat.guards[1].ticks = 2;
    g.combat.round_ticks = 32;
    assert(ki_arcade_ai_step(&e, &g, bank, &input, NULL, NULL));
    assert(g.simulation.fighters[1].character == KI_CHARACTER_SPINAL &&
           !g.combat.commands[1].morph_character && g.combat.players[1].action == 74);
    assert(g.combat.guards[1].ticks == 2);
    KiTickInput resume = {.tick = g.simulation.tick};
    assert(ki_arcade_ai_step(&e, &g, bank, &resume, NULL, NULL));
    assert(g.combat.guards[1].ticks == 1);
    g = producer;
    e = producer_context;
    g.combat.commands[1].morph_character = 6;
    KiGame before = g;
    assert(!ki_arcade_ai_step(&e, &g, bank, &input, NULL, NULL) && e.stopped && !e.calls &&
           !memcmp(&before, &g, sizeof g));
    fprintf(stderr, "SPINAL CANARIES_PASS drift198 CSV_asymmetricZ wrapped_preimage "
                    "actual_native53_TJ_admission_54_restore malformedBC\n");
}

static void spinal(const uint8_t *bank, FILE *trace) {
    assert(KI_CHARACTER_SPINAL == 9 && ki_character_original(KI_CHARACTER_SPINAL) == 3);
    KiGame g;
    KiProjectedMotion motion = {0};
    reset_spinal(&g, &motion);
    KiArcadeAi e;
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_spinal_config, trace));
    assert(g.simulation.stage == KI1_STAGE_CASTLE_ROOFTOP &&
           g.cpu_ai_globals.difficulty.effective_level == 50 &&
           !g.cpu_ai_globals.difficulty.adjustment && !g.cpu_ai_globals.difficulty.special_actor);
    assert(e.axis_x == -256 && !e.axis_z && g.simulation.axis_x == 256 && !g.simulation.axis_z);
    g.simulation.fighters[0].motion_axis_x = INT32_MIN;
    g.simulation.fighters[0].motion_axis_z = INT32_MAX;
    g.simulation.fighters[1].motion_axis_x = 0x12345678;
    g.simulation.fighters[1].motion_axis_z = -17;
    KiCommandHistory history = g.combat.input;
    KiTickInput first = {0};
    assert(!ki_arcade_ai_step(&e, &g, bank, &first, NULL, NULL));
    assert(e.stopped && e.calls == 1 && !e.ticks && e.read_address == 1 &&
           !memcmp(&history, &g.combat.input, sizeof history));
    assert(g.simulation.fighters[0].motion_axis_x == INT32_MIN &&
           g.simulation.fighters[0].motion_axis_z == INT32_MAX &&
           g.simulation.fighters[1].motion_axis_x == 0x12345678 &&
           g.simulation.fighters[1].motion_axis_z == -17);
    fprintf(stderr, "SPINAL expected missing logical1 stop=%08x read=%08x\n", e.source_pc,
            e.read_address);
    reset_spinal(&g, &motion);
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_spinal_config, trace));
    unsigned unavailable_reads = 0;
    ki_arcade_ai_bind_castle_rooftop_logical1(&e, castle_rooftop_unavailable, &unavailable_reads);
    assert(!ki_arcade_ai_step(&e, &g, bank, &first, NULL, NULL) && e.source_pc == 0x8800f29c &&
           e.read_address == 1 && unavailable_reads == 1 && !e.ticks);
    reset_spinal(&g, &motion);
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_spinal_config, trace));
    unsigned reads = 0;
    ki_arcade_ai_bind_castle_rooftop_logical1(&e, castle_rooftop_logical1, &reads);
    const char *input_path = getenv("KI_SPINAL_TEST_INPUT_OUT");
    FILE *input_output = input_path ? fopen(input_path, "w") : NULL;
    assert(!input_path || input_output);
    unsigned previous = 0, contacts = 0, cpu_hits = 0, human_hits = 0, queued = 0, matched = 0,
             last_serial = 0, changes = 0, morph_ticks = 0;
    uint32_t last_word = 0;
    for (unsigned t = 0; t < 1800; ++t) {
        unsigned held = human(t);
        if (held & 3u) {
            held =
                (held & ~3u) |
                (g.simulation.fighters[0].screen_x < g.simulation.fighters[1].screen_x ? 2u : 1u);
        }
        if (input_output) {
            fprintf(input_output, "%u 0\n", held);
            fflush(input_output);
        }
        KiTickInput in = {
            .tick = g.simulation.tick, .held = {held, 0}, .pressed = {held & ~previous, 0}};
        previous = held;
        unsigned cursor = g.combat.input.cursor, count = g.combat.input.count;
        bool ok = ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL);
        if (!ok) {
            fprintf(stderr,
                    "SPINAL first stop t=%u reason=%s source=%08x read=%08x event=%u stage=%u "
                    "raw=%08x action=%u pc=%08x currentchar=%u BC=%u BD=%u depth=%d/%d\n",
                    t, e.stop_reason, e.source_pc, e.read_address, e.last_decision.event,
                    e.last_decision.stage, word(e.published + 4), e.native_action, e.script,
                    g.simulation.fighters[1].character, g.combat.commands[1].morph_character,
                    g.combat.commands[1].morph_palette, g.simulation.fighters[0].depth_q8,
                    g.simulation.fighters[1].depth_q8);
            assert(ok);
        }
        if (!t) {
            fprintf(stderr,
                    "SPINAL FIRST_CONSUMER_PASS calls=%u ticks=%u sourceaxis=%d/%d "
                    "nativeaxis=%d/%d reads=%u\n",
                    e.calls, e.ticks, e.axis_x, e.axis_z, g.simulation.axis_x, g.simulation.axis_z,
                    reads);
        }
        assert(g.simulation.stage == KI1_STAGE_CASTLE_ROOFTOP &&
               g.combat.input.count == (count < 256 ? count + 1 : 256) &&
               g.combat.input.cursor == ((cursor + 1) & 255));
        assert(g.combat.input.samples[0][cursor] == word(e.published) &&
               g.combat.input.samples[1][cursor] == word(e.published + 4));
        uint32_t w = word(e.published + 4);
        changes += w != last_word;
        last_word = w;
        queued += e.queued_BF != 0;
        matched += e.queued_BF && !e.after_BF && e.native_action == e.queued_BF;
        morph_ticks += g.combat.commands[1].morph_character != 0;
        if (g.combat.hit_event.serial != last_serial) {
            ++contacts;
            cpu_hits += g.combat.hit_event.attacker == 1;
            human_hits += g.combat.hit_event.attacker == 0;
            last_serial = g.combat.hit_event.serial;
        }
    }
    fprintf(stderr,
            "SPINAL ticks=%u calls=%u draws=%u changes=%u queued=%u matched=%u contacts=%u "
            "human_hits=%u cpu_hits=%u morph_ticks=%u logical1_reads=%u\n",
            e.ticks, e.calls, e.draws, changes, queued, matched, contacts, human_hits, cpu_hits,
            morph_ticks, reads);
    if (input_output) {
        assert(!fclose(input_output));
    }
    assert(e.calls == 1800 && e.ticks == 1800 && changes && queued && matched == queued &&
           contacts && human_hits && cpu_hits && reads);
}

typedef struct {
    KiGame *game;
    unsigned calls, late_calls;
    unsigned ticks[10];
} CinderLogical1;

static bool cinder_initial_logical1(void *context, uint32_t address, uint8_t *value) {
    CinderLogical1 *r = context;
    assert(r && r->game && address == 1);
    ++r->calls;
    fprintf(stderr, "CINDER LOGICAL1_READ tick=%u address=%08x available=%u value=%s\n",
            r->game->simulation.tick, address, r->game->simulation.tick == 0,
            r->game->simulation.tick == 0 ? "00" : "UNAVAILABLE");
    if (r->game->simulation.tick) {
        assert(r->late_calls < sizeof r->ticks / sizeof r->ticks[0]);
        r->ticks[r->late_calls++] = r->game->simulation.tick;
        return false;
    }
    *value = 0;
    return true; /* Actual original firstEBAC only; later owner unbound. */
}

typedef struct {
    unsigned calls;
    uint8_t byte;
    bool available;
} PolicyByte;

static bool policy_suffix_byte(void *context, uint32_t source, uint32_t address, uint8_t *value) {
    PolicyByte *p = context;
    assert(source == 0x8800f368 && address == 1);
    ++p->calls;
    *value = p->byte;
    return p->available;
}

static void cinder_policy_canaries(void) {
    /* Native suffix parity uses the root's independently executed original seven
     * words/all256 proof, not a guessed palette owner or intrinsic default byte. */
    for (unsigned v = 0; v < 256; ++v) {
        KiCpuAiVmRecord record = {0};
        record.bytes[0x1a] = 0xee;
        record.bytes[7] = 0xa5;
        KiCpuAiVmActor self = {.height = 1, .cooldown = 0xed}, opponent = {0};
        KiCpuAiVmGlobals globals = {.distance = 0x13100};
        PolicyByte byte = {.byte = (uint8_t)v, .available = true};
        KiCpuAiPolicyContext call = {
            .record = &record, .self = &self, .opponent = &opponent, .globals = &globals};
        KiCpuAiPolicyResult r =
            ki_cpu_ai_policy_category_with_source_read(&call, 0, policy_suffix_byte, &byte);
        assert(r.status == KI_CPU_AI_POLICY_CATEGORY_READY && r.category == 1 && !r.cooldown &&
               r.source_address == 0x8800f380 && byte.calls == 1 && !record.bytes[0x1a] &&
               !self.cooldown && record.bytes[7] == 0xa5);
    }
    /* Explicit source-aware false never retries a different normal reader. */
    KiCpuAiVmRecord record = {0};
    KiCpuAiVmActor self = {.height = 1}, other = {0};
    KiCpuAiVmGlobals globals = {.distance = 0x13100};
    unsigned normal = 0;
    PolicyByte poison = {.byte = 0xee, .available = false};
    KiCpuAiPolicyContext call = {.record = &record,
                                 .self = &self,
                                 .opponent = &other,
                                 .globals = &globals,
                                 .read_byte = castle_rooftop_logical1,
                                 .read_context = &normal};
    KiCpuAiPolicyResult r =
        ki_cpu_ai_policy_category_with_source_read(&call, 0, policy_suffix_byte, &poison);
    assert(r.status == KI_CPU_AI_POLICY_UNSUPPORTED_READ && r.source_address == 0x8800f368 &&
           r.read_address == 1 && poison.calls == 1 && !normal);
    fprintf(stderr, "CINDER F368_256_VALUES_AND_FALSE_NO_FALLBACK_PASS\n");
}

static uint32_t cinder_strict_draw(void *context) {
    KiArcadeAi *e = context;
    e->experimental_count += 0x12345u;
    ++e->draws;
    return ki_cpu_ai_random_advance(&e->rng_state, e->experimental_count);
}

static KiCpuAiNativeEngineContext cinder_engine(KiGame *g, KiArcadeAi *e) {
    return (KiCpuAiNativeEngineContext){
        .boundary = {.game = g, .self_slot = 1, .random = cinder_strict_draw, .random_context = e},
        .world_axis_x = (uint32_t)e->axis_x,
        .world_axis_z = (uint32_t)e->axis_z};
}

static void cinder(const uint8_t *bank, FILE *trace) {
    cinder_policy_canaries();
    assert(KI_CHARACTER_CINDER == 7 && ki_character_original(KI_CHARACTER_CINDER) == 7);
    KiGame g;
    reset_cinder(&g);
    KiArcadeAi e;
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_cinder_config, trace));
    assert(!strcmp(ki_arcade_ai_cpu_name(&e), "Cinder") &&
           g.simulation.stage == KI1_STAGE_DESERT_ROOFTOP &&
           g.cpu_ai_globals.difficulty.effective_level == 13 &&
           !g.cpu_ai_globals.difficulty.adjustment && !g.cpu_ai_globals.difficulty.special_actor);
    KiCommandHistory history = g.combat.input;
    KiCpuAiNativeEngineContext strict = cinder_engine(&g, &e);
    KiCpuAiEngineResult missing = ki_cpu_ai_native_engine_desert_rooftop(&strict, NULL, NULL);
    assert(missing.event == KI_CPU_AI_ENGINE_UNSUPPORTED && missing.source_address == 0x8800f368 &&
           missing.read_address == 1 && !memcmp(&history, &g.combat.input, sizeof history));
    fprintf(stderr, "CINDER strict expected missing logical1 stop=%08x read=%08x\n",
            missing.source_address, missing.read_address);
    reset_cinder(&g);
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_cinder_config, trace));
    unsigned failed_reads = 0;
    strict = cinder_engine(&g, &e);
    missing =
        ki_cpu_ai_native_engine_desert_rooftop(&strict, castle_rooftop_unavailable, &failed_reads);
    assert(missing.event == KI_CPU_AI_ENGINE_UNSUPPORTED && missing.source_address == 0x8800f368 &&
           missing.read_address == 1 && failed_reads == 1 && !e.ticks);
    /* Real adapter negative: decision-sensitive F29C must still require the
     * explicit input. This separately conditioned airborne-opponent enclosure
     * reaches F29C at native tick1, outside the initial observation's phase. */
    reset_cinder(&g);
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_cinder_config, trace));
    g.simulation.fighters[0].shadow_height_q8 = 1;
    g.simulation.tick = 1;
    CinderLogical1 late = {.game = &g};
    ki_arcade_ai_bind_projected_logical1(&e, cinder_initial_logical1, &late);
    KiTickInput late_input = {.tick = 1};
    history = g.combat.input;
    assert(!ki_arcade_ai_step(&e, &g, bank, &late_input, NULL, NULL) && e.source_pc == 0x8800f29c &&
           e.read_address == 1 && late.calls == 1 && late.late_calls == 1 && !e.ticks &&
           !memcmp(&history, &g.combat.input, sizeof history));
    fprintf(stderr, "CINDER lateF29C_UNAVAILABLE_PASS\n");
    /* Old projected entry keeps Castle Rooftop admission; the Desert Rooftop sibling rejects
     * other canonical arenas before engine/state/RNG effects. */
    reset_cinder(&g);
    KiGame before = g;
    KiCpuAiNativeEngineContext ctx = {.boundary = {.game = &g, .self_slot = 1}};
    KiCpuAiEngineResult wrong = ki_cpu_ai_native_engine_castle_rooftop(&ctx, NULL, NULL);
    assert(wrong.event == KI_CPU_AI_ENGINE_UNSUPPORTED && wrong.read_address == 0x88086238 &&
           !memcmp(&g, &before, sizeof g));
    g.simulation.stage = 3;
    before = g;
    wrong = ki_cpu_ai_native_engine_desert_rooftop(&ctx, NULL, NULL);
    assert(wrong.event == KI_CPU_AI_ENGINE_UNSUPPORTED && wrong.read_address == 0x88086238 &&
           !memcmp(&g, &before, sizeof g));
    /* Same existing source1A1E8 goldens under the separately qualified arena8
     * mapping, including unequal depth and a signed wrapped kernel preimage. */
    static const int32_t cases[][7] = {
        {-24576, 24576, 198, 0, 49152, -256, 1},
        {-24576, 24576, 3437, -2571, 49518, -254, 31},
        {-24576, 24576, -2147483600, -2147400000, 97075, -130, -221}};
    for (unsigned k = 0; k < sizeof cases / sizeof cases[0]; ++k) {
        reset_cinder(&g);
        KiProjectedScene8 scene = g.projected_scene8;
        for (unsigned p = 0; p < 2; ++p) {
            g.simulation.fighters[p].x_q8 = cases[k][p];
            g.simulation.fighters[p].depth_q8 = cases[k][2 + p];
        }
        assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_cinder_config, trace));
        assert(e.retained_distance == cases[k][4] && e.axis_x == cases[k][5] &&
               e.axis_z == cases[k][6] && g.simulation.axis_x == -e.axis_x &&
               g.simulation.axis_z == -e.axis_z && g.simulation.stage == KI1_STAGE_DESERT_ROOFTOP);
        assert(!memcmp(&scene, &g.projected_scene8, sizeof scene));
        for (unsigned p = 0; p < 2; ++p) {
            assert(g.simulation.fighters[p].x_q8 == cases[k][p] &&
                   g.simulation.fighters[p].depth_q8 == cases[k][2 + p]);
        }
    }
    reset_cinder(&g);
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_cinder_config, trace));
    CinderLogical1 reads = {.game = &g};
    ki_arcade_ai_bind_projected_logical1(&e, cinder_initial_logical1, &reads);
    const char *path = getenv("KI_CINDER_TEST_INPUT_OUT");
    FILE *inputs = path ? fopen(path, "w") : NULL;
    assert(!path || inputs);
    unsigned previous = 0, contacts = 0, human_hits = 0, cpu_hits = 0, last_serial = 0, changes = 0,
             queued = 0, matched = 0;
    uint32_t last_word = 0;
    for (unsigned t = 0; t < 1800; ++t) {
        unsigned held = human(t);
        if (held & 3u) {
            held =
                (held & ~3u) |
                (g.simulation.fighters[0].screen_x < g.simulation.fighters[1].screen_x ? 2u : 1u);
        }
        if (inputs) {
            fprintf(inputs, "%u 0\n", held);
            fflush(inputs);
        }
        KiTickInput in = {
            .tick = g.simulation.tick, .held = {held, 0}, .pressed = {held & ~previous, 0}};
        previous = held;
        unsigned cursor = g.combat.input.cursor, count = g.combat.input.count;
        if (t == 1677) {
            assert(g.combat.guards[1].active && g.combat.players[1].flags == 12);
            assert(g.simulation.fighters[1].action_mask == 255);
            assert(!g.combat.jump_gate[1] && !g.combat.round_ticks &&
                   g.combat.vitals[1].life_q8 == 7936);
        }
        bool ok = ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL);
        if (!ok) {
            fprintf(stderr,
                    "CINDER first stop t=%u reason=%s source=%08x read=%08x event=%u stage=%u "
                    "raw=%08x action=%u pc=%08x depth=%d/%d\n",
                    t, e.stop_reason, e.source_pc, e.read_address, e.last_decision.event,
                    e.last_decision.stage, word(e.published + 4), e.native_action, e.script,
                    g.simulation.fighters[0].depth_q8, g.simulation.fighters[1].depth_q8);
            assert(ok);
        }
        if (!t) {
            fprintf(stderr,
                    "CINDER FIRST_CONSUMER_PASS calls=%u ticks=%u sourceaxis=%d/%d "
                    "nativeaxis=%d/%d reads=%u\n",
                    e.calls, e.ticks, e.axis_x, e.axis_z, g.simulation.axis_x, g.simulation.axis_z,
                    reads.calls);
        }
        assert(g.simulation.stage == KI1_STAGE_DESERT_ROOFTOP &&
               ki_projected_scene8_valid(&g.projected_scene8, 1) &&
               g.combat.input.count == (count < 256 ? count + 1 : 256) &&
               g.combat.input.cursor == ((cursor + 1) & 255));
        assert(g.combat.input.samples[0][cursor] == word(e.published) &&
               g.combat.input.samples[1][cursor] == word(e.published + 4));
        uint32_t w = word(e.published + 4);
        if (t == 1677) {
            assert(w == 320 && (w & 64) && !g.combat.guards[1].active);
            assert(g.simulation.fighters[1].animation == KI_ANIM_JUMP);
        }
        changes += w != last_word;
        last_word = w;
        queued += e.queued_BF != 0;
        matched += e.queued_BF && !e.after_BF && e.native_action == e.queued_BF;
        if (g.combat.hit_event.serial != last_serial) {
            ++contacts;
            human_hits += g.combat.hit_event.attacker == 0;
            cpu_hits += g.combat.hit_event.attacker == 1;
            last_serial = g.combat.hit_event.serial;
        }
    }
    if (inputs) {
        assert(!fclose(inputs));
    }
    fprintf(stderr,
            "CINDER ticks=%u calls=%u draws=%u changes=%u queued=%u matched=%u contacts=%u "
            "human_hits=%u cpu_hits=%u logical1_reads=%u\n",
            e.ticks, e.calls, e.draws, changes, queued, matched, contacts, human_hits, cpu_hits,
            reads.calls);
    assert(e.ticks == 1800 && e.calls == 1800 && changes && queued && matched == queued &&
           contacts && human_hits && cpu_hits && reads.calls && reads.late_calls);
    assert(!fflush(trace));
    long end = ftell(trace);
    assert(end >= 0);
    rewind(trace);
    char line[2048];
    unsigned representatives = 0;
    while (fgets(line, sizeof line, trace)) {
        if (strstr(line, "qualification=VALUE_INDEPENDENT_F368")) {
            assert(strstr(line, "source=8800f368 address=00000001 value=00") &&
                   strstr(line, "palette_owner=UNAVAILABLE"));
            ++representatives;
        }
    }
    /* The two-axis threat rejection at 354 changes the later route. Pin every
     * denied read and require a representative for each denial. */
    static const unsigned expected[] = {233, 359, 1334, 1586, 1634, 1799};
    assert(representatives == reads.late_calls && representatives == 6 &&
           !memcmp(reads.ticks, expected, sizeof expected) && !fseek(trace, end, SEEK_SET));
    fprintf(stderr, "CINDER explicit_F368_representatives=%u strict_late_denials=%u\n",
            representatives, reads.late_calls);
}

static void reset_eyedol(KiGame *g) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_EYEDOL, 2));
    g->simulation.stage = 14;
    ki_simulation_project(&g->simulation);
}

typedef struct {
    KiGame *game;
    unsigned calls, late_calls;
} EyedolLogical1;

static bool eyedol_initial_logical1(void *context, uint32_t address, uint8_t *value) {
    EyedolLogical1 *r = context;
    assert(r && r->game && address == 1);
    ++r->calls;
    fprintf(stderr, "EYEDOL LOGICAL1_READ tick=%u address=%08x available=%u\n",
            r->game->simulation.tick, address, r->game->simulation.tick == 0);
    if (r->game->simulation.tick) {
        ++r->late_calls;
        return false;
    }
    *value = 0;
    return true; /* Actual firstP2EBAC only, no palette lifetime claim. */
}

static void eyedol_canaries(const uint8_t *bank, FILE *trace) {
    KiGame g;
    reset_eyedol(&g);
    KiArcadeAi e;
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_eyedol_config, trace));
    assert(e.retained_distance == 49152 && e.axis_x == 256 && !e.axis_z &&
           g.simulation.axis_x == 256 && !g.simulation.axis_z &&
           g.simulation.stage == KI1_STAGE_LAVA_BRIDGE);
    /* Source firstEBAC rawX F000/1B000 and rawZ10C00 share this flat mapping;
     * common translation/camera phase differ from native startup. */
    reset_eyedol(&g);
    g.simulation.fighters[0].x_q8 = 0xf000;
    g.simulation.fighters[1].x_q8 = 0x1b000;
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_eyedol_config, trace));
    assert(e.retained_distance == 49152 && e.axis_x == 256 && !e.axis_z &&
           g.simulation.stage == KI1_STAGE_LAVA_BRIDGE);
    KiCpuAiNativeEngineContext ctx = cinder_engine(&g, &e);
    KiGame before = g;
    KiCpuAiEngineResult bad = ki_cpu_ai_native_engine_desert_rooftop(&ctx, NULL, NULL);
    assert(bad.event == KI_CPU_AI_ENGINE_UNSUPPORTED && bad.read_address == 0x88086238 &&
           !memcmp(&before, &g, sizeof g));
    g.simulation.stage = 3;
    before = g;
    bad = ki_cpu_ai_native_engine_lava_bridge(&ctx, NULL, NULL);
    assert(bad.event == KI_CPU_AI_ENGINE_UNSUPPORTED && bad.read_address == 0x88086238 &&
           !memcmp(&before, &g, sizeof g));
    for (unsigned low = 0x20; low <= 0x21; ++low) {
        reset_eyedol(&g);
        assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_eyedol_config, trace));
        g.combat.players[1].group = 0xcafe0000u | low;
        g.combat.players[0].group = low == 0x20 ? 0x21 : 0x20;
        g.combat.base_group[1] = low == 0x20 ? 0x21 : 0x20;
        g.combat.players[1].action = low == 0x20 ? 0x21 : 0x20;
        EyedolLogical1 input = {.game = &g};
        ki_arcade_ai_bind_projected_logical1(&e, eyedol_initial_logical1, &input);
        KiTickInput tick = {0};
        assert(ki_arcade_ai_step(&e, &g, bank, &tick, NULL, NULL));
        assert((e.last_decision.stage == KI_CPU_AI_ENGINE_INTERRUPT) == (low == 0x20));
        assert(low != 0x20 || (!input.calls && !e.draws && !g.combat.players[1].group));
    }
    /* Actual native action14 descriptor produces healgroup32; the original
     * full-health EFC4/EFCC gate cancels it, before policy/RNG. No new heal rule. */
    reset_eyedol(&g);
    assert(select_action(&g.combat, NULL, &g.simulation, 1, 14, 0));
    assert(g.combat.players[1].group == 32 && g.combat.players[1].action == 14 &&
           g.combat.players[1].script);
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_eyedol_config, trace));
    KiTickInput tick = {0};
    assert(ki_arcade_ai_step(&e, &g, bank, &tick, NULL, NULL) &&
           e.last_decision.stage == KI_CPU_AI_ENGINE_INTERRUPT && !e.draws);
    assert(!g.combat.players[1].active && !g.combat.players[1].script &&
           !g.combat.players[1].group);
    assert(!fflush(trace));
    long end = ftell(trace);
    assert(end >= 0);
    rewind(trace);
    char line[2048];
    unsigned masks = 0;
    while (fgets(line, sizeof line, trace)) {
        if (strstr(line, "group=cafe002")) {
            assert(
                strstr(line, "group34=NATIVE_COMBAT_PRE_AI_LOW8 original_full_phase=UNQUALIFIED"));
            if (strstr(line, "group=cafe0020 low8=20")) {
                masks |= 1;
            }
            if (strstr(line, "group=cafe0021 low8=21")) {
                masks |= 2;
            }
        }
    }
    assert(masks == 3 && !fseek(trace, end, SEEK_SET));
    fprintf(stderr, "EYEDOL CANARIES_PASS flat14_sourceXYZ actual_native_group_low8_contradictions "
                    "healgroup32_full_health_cancel\n");
}

static void eyedol(const uint8_t *bank, FILE *trace) {
    eyedol_canaries(bank, trace);
    assert(KI_CHARACTER_EYEDOL == 10 && ki_character_original(KI_CHARACTER_EYEDOL) == 11);
    KiGame g;
    reset_eyedol(&g);
    KiArcadeAi e;
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_eyedol_config, trace));
    assert(!strcmp(ki_arcade_ai_cpu_name(&e), "Eyedol") &&
           g.simulation.stage == KI1_STAGE_LAVA_BRIDGE &&
           g.cpu_ai_globals.difficulty.effective_level == 50 &&
           !g.cpu_ai_globals.difficulty.adjustment && !g.cpu_ai_globals.difficulty.special_actor);
    /* Strict new flat14 path retains the missing actual34 owner stop, before
     * any palette/strategy substitution. Ordinary0/3 entry admission unchanged. */
    KiCpuAiNativeEngineContext strict = cinder_engine(&g, &e);
    KiCommandHistory history = g.combat.input;
    KiCpuAiEngineResult missing = ki_cpu_ai_native_engine_lava_bridge(&strict, NULL, NULL);
    assert(missing.event == KI_CPU_AI_ENGINE_UNSUPPORTED && missing.source_address == 0x8800efc4 &&
           missing.read_address == 0x8808bd34 &&
           !memcmp(&history, &g.combat.input, sizeof history));
    fprintf(stderr, "EYEDOL strict missing group34 stop=%08x read=%08x\n", missing.source_address,
            missing.read_address);
    /* Retain the first experimental failure as a permanent negative: native
     * currentgroup alone does not supply the sensitive first F29C/read1 byte. */
    reset_eyedol(&g);
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_eyedol_config, trace));
    KiTickInput absent = {0};
    history = g.combat.input;
    assert(!ki_arcade_ai_step(&e, &g, bank, &absent, NULL, NULL) && e.source_pc == 0x8800f29c &&
           e.read_address == 1 && e.calls == 1 && !e.ticks &&
           !memcmp(&history, &g.combat.input, sizeof history));
    fprintf(stderr, "EYEDOL strict first_F29C_missing_PASS\n");
    reset_eyedol(&g);
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_eyedol_config, trace));
    EyedolLogical1 reads = {.game = &g};
    ki_arcade_ai_bind_projected_logical1(&e, eyedol_initial_logical1, &reads);
    unsigned previous = 0, contacts = 0, human_hits = 0, cpu_hits = 0, last_serial = 0, changes = 0,
             queued = 0, matched = 0;
    uint32_t last_word = 0;
    const char *path = getenv("KI_EYEDOL_TEST_INPUT_OUT");
    FILE *inputs = path ? fopen(path, "w") : NULL;
    assert(!path || inputs);
    for (unsigned t = 0; t < 1800; ++t) {
        unsigned held = human(t);
        if (held & 3u) {
            held =
                (held & ~3u) |
                (g.simulation.fighters[0].screen_x < g.simulation.fighters[1].screen_x ? 2u : 1u);
        }
        if (inputs) {
            fprintf(inputs, "%u 0\n", held);
            fflush(inputs);
        }
        KiTickInput in = {
            .tick = g.simulation.tick, .held = {held, 0}, .pressed = {held & ~previous, 0}};
        previous = held;
        unsigned cursor = g.combat.input.cursor, count = g.combat.input.count;
        bool ok = ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL);
        if (!ok) {
            fprintf(stderr,
                    "EYEDOL first stop t=%u reason=%s source=%08x read=%08x event=%u stage=%u "
                    "raw=%08x action=%u pc=%08x group=%08x\n",
                    t, e.stop_reason, e.source_pc, e.read_address, e.last_decision.event,
                    e.last_decision.stage, word(e.published + 4), e.native_action, e.script,
                    g.combat.players[1].group);
            assert(ok);
        }
        if (!t) {
            fprintf(
                stderr,
                "EYEDOL FIRST_CONSUMER_PASS calls=%u ticks=%u sourceaxis=%d/%d nativeaxis=%d/%d\n",
                e.calls, e.ticks, e.axis_x, e.axis_z, g.simulation.axis_x, g.simulation.axis_z);
        }
        assert(g.simulation.stage == KI1_STAGE_LAVA_BRIDGE &&
               g.simulation.fighters[1].character == KI_CHARACTER_EYEDOL &&
               g.combat.input.count == (count < 256 ? count + 1 : 256) &&
               g.combat.input.cursor == ((cursor + 1) & 255));
        assert(g.combat.input.samples[0][cursor] == word(e.published) &&
               g.combat.input.samples[1][cursor] == word(e.published + 4));
        uint32_t w = word(e.published + 4);
        changes += w != last_word;
        last_word = w;
        queued += e.queued_BF != 0;
        matched += e.queued_BF && !e.after_BF && e.native_action == e.queued_BF;
        if (g.combat.hit_event.serial != last_serial) {
            ++contacts;
            human_hits += g.combat.hit_event.attacker == 0;
            cpu_hits += g.combat.hit_event.attacker == 1;
            last_serial = g.combat.hit_event.serial;
        }
    }
    if (inputs) {
        assert(!fclose(inputs));
    }
    fprintf(stderr,
            "EYEDOL ticks=%u calls=%u draws=%u changes=%u queued=%u matched=%u contacts=%u "
            "human_hits=%u cpu_hits=%u\n",
            e.ticks, e.calls, e.draws, changes, queued, matched, contacts, human_hits, cpu_hits);
    assert(e.ticks == 1800 && e.calls == 1800 && changes && queued && matched == queued &&
           contacts && human_hits && cpu_hits && reads.calls == 1 && !reads.late_calls);
}

typedef struct {
    const uint8_t *be;
    KiGame *game;
    unsigned calls, fail;
    bool observe;
    uint8_t old01, old49;
} Hud74Input;

static bool hud74_read(void *context, uint32_t address, uint64_t *value) {
    Hud74Input *r = context;
    assert(r && r->be && address >= 0x88094b00u && address <= 0x88094bf8u && !(address & 7));
    unsigned group = (address - 0x88094b00u) / 8;
    assert(group == r->calls % 32);
    ++r->calls;
    assert(r->game->palette_commands.source_cache_359c8 == 0x88094b00u);
    if (r->observe) {
        assert(r->game->palette_commands.scratch_01 == (group ? r->be[0] : r->old01));
        assert(r->game->palette_commands.scratch_49 == (group > 9 ? r->be[0x48] : r->old49));
    }
    if (group == r->fail) {
        *value = UINT64_MAX;
        return false;
    }
    uint64_t raw = 0;
    unsigned off = group * 8;
    for (unsigned b = 0; b < 8; ++b) {
        raw |= (uint64_t)r->be[(off + b) ^ 1u] << (8 * b);
    }
    *value = raw;
    return true;
}

static bool logical_one(void *context, uint32_t address, uint8_t *value) {
    assert(address == 1);
    ++*(unsigned *)context;
    *value = 1;
    return true;
}

static void eyedol_hud_phase(const uint8_t *bank, FILE *trace) {
    assert(hud74_be[0] == 0 && hud74_be[0x48] == 0x17); /* Original source bytes01/49. */
    for (unsigned n = 0; n < 3; ++n) {
        const unsigned failures[] = {0, 9, 31};
        KiGame g;
        reset_eyedol(&g);
        KiArcadeAi e;
        assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_eyedol_config, trace));
        g.palette_commands = (KiPaletteCommandState){0xdeadbeef, 0xa5, 0xb6};
        KiGame before = g;
        unsigned conflict = 0;
        ki_arcade_ai_bind_projected_logical1(&e, logical_one, &conflict);
        Hud74Input r = {.be = hud74_be,
                        .game = &g,
                        .fail = failures[n],
                        .observe = true,
                        .old01 = 0xa5,
                        .old49 = 0xb6};
        assert(ki_arcade_ai_bind_hud74_phase(&e, hud74_read, &r));
        KiTickInput in = {.held = {516, 0}, .pressed = {516, 0}};
        assert(!ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL) && e.stopped && !e.calls &&
               !e.draws && !e.ticks && e.source_pc == 0x88002018 &&
               e.read_address == 0x88094b00 + failures[n] * 8 && r.calls == failures[n] + 1 &&
               !conflict);
        before.palette_commands.source_cache_359c8 = 0x88094b00;
        if (failures[n] > 0) {
            before.palette_commands.scratch_01 = hud74_be[0];
        }
        if (failures[n] > 9) {
            before.palette_commands.scratch_49 = hud74_be[0x48];
        }
        assert(!memcmp(&before, &g, sizeof g));
        KiArcadeAi latched = e;
        assert(!ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL) &&
               !memcmp(&latched, &e, sizeof e) && !memcmp(&before, &g, sizeof g));
    }
    /* Full original row publication outranks a contradictory external byte1.
     * A separately conditioned altered firstcolor exercises the source==1 branch;
     * it is a test input, never production palette data or an injected decision. */
    for (unsigned byte = 0; byte <= 1; ++byte) {
        uint8_t row[256];
        memcpy(row, hud74_be, sizeof row);
        row[0] = (uint8_t)byte;
        KiGame g, strict;
        reset_eyedol(&g);
        strict = g;
        KiArcadeAi e, reference;
        assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_eyedol_config, trace) &&
               ki_arcade_ai_init_config(&reference, &strict, &ki_arcade_ai_eyedol_config, trace));
        unsigned conflicting = 0, reference_reads = 0;
        ki_arcade_ai_bind_projected_logical1(&e, logical_one, &conflicting);
        EyedolLogical1 zero = {.game = &strict};
        ki_arcade_ai_bind_projected_logical1(&reference,
                                             byte ? logical_one : eyedol_initial_logical1,
                                             byte ? (void *)&reference_reads : (void *)&zero);
        Hud74Input r = {.be = row, .game = &g, .fail = 32};
        assert(ki_arcade_ai_bind_hud74_phase(&e, hud74_read, &r));
        KiTickInput in = {0};
        assert(ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL) &&
               ki_arcade_ai_step(&reference, &strict, bank, &in, NULL, NULL));
        assert(r.calls == 32 && !conflicting && g.palette_commands.scratch_01 == byte &&
               g.palette_commands.scratch_49 == 0x17 &&
               g.palette_commands.source_cache_359c8 == 0x88094b00 && e.draws == reference.draws &&
               e.rng_state == reference.rng_state &&
               !memcmp(&e.last_decision, &reference.last_decision, sizeof e.last_decision) &&
               !memcmp(e.published, reference.published, 14));
        strict.palette_commands = g.palette_commands;
        assert(!memcmp(&g, &strict, sizeof g));
    }
    /* Keep the reported freeze's 159 input rows. Completing the heal cancel
     * advances the fight to the same unconfigured F29C read at tick 136. */
    static const unsigned replay[][2] = {{46, 0}, {34, 2}, {10, 6}, {1, 2},   {15, 0}, {7, 512},
                                         {11, 0}, {2, 2},  {2, 6},  {7, 518}, {13, 6}, {11, 2}};
    const unsigned missing_palette_tick = 136;
    KiGame g, old;
    reset_eyedol(&g);
    old = g;
    KiArcadeAi e, baseline;
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_eyedol_config, trace) &&
           ki_arcade_ai_init_config(&baseline, &old, &ki_arcade_ai_eyedol_config, trace));
    Hud74Input r = {.be = hud74_be, .game = &g, .fail = 32};
    assert(ki_arcade_ai_bind_hud74_phase(&e, hud74_read, &r));
    EyedolLogical1 initial = {.game = &old};
    ki_arcade_ai_bind_projected_logical1(&baseline, eyedol_initial_logical1, &initial);
    unsigned tick = 0, previous = 0;
    for (unsigned run = 0; run < sizeof replay / sizeof replay[0]; ++run) {
        for (unsigned i = 0; i < replay[run][0]; ++i, ++tick) {
            unsigned held = replay[run][1];
            KiTickInput in = {.tick = tick, .held = {held, 0}, .pressed = {held & ~previous, 0}};
            previous = held;
            bool legacy_ran = ki_arcade_ai_step(&baseline, &old, bank, &in, NULL, NULL);
            assert(legacy_ran == (tick < missing_palette_tick));
            if (tick == missing_palette_tick) {
                assert(baseline.source_pc == 0x8800f29c && baseline.read_address == 1 &&
                       initial.late_calls == 1);
            }
            assert(ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
            if (tick < missing_palette_tick) {
                KiGame adjusted = old;
                adjusted.palette_commands = g.palette_commands;
                assert(!memcmp(&adjusted, &g, sizeof g) && e.rng_state == baseline.rng_state &&
                       !memcmp(e.published, baseline.published, 14));
            }
        }
    }
    assert(tick == 159 && r.calls == 159 * 32 && e.calls == 159 && e.ticks == 159 && !e.stopped);
    /* Paired continuation with separately restored Game and rebound transient
     * palette borrow, while another model instance runs between the two calls. */
    uint8_t *wire = malloc(94912), *again = malloc(94912);
    assert(wire && again && ki_game_save(&g, wire, 94912) == 94912);
    KiGame restored, noise;
    assert(ki_game_load(&restored, wire, 94912));
    reset_eyedol(&noise);
    KiArcadeAi er = e, en;
    assert(ki_arcade_ai_init_config(&en, &noise, &ki_arcade_ai_eyedol_config, trace));
    Hud74Input rr = {.be = hud74_be, .game = &restored, .fail = 32},
               rn = {.be = hud74_be, .game = &noise, .fail = 32};
    assert(ki_arcade_ai_bind_hud74_phase(&er, hud74_read, &rr) &&
           ki_arcade_ai_bind_hud74_phase(&en, hud74_read, &rn));
    for (unsigned t = 0; t < 40; ++t) {
        KiTickInput in = {.tick = g.simulation.tick};
        assert(ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
        KiTickInput other = {.tick = noise.simulation.tick, .held = {t % 8 < 2 ? 516 : 0, 0}};
        assert(ki_arcade_ai_step(&en, &noise, bank, &other, NULL, NULL));
        assert(ki_arcade_ai_step(&er, &restored, bank, &in, NULL, NULL));
        assert(ki_game_save(&g, wire, 94912) == 94912 &&
               ki_game_save(&restored, again, 94912) == 94912 && !memcmp(wire, again, 94912) &&
               e.draws == er.draws && e.rng_state == er.rng_state &&
               !memcmp(e.published, er.published, 14));
    }
    free(wire);
    free(again);
    fprintf(stderr,
            "EYEDOL HUD74_PHASE_PASS actual_row32loads fail0_9_31_poison_beforeAI "
            "canonicalpriority byte1_sourcecontrol strict_F29C_tick=%u restored_interleaved\n",
            missing_palette_tick);
}

static void session_quiet(const uint8_t *bank, FILE *trace) {
    /* Session scheduling is native/provisional. These calls must not execute a
     * recovered decision, the optional HUD phase, or its external random stream. */
    for (unsigned kind = 0; kind < 8; ++kind) {
        KiGame g;
        reset_eyedol(&g);
        KiArcadeAi e;
        assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_eyedol_config, trace));
        Hud74Input r = {.be = hud74_be, .game = &g, .fail = 0};
        assert(ki_arcade_ai_bind_hud74_phase(&e, hud74_read, &r));
        KiTickInput in = {0};
        if (kind < 4) {
            if (kind & 1) {
                in.pressed[kind / 2] = 1;
            } else {
                in.held[kind / 2] = 1;
            }
        }
        if (kind == 4) {
            in.tick = 1;
        }
        if (kind == 5) {
            in.held[0] = 1024;
        }
        if (kind >= 6) {
            g.combat.players[kind - 6].error = 0x12340000u + kind;
        }
        KiGame before = g;
        KiArcadeAi prior = e;
        assert(!ki_arcade_ai_step_quiet(&e, &g, bank, &in, NULL, NULL) && e.stopped &&
               e.stop_reason);
        assert(!memcmp(&g, &before, sizeof g) && !r.calls && e.calls == prior.calls &&
               e.draws == prior.draws && e.ticks == prior.ticks && e.rng_state == prior.rng_state &&
               e.experimental_count == prior.experimental_count);
        KiArcadeAi latched = e;
        assert(!ki_arcade_ai_step_quiet(&e, &g, bank, &in, NULL, NULL) &&
               !memcmp(&g, &before, sizeof g) && !memcmp(&e, &latched, sizeof e));
    }
    KiGame g;
    reset_eyedol(&g);
    KiArcadeAi e;
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_eyedol_config, trace));
    Hud74Input r = {.be = hud74_be, .game = &g, .fail = 0};
    assert(ki_arcade_ai_bind_hud74_phase(&e, hud74_read, &r));
    g.palette_commands = (KiPaletteCommandState){0xdeadbeef, 0xa5, 0xb6};
    KiPaletteCommandState palette = g.palette_commands;
    KiArcadeAi prior = e;
    const uint8_t old[14] = {0, 3, 0, 4, 0x21, 2, 0x44, 0x10, 0xa1, 0xb2, 0xc3, 0xd4, 0xe5, 0xf6};
    memcpy(g.cpu_ai_output, old, 14);
    for (unsigned tick = 0; tick < 112; ++tick) {
        unsigned cursor = g.combat.input.cursor, count = g.combat.input.count;
        uint8_t expected[14] = {0};
        if (!tick) {
            expected[9] = 3;
            expected[12] = 0x21;
            expected[13] = 2;
        }
        KiTickInput in = {.tick = g.simulation.tick};
        assert(ki_arcade_ai_step_quiet(&e, &g, bank, &in, NULL, NULL));
        assert(g.simulation.tick == tick + 1 && g.combat.input.cursor == ((cursor + 1) & 255) &&
               g.combat.input.count == (count < 256 ? count + 1 : 256));
        assert(!g.combat.input.samples[0][cursor] && !g.combat.input.samples[1][cursor]);
        assert(!memcmp(g.cpu_ai_output, expected, 14) && !memcmp(e.sampled, expected, 14) &&
               !memcmp(e.published, expected, 14));
        assert(!memcmp(&g.palette_commands, &palette, sizeof palette) && !r.calls);
        assert(e.calls == prior.calls && e.draws == prior.draws && e.ticks == prior.ticks &&
               e.rng_state == prior.rng_state && e.experimental_count == prior.experimental_count &&
               !memcmp(&e.last_decision, &prior.last_decision, sizeof e.last_decision));
        assert(!g.combat.players[0].error && !g.combat.players[1].error);
    }
    /* First engine call happens after the entire112-tick READY interval. The
     * same real row borrow now succeeds, proving quiet did not consume it. */
    r.fail = 32;
    KiTickInput first = {.tick = g.simulation.tick};
    assert(ki_arcade_ai_step(&e, &g, bank, &first, NULL, NULL));
    assert(g.simulation.tick == 113 && e.calls == 1 && e.ticks == 1 && r.calls == 32 && !e.stopped);
    assert(!g.combat.players[0].error && !g.combat.players[1].error);
    /* The retreat only clears a pending push when the step is admitted. */
    reset_eyedol(&g);
    KiFighter *back = &g.simulation.fighters[1];
    back->push_notice = 8;
    back->x_q8 = g.simulation.fighters[0].x_q8 + 192 * 256 + 1;
    ki_simulation_round_retreat(&g.simulation, 1);
    assert(back->push_notice == 8);
    --back->x_q8;
    ki_simulation_round_retreat(&g.simulation, 1);
    assert(!back->push_notice && back->animation == KI_ANIM_BACKWARD);
    /* Native first-bar and result clocks require continuation even with no AI. */
    reset_eyedol(&g);
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_eyedol_config, trace));
    r = (Hud74Input){.be = hud74_be, .game = &g, .fail = 0};
    assert(ki_arcade_ai_bind_hud74_phase(&e, hud74_read, &r));
    g.combat.round_ticks = 111;
    g.combat.finishing.result_owner = 9;
    g.combat.finishing.result_ticks = 120;
    KiTickInput neutral = {0};
    assert(ki_arcade_ai_step_quiet(&e, &g, bank, &neutral, NULL, NULL));
    assert(g.simulation.tick == 1 && g.combat.round_ticks == 110 &&
           g.combat.finishing.result_ticks == 119 && !e.calls && !e.draws && !e.ticks && !r.calls);
    /* A reached native VM failure is retained after the one quiet history/tick;
     * subsequent calls cannot retry it or run a recovered decision. */
    reset_eyedol(&g);
    assert(ki_arcade_ai_init_config(&e, &g, &ki_arcade_ai_eyedol_config, trace));
    r = (Hud74Input){.be = hud74_be, .game = &g, .fail = 0};
    assert(ki_arcade_ai_bind_hud74_phase(&e, hud74_read, &r));
    g.combat.players[0].active = 1;
    g.combat.players[0].timer_q8 = 0;
    g.combat.players[0].script = 0xdeadbeef;
    assert(!ki_arcade_ai_step_quiet(&e, &g, bank, &neutral, NULL, NULL) && e.stopped &&
           !strcmp(e.stop_reason, "native_vm_error"));
    assert(g.simulation.tick == 1 && g.combat.input.count == 1 &&
           g.combat.players[0].error == 0xdeadbeef && !e.calls && !e.draws && !e.ticks && !r.calls);
    KiGame partial = g;
    KiArcadeAi latched = e;
    assert(!ki_arcade_ai_step_quiet(&e, &g, bank, &neutral, NULL, NULL) &&
           !memcmp(&g, &partial, sizeof g) && !memcmp(&e, &latched, sizeof e));
    fprintf(stderr, "SESSION_QUIET_PASS READY112 then_actual_AI releases_once "
                    "native_round_result_clocks no_palette_engine_rng failure_latches\n");
}

static void reset_arcade(KiGame *g, unsigned human_character, unsigned cpu_character,
                         unsigned stage) {
    if (stage == KI1_STAGE_CASTLE_ROOFTOP) {
        assert(
            ki_game_reset_castle_rooftop_players_from(g, human_character, cpu_character, 2, NULL));
        assert(ki_game_castle_rooftop_scene_init(g, &castle_rooftop_seed));
    } else if (stage == KI1_STAGE_DESERT_ROOFTOP) {
        assert(
            ki_game_reset_desert_rooftop_players_from(g, human_character, cpu_character, 2, NULL));
        assert(ki_game_desert_rooftop_scene_init(g, &desert_rooftop_seed));
    } else {
        assert(ki_game_reset_players(g, human_character, cpu_character, 2));
        g->simulation.stage = stage;
        ki_simulation_project(&g->simulation);
    }
}

typedef struct {
    uint64_t cycle;
    unsigned draws;
    bool repeat, reject_plan, check_pad;
    unsigned plans;
    const KiGame *game;
} SampleClock;

static bool plan_ready_clock(void *context, const KiCpuAiClock *engine, const KiGame *game,
                             const uint8_t trail_ticks[2]) {
    SampleClock *samples = context;
    assert(!samples->plans && !samples->draws && game == samples->game);
    assert(engine->entry_cycles == 10140 && !engine->return_cycles);
    assert(!trail_ticks[0] && !trail_ticks[1] && !game->simulation.tick);
    if (samples->check_pad) {
        const uint8_t pads[14] = {[10] = 0x35, [11] = 0xa6};
        assert(!memcmp(game->cpu_ai_output, pads, sizeof pads));
    }
    ++samples->plans;
    return !samples->reject_plan;
}

static uint64_t sample_actor_clock(void *context, const KiCpuAiClock *engine, bool damage,
                                   unsigned victim, unsigned range) {
    SampleClock *s = context;
    assert(!damage && !victim && !range);
    if (!s->draws) {
        assert(s->game->simulation.fighters[0].motion_rate == 208);
        assert(s->game->simulation.fighters[0].script_rate == 208);
        s->cycle = engine->return_cycles ? engine->return_cycles : engine->entry_cycles;
    }
    if (!s->repeat || !s->draws) {
        s->cycle += 301;
    }
    ++s->draws;
    return s->cycle;
}

static void opening_cue(void *context, const KiSoundEvent *event) {
    unsigned *count = context;
    assert(event->tick == 32 && event->source == 0x8800c38c && event->direct &&
           event->value == 1388);
    ++*count;
}

static void arcade_speed(const uint8_t *bank, FILE *trace) {
    KiArcadeAi e;
    ki_arcade_ai_new_seeded_run(&e, 123, trace);
    for (int ports = 3; ports >= 0; --ports) {
        KiGame g;
        reset_arcade(&g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_CASTLE_INTERIOR);
        KiArcadeAiBout bout = {
            KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_CASTLE_INTERIOR, {13, 0, 0}};
        Hud74Input row = {.be = hud74_be, .game = &g, .fail = 32};
        assert(ki_arcade_ai_begin_selected_bout(&e, &g, &bout, hud74_read, &row, ports));
        unsigned rate = ports == 3 ? 320 : 208;
        for (unsigned p = 0; p < 2; ++p) {
            assert(g.combat.base_rate[p] == rate * 65537u);
            assert(g.simulation.fighters[p].motion_rate == rate);
            assert(g.simulation.fighters[p].script_rate == rate);
        }
        KiTickInput input = {0};
        assert(ki_arcade_ai_step_inactive(&e, &g, bank, &input, NULL, NULL));
        for (unsigned p = 0; p < 2; ++p) {
            assert(g.combat.base_rate[p] == rate * 65537u);
            assert(g.simulation.fighters[p].script_rate == rate);
        }
        unsigned cues = 0;
        for (input.tick = 1; input.tick < KI_SESSION_CPU_START; ++input.tick) {
            assert(ki_arcade_ai_step_inactive(&e, &g, bank, &input, opening_cue, &cues));
            assert(cues == (input.tick >= 31));
        }
    }
}

typedef struct {
    const KiGame *game;
    const uint8_t *bank;
    unsigned next;
} ActorProbe;

static void world_probe(void *context, const KiSimulation *s, const KiCombatRuntime *r,
                        unsigned clock, bool shaking) {
    ActorProbe *probe = context;
    (void)clock;
    (void)shaking;
    assert(s == &probe->game->simulation && r == &probe->game->combat && probe->next == 32);
    ++probe->next;
}

static void movement_probe(void *context, const KiSimulation *s, unsigned p, unsigned flags) {
    ActorProbe *probe = context;
    (void)flags;
    assert(s == &probe->game->simulation && p == probe->next && p < 2);
    ++probe->next;
}

static void effect_probe(void *context, const KiSimulation *s, unsigned i, const uint8_t *bank,
                         const int32_t *prior, unsigned spread) {
    ActorProbe *probe = context;
    assert(s == &probe->game->simulation && bank == probe->bank);
    assert(i == probe->next && i >= 2 && i < 32 && !spread);
    assert(prior[i] == probe->game->effects.actors[i].sx);
    ++probe->next;
}

static void castle_measurement(void) {
    KiGame g;
    reset_arcade(&g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_CASTLE_INTERIOR);
    g.combat.cpu_mask = 2;
    KiClockWork w = {.world = 1, .background = 1};
    KiCpuAiClock clock = {.return_cycles = 1};
    KiArcadeAiSamples samples;
    memset(&samples, 0x5a, sizeof samples);
    samples.count = 3;
    unsigned char saved[sizeof samples];
    memcpy(saved, &samples, sizeof samples);
    unsigned render = 42;
    w.fighters[0].frozen = w.fighters[1].frozen = 1;
    for (unsigned i = 2; i < 31; ++i) {
        w.slot[i] = 1;
    }
    assert(!ki_castle_clock_measure(&g, &clock, &w, &samples, &render, NULL));
    w.slot[31] = 1;
    w.fighters[1].frozen = 0;
    assert(!ki_castle_clock_measure(&g, &clock, &w, &samples, &render, NULL));
    w.fighters[1].frozen = 1;
    g.combat.cpu_mask = 1;
    assert(!ki_castle_clock_measure(&g, &clock, &w, &samples, &render, NULL));
    assert(render == 42 && samples.count == 3);
    assert(!memcmp(saved, &samples, sizeof samples));
    g.combat.cpu_mask = 2;
    assert(ki_castle_clock_measure(&g, &clock, &w, &samples, &render, NULL));
    assert(render > 42 && samples.count == 0);
    KiArcadeAiSamples empty = {0};
    assert(!memcmp(&empty, &samples, sizeof samples));
    KiClockCost observation;
    memset(&observation, 0x5a, sizeof observation);
    unsigned repeat = 0;
    assert(castle_measure_samples(&g, &clock, &w, &observation, &repeat, NULL));
    assert(repeat == render && !observation.samples.count && !observation.samples.serviced_sound &&
           !observation.samples.serviced_contact);
    assert(observation.samples.offsets[0] == 0x5a5a5a5au);
}

static void arcade_timing(const uint8_t *bank, FILE *trace) {
    for (unsigned replay = 0; replay < 5; ++replay) {
        /* Repeat the successful READY step with a between-poll tap
         * and a nonzero gap between the two release words. */
        unsigned test = replay == 4 ? 0 : replay;
        KiGame g;
        reset_arcade(&g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_CASTLE_INTERIOR);
        KiArcadeAi e;
        const uint32_t seed = 123;
        ki_arcade_ai_new_seeded_run(&e, seed, trace);
        KiArcadeAiBout bout = {
            KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_CASTLE_INTERIOR, {13, 0, 0}};
        Hud74Input row = {.be = hud74_be, .game = &g, .fail = 32};
        assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &row));
        for (unsigned p = 0; p < 2; ++p) {
            assert(g.combat.base_rate[p] == 0x00d000d0u);
            assert(g.simulation.fighters[p].motion_rate == 208);
            assert(g.simulation.fighters[p].script_rate == 208);
        }
        g.simulation.fighters[0].motion_rate = 96;
        g.simulation.fighters[0].script_rate = 128;
        SampleClock samples = {.repeat = test == 1, .reject_plan = test == 3, .game = &g};
        ActorProbe probe = {.game = &g, .bank = bank};
        const KiActorWorkHooks work = {&probe, movement_probe, effect_probe};
        const KiCombatWorkHooks combat = {.context = &probe, .world = world_probe};
        KiArcadeAiTiming time = {.frame = 10000,
                                 .combat_work = test == 1 ? NULL : &combat,
                                 .work = test == 1 ? NULL : &work,
                                 .epoch = 100,
                                 .entry = 10140,
                                 .sample = sample_actor_clock,
                                 .plan_actors = test == 1 ? NULL : plan_ready_clock,
                                 .context = &samples};
        KiTickInput in = {0};
        if (test == 2) {
            time.entry = time.frame - 1;
        }
        if (replay == 4) {
            samples.check_pad = true;
            in.pressed[0] = 0x10;
            g.cpu_ai_output[10] = 0x35;
            g.cpu_ai_output[11] = 0xa6;
        }
        bool ok = ki_arcade_ai_step_clocked(&e, &g, bank, &in, NULL, NULL, &time);
        if (replay == 4) {
            const uint8_t pads[14] = {[10] = 0x35, [11] = 0xa6};
            assert(!memcmp(e.sampled, pads, sizeof pads));
            assert(!memcmp(e.published, pads, sizeof pads));
            /* The READY gate then selects zero at 298C. 2990
             * clears the entire first release word, including the gap. */
            assert(!memcmp(g.cpu_ai_output, (uint8_t[14]){0}, sizeof pads));
        }
        assert(samples.plans == (test == 0 || test == 3));
        assert(probe.next == (test == 0 ? 33u : 0u));
        if (test == 3) {
            assert(!g.simulation.tick && !e.frame_clock);
        }
        assert(!e.calls && ok == (test == 0) && e.stopped == !ok);
        assert(samples.draws == (test == 0 ? 3u : test == 1 ? 2u : 0u));
        assert(e.draws == (test == 0 ? 3u : test == 1 ? 1u : 0u));
        uint32_t rng = seed;
        for (unsigned j = 1; j <= e.draws; j++) {
            ki_cpu_ai_random_advance(&rng, (10140 + 301 * j - 100) / 2);
        }
        assert(e.rng_state == rng);
        if (!ok) {
            assert(!ki_arcade_ai_step_clocked(&e, &g, bank, &in, NULL, NULL, &time));
            assert(e.rng_state == rng);
        }
    }
}

static void arcade_ready_flat(const uint8_t *bank, FILE *trace) {
    static const struct {
        unsigned stage, opponent;
        int center;
    } cases[] = {{KI1_STAGE_TIGER_SHRINE, KI_CHARACTER_JAGO, 96},
                 {KI1_STAGE_ALTAR, KI_CHARACTER_RIPTOR, 160},
                 {KI1_STAGE_LAVA_BRIDGE, KI_CHARACTER_EYEDOL, 336},
                 {KI1_STAGE_INDUSTRIAL_WAREHOUSE, KI_CHARACTER_FULGORE, 448}};

    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        KiGame g;
        reset_arcade(&g, KI_CHARACTER_COMBO, cases[i].opponent, cases[i].stage);
        KiArcadeAi e;
        ki_arcade_ai_new_seeded_run(&e, 1747089122u, trace);
        KiArcadeAiBout bout = {KI_CHARACTER_COMBO, cases[i].opponent, cases[i].stage, {13, 0, 0}};
        Hud74Input row = {.be = hud74_be, .game = &g, .fail = 32};
        assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &row));
        KiTickInput in = {0};
        assert(ki_arcade_ai_step_inactive(&e, &g, bank, &in, NULL, NULL));
        const KiSimulation *s = &g.simulation;
        assert(s->fighters[0].x_q8 == s->camera_x_q8 - 96 * 256);
        assert(s->fighters[1].x_q8 == s->camera_x_q8 + 96 * 256);
        assert(s->target_x_q8 == s->camera_x_q8 && s->target_x_q8 == cases[i].center * 256);
        assert(!ki_cpu_ai_native_flat_setup(&g));
    }
}

static void arcade_ready_bats(const uint8_t *bank, FILE *trace) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        unsigned human = slot ? KI_CHARACTER_EYEDOL : KI_CHARACTER_SABREWULF;
        unsigned cpu = slot ? KI_CHARACTER_SABREWULF : KI_CHARACTER_EYEDOL;
        KiGame g;
        reset_arcade(&g, human, cpu, KI1_STAGE_BOXING_GYM);
        assert(g.combat.commands[slot].orbit_count == 3);
        KiArcadeAi e;
        ki_arcade_ai_new_seeded_run(&e, 1747089122u, trace);
        KiArcadeAiBout bout = {human, cpu, KI1_STAGE_BOXING_GYM, {50, 0, 0}};
        Hud74Input row = {.be = hud74_be, .game = &g, .fail = 32};
        assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &row));
        assert(g.combat.commands[slot].orbit_count == 0);
        for (unsigned i = 2; i < 5; ++i) {
            assert(g.effects.actors[i].type == 0);
        }
        for (unsigned tick = 0; tick <= 64; ++tick) {
            KiTickInput in = {.tick = tick};
            assert(ki_arcade_ai_step_quiet(&e, &g, bank, &in, NULL, NULL));
            unsigned expected = 1 + tick / 32;
            unsigned bats = 0;
            for (unsigned i = 2; i < 32; ++i) {
                const KiEffect *effect = &g.effects.actors[i];
                bats += effect->type == 18 && effect->kind == 20 && effect->owner == slot;
            }
            assert(bats == expected && g.combat.commands[slot].orbit_count == expected);
        }
        if (slot == 0) {
            for (unsigned tick = g.simulation.tick; tick < KI_SESSION_EYEDOL_CPU_START; ++tick) {
                KiTickInput in = {.tick = tick};
                assert(ki_arcade_ai_step_quiet(&e, &g, bank, &in, NULL, NULL));
            }
            int32_t before = g.simulation.fighters[1].x_q8;
            unsigned cursor = g.combat.input.cursor;
            KiTickInput in = {.tick = g.simulation.tick};
            assert(ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
            assert((word(e.published + 4) & 0xffffu) == 0x100u &&
                   g.combat.input.samples[1][cursor] == word(e.published + 4) &&
                   g.simulation.fighters[1].x_q8 == before);
            in.tick = g.simulation.tick;
            assert(ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
            assert(g.simulation.fighters[1].x_q8 < before);
        }
    }
    fprintf(stderr, "ARCADE_READY_BATS_PASS both_slots ticks_0_32_64 opening_walk\n");
}

static void opponent_jitter_store(void) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        KiGame g;
        reset_arcade(&g, slot ? KI_CHARACTER_COMBO : KI_CHARACTER_FULGORE,
                     slot ? KI_CHARACTER_FULGORE : KI_CHARACTER_COMBO, KI1_STAGE_BOXING_GYM);
        /* Fulgore 98 reaches the opponent store immediately before an
         * attack and a timed pose. Isolate that prefix on both sides. */
        KiCombatState *state = &g.combat.players[slot];
        state->active = 1;
        state->script = action_defs[KI_CHARACTER_FULGORE][98].script + 0x9a;
        state->timer_q8 = 0;
        assert(script_byte(slot, state->script + 1) == 43);
        assert(script_byte(slot, state->script + 2) == 0xf8);
        unsigned duration = script_byte(slot, state->script + 3);
        assert(duration > 2);
        g.simulation.fighters[slot].jitter_ticks = 7;
        KiFighter *target = &g.simulation.fighters[1 - slot];
        target->jitter_ticks = 1;
        KiInput input = {0};
        KiCombatHooks hooks = {0};
        KiCombatVmResult result;
        advance_fighter_script_run(&g.combat, &hooks, &g.simulation, slot, &input, false, NULL,
                                   &result);
        assert(result.status == KI_COMBAT_VM_RETURNED && state->frame);
        assert(g.simulation.fighters[slot].jitter_ticks == 7);
        assert(target->jitter_ticks == duration);
        KiSimulation baseline = g.simulation;
        baseline.fighters[1 - slot].jitter_ticks = 0;
        for (unsigned i = 1; i <= 2; ++i) {
            ki_simulation_camera_tick(&baseline);
            ki_simulation_camera_tick(&g.simulation);
            assert(target->jitter_ticks == duration - i);
            int delta = (duration - i) & 2 ? 2 : -2;
            assert(target->screen_x_q16 ==
                   baseline.fighters[1 - slot].screen_x_q16 + delta * 65536);
        }
    }
}

/* Spinal's retained request can select a descriptor normally used
 * for Riptor's air flame. 06D30 changes byte 11 of the fighter. */
static void copied_riptor_velocity(void) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned positive = 0; positive < 2; ++positive) {
            KiGame g;
            reset_arcade(&g, slot ? KI_CHARACTER_COMBO : KI_CHARACTER_RIPTOR,
                         slot ? KI_CHARACTER_RIPTOR : KI_CHARACTER_COMBO, KI1_STAGE_BOXING_GYM);
            KiCombatState *state = &g.combat.players[slot];
            g.combat.commands[slot].morph_character = ki_character_original(KI_CHARACTER_SPINAL);
            state->active = 1;
            state->script = action_defs[KI_CHARACTER_RIPTOR][69].script;
            state->timer_q8 = 0;
            KiFighter *f = &g.simulation.fighters[slot];
            f->velocity_y_q8 = positive ? 0x123456 : -1536;
            g.simulation.fighters[1 - slot].velocity_y_q8 = 713;
            KiCombatHooks hooks = {0};
            advance_fighter_script_run(&g.combat, &hooks, &g.simulation, slot, &(KiInput){0}, false,
                                       NULL, NULL);
            assert(!state->error && state->frame);
            assert(f->velocity_y_q8 == (positive ? 0x12fb56 : -1280));
            assert(g.simulation.fighters[1 - slot].velocity_y_q8 == 713);
        }
    }
}

static void copied_sprite_scale(void) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned i = 0; i < 3; ++i) {
            unsigned character = i ? KI_CHARACTER_RIPTOR : KI_CHARACTER_THUNDER;
            unsigned action = i == 0 ? 43 : i == 1 ? 59 : 89;
            KiGame g;
            reset_arcade(&g, slot ? KI_CHARACTER_COMBO : character,
                         slot ? character : KI_CHARACTER_COMBO, KI1_STAGE_BOXING_GYM);
            KiCombatState *state = &g.combat.players[slot];
            g.combat.commands[slot].morph_character = ki_character_original(KI_CHARACTER_SPINAL);
            state->active = 1;
            state->script = action_defs[character][action].script;
            state->timer_q8 = 0;
            KiFighter *f = &g.simulation.fighters[slot];
            f->sprite_scale_x = 0x1234;
            f->sprite_scale_y = 0x1056;
            g.simulation.fighters[1 - slot].sprite_scale_x = 713;
            KiCombatHooks hooks = {0};
            advance_fighter_script_run(&g.combat, &hooks, &g.simulation, slot, &(KiInput){0}, false,
                                       NULL, NULL);
            assert(!state->error && state->frame);
            assert(f->sprite_scale_x == (i == 0 ? 0x1434 : i == 1 ? 0x1834 : 0x1234));
            assert(f->sprite_scale_y == (i == 0 ? 0x1956 : i == 1 ? 0x1056 : 0x1856));
            assert(g.simulation.fighters[1 - slot].sprite_scale_x == 713);
        }
    }
}

static bool single_store_byte(void *u, uint32_t address, uint8_t *value) {
    unsigned index = address - 0x880a1000u;
    if (index >= 4) {
        return false;
    }
    *value = ((const uint8_t *)u)[index];
    return true;
}

static void interrupted_indexed_stores(void) {
    for (unsigned slot = 0; slot < 2; slot++) {
        uint8_t stores[][4] = {{0, 1, 0x14, 7},  {0, 18, 0x3c, 5}, {0, 18, 0x86, 1},
                               {0, 18, 0x87, 0}, {0, 1, 0x86, 4},  {0, 1, 0x3c, 3}};
        for (unsigned i = 0; i < sizeof stores / sizeof stores[0]; i++) {
            KiGame g;
            reset_arcade(&g, KI_CHARACTER_COMBO, KI_CHARACTER_JAGO, KI1_STAGE_BOXING_GYM);
            KiCombatState *state = &g.combat.players[slot];
            state->active = 1;
            state->frame = 2;
            state->script = 0x880a1000u;
            KiFighter *f = &g.simulation.fighters[slot];
            f->gravity = -256;
            f->impact_decay_q8 = 0x3456;
            KiCombatVmReadContext reader = {single_store_byte, stores[i]};
            KiCombatVmResult result;
            advance_fighter_script_run(&g.combat, &(KiCombatHooks){0}, &g.simulation, slot,
                                       &(KiInput){0}, true, &reader, &result);
            assert(result.status == KI_COMBAT_VM_STOPPED && result.read_address == 0x880a1004u);
            assert(state->frame == (i == 0 ? 7u : 2u));
            assert(f->gravity == (i == 1 ? -251 : i == 5 ? 3 : -256));
            assert(f->impact_decay_q8 == (i == 2 ? 0x3401 : i == 3 ? 0x56 : i == 4 ? 4 : 0x3456));
        }
    }
}

static void palette_halfword_neighbors(void) {
    for (unsigned slot = 0; slot < 2; slot++) {
        for (unsigned reaction = 0; reaction < 3; reaction++) {
            KiGame g;
            /* Jago reaction 42 uses SB at both offsets. */
            unsigned ch = reaction == 1 ? KI_CHARACTER_SABREWULF : KI_CHARACTER_JAGO;
            reset_arcade(&g, slot ? KI_CHARACTER_COMBO : ch, slot ? ch : KI_CHARACTER_COMBO,
                         KI1_STAGE_BOXING_GYM);
            KiCombatState *state = &g.combat.players[slot];
            state->active = 1;
            state->script = reaction ? word(reaction_defs[ch][42]) : action_defs[ch][111].script;
            state->timer_q8 = 0;
            KiActorCommands *owner = &g.combat.commands[slot];
            owner->body_palette = 13;
            owner->hits = 7;
            g.combat.vitals[slot].second_bar = 1;
            g.combat.commands[1 - slot].hits = 9;
            g.combat.vitals[1 - slot].second_bar = 1;
            KiInput input = {0};
            KiCombatHooks hooks = {0};
            KiCombatVmResult result;
            advance_fighter_script_run(&g.combat, &hooks, &g.simulation, slot, &input, false, NULL,
                                       &result);
            assert(result.status == KI_COMBAT_VM_RETURNED && state->frame);
            assert(owner->hits == (reaction == 1 ? 0u : 7u));
            assert(g.combat.vitals[slot].second_bar == (reaction != 0));
            assert(owner->body_palette == (reaction ? 37u : 13u));
            assert(g.combat.commands[1 - slot].hits == 9 &&
                   g.combat.vitals[1 - slot].second_bar == 1);
        }
    }
}

static void bat_contact_priority(void *context, int orient, int facing, bool allowed, bool box,
                                 const KiActorCommands *attacker, const KiActorCommands *victim,
                                 const int16_t a[8], const int16_t b[16]) {
    (void)orient;
    (void)facing;
    (void)allowed;
    (void)box;
    (void)victim;
    (void)a;
    (void)b;
    *(unsigned *)context = attacker->priority;
}

static void bat_priority_alias(void) {
    static KiGame g;
    const int targets[] = {0x11bcb, -1, 0x1ffff, 0xffff};
    for (unsigned i = 0; i < 4; i++) {
        reset_arcade(&g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_CASTLE_INTERIOR);
        KiFighter *victim = &g.simulation.fighters[0];
        KiEffect *bat = &g.effects.actors[6];
        *bat = (KiEffect){.owner = 1,
                          .type = 18,
                          .kind = i == 3 ? 21 : 22,
                          .character = KI_CHARACTER_SABREWULF,
                          .attack_class = 8,
                          .facing = -1,
                          .saved_x = targets[i],
                          .x = victim->x_q8 + 0x8000,
                          .z = 68608 + victim->depth_q8};
        g.combat.attacks[0] = (KiAttack){.owner = 6, .credit = 1, .life = 240};
        unsigned priority = 256;
        KiCombatWorkHooks work = {.context = &priority, .polygons = bat_contact_priority};
        KiCombatRawActorHooks raw = {.combat_work = &work};
        KiCombatHooks hooks = {.effects = &g.effects, .raw_actors = &raw};
        ki_combat_tick_state(&g.combat, &hooks, &g.simulation, NULL);
        assert(priority == (uint8_t)((uint32_t)targets[i] >> 16));
    }
}

static void bat_selection_counter(void) {
    static KiGame g;
    for (unsigned player = 0; player < 2; ++player) {
        for (unsigned timer = 0; timer < 256; ++timer) {
            KiEffect *bat = &g.effects.actors[2];
            *bat = (KiEffect){.owner = player,
                              .type = 18,
                              .kind = 21,
                              .character = KI_CHARACTER_SABREWULF,
                              .timer = 512,
                              .select_ticks = timer};
            g.combat.attacks[0] = (KiAttack){.owner = 2, .life = 10};
            g.combat.attacks[1] = (KiAttack){.owner = 3, .life = 10};
            ki_combat_projectile_tick(&g.combat, NULL, &g.effects, &g.simulation, 2);
            assert(bat->select_ticks == (uint8_t)(timer - 1));
            assert(bat->kind == (timer <= 1 ? 20 : 21));
            assert(bat->timer == (timer <= 1 ? 0 : 256));
            assert(bat->pc == (timer <= 1 ? 0x8806d53cu : 0));
            assert(g.combat.attacks[0].life == (timer <= 1 ? 0 : 10));
            assert(g.combat.attacks[1].life == 10);
        }
    }
}

static bool half_velocity_opcode(void *context, uint32_t address, uint8_t *out) {
    (void)context;
    if (address >= 0x88040002) {
        return false;
    }
    assert(address >= 0x88040000);
    *out = address == 0x88040000 ? 0 : 15;
    return true;
}

static void scripted_half_velocity(void) {
    static KiGame g;
    KiCombatVmReadContext reader = {half_velocity_opcode, NULL};
    KiCombatHooks hooks = {0};
    KiInput input = {0};
    for (unsigned p = 0; p < 2; ++p) {
        KiFighter *f = &g.simulation.fighters[p];
        for (int facing = -1; facing <= 1; facing += 2) {
            for (int speed = -32768; speed <= 32767; ++speed) {
                *f = (KiFighter){.facing = facing, .velocity_x_q8 = speed * facing};
                g.combat.players[p] = (KiCombatState){.active = 1, .script = 0x88040000};
                KiCombatVmResult result;
                advance_fighter_script_run(&g.combat, &hooks, &g.simulation, p, &input, true,
                                           &reader, &result);
                assert(result.status == KI_COMBAT_VM_STOPPED && result.read_address == 0x88040002);
                int expected = speed / 2 - (speed % 2 < 0);
                assert(f->velocity_x_q8 == expected * facing);
                assert(ki_cpu_ai_actor_velocity(f) == (uint16_t)expected);
            }
        }
    }
}

/* 0A020 reads the facing-relative signed halfword, even on the left. */
static void castle_reaction_height(void) {
    KiGame g;
    for (unsigned p = 0; p < 2; ++p) {
        for (int height = 0; height <= 1; ++height) {
            reset_arcade(&g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_CASTLE_INTERIOR);
            KiFighter *f = &g.simulation.fighters[p];
            KiCombatState *state = &g.combat.players[p];
            f->x_q8 = -128 * 256;
            int32_t ground = ki_simulation_ground(&g.simulation, p);
            assert(ground > f->ground_q8);
            f->elevation_q8 = ground + height;
            f->shadow_height_q8 = height;
            f->airborne = !height;
            *state = (KiCombatState){.active = 1, .reaction = 1, .flags = 0x14};
            finish_action(&g.combat, NULL, &g.simulation, f, state, p, false);
            assert(!state->active && f->airborne == (height != 0));
            assert(f->animation == KI_ANIM_IDLE && f->motion_controls);
        }
    }
}

static void airborne_hit_velocity(void) {
    static KiGame g;
    const uint8_t row[32] = {[21] = 20};
    for (unsigned p = 0; p < 2; ++p) {
        KiFighter *a = &g.simulation.fighters[p], *v = &g.simulation.fighters[1 - p];
        KiHit h = {.runtime = &g.combat,
                   .simulation = &g.simulation,
                   .attacker = p,
                   .victim = 1 - p,
                   .attacker_fighter = a,
                   .victim_fighter = v,
                   .response = row,
                   .high = true};
        g.combat.players[p].flags = 4;
        for (int facing = -1; facing <= 1; facing += 2) {
            for (int speed = -32768; speed <= 32767; ++speed) {
                *a = (KiFighter){.facing = facing, .elevation_q8 = 256,
                                 .shadow_height_q8 = 256, .velocity_x_q8 = speed * facing};
                *v = (KiFighter){0};
                hit_impact_motion(&h, 0, 0);
                int expected = speed < 0 ? speed : speed / 4;
                assert(a->velocity_x_q8 == expected * facing);
                assert(ki_cpu_ai_actor_velocity(a) == (uint16_t)expected);
                assert(v->impact_speed_q8 == (speed < 0 ? 768 : speed ? 576 + speed / 2 : 960));
            }
        }
    }
}

static void bat_selection_expiry(void) {
    KiGame g;
    reset_arcade(&g, KI_CHARACTER_SABREWULF, KI_CHARACTER_EYEDOL, KI1_STAGE_BOXING_GYM);
    KiEffect *bat = &g.effects.actors[2];
    assert(bat->type == 18 && bat->kind == 20);
    bat->kind = 21;
    bat->select_ticks = 2;
    bat->pc = 0x8806d49e;
    bat->timer = 0;
    g.combat.attacks[0].owner = g.combat.attacks[1].owner = 2;
    g.combat.attacks[2].owner = 3;
    g.combat.attacks[0].life = g.combat.attacks[1].life = g.combat.attacks[2].life = 10;
    ki_combat_projectile_tick(&g.combat, NULL, &g.effects, &g.simulation, 2);
    assert(bat->kind == 21 && g.combat.attacks[0].life && g.combat.attacks[1].life);
    ki_combat_projectile_tick(&g.combat, NULL, &g.effects, &g.simulation, 2);
    assert(bat->kind == 20 && !g.combat.attacks[0].life && !g.combat.attacks[1].life &&
           g.combat.attacks[2].life);
    KiFighter *owner = &g.simulation.fighters[bat->owner];
    owner->airborne = true;
    for (unsigned i = 0; i < 3; ++i) {
        g.combat.players[bat->owner].flags = i ? 0x10 : 6;
        owner->elevation_q8 = i == 1 ? 0x1fff : 0x2000;
        bat->y = bat->orbit_height + 256;
        bat->vy = 0;
        ki_combat_projectile_tick(&g.combat, NULL, &g.effects, &g.simulation, 2);
        assert(bat->vy == (i == 2 ? 96 : -96));
    }
    fprintf(stderr, "BAT_SELECTION_EXPIRY_PASS attack_slots_cleared_on_return_to_orbit\n");
}

static void arcade_continuation(KiArcadeAi *e, KiGame *g, const uint8_t *bank, FILE *trace) {
    size_t size = ki_arcade_ai_save(e, g, NULL, 0);
    uint8_t *saved = malloc(size), *actual = malloc(size);
    assert(size && saved && actual);
    assert(!ki_arcade_ai_save(e, g, saved, size - 1));
    assert(ki_arcade_ai_save(e, g, saved, size) == size);
    KiGame restored;
    KiArcadeAi resumed;
    Hud74Input row = {.be = hud74_be, .game = &restored, .fail = 32};
    assert(ki_arcade_ai_load(&resumed, &restored, saved, size, hud74_read, &row, trace));
    assert(!ki_arcade_ai_load(&resumed, &restored, saved, size - 1, hud74_read, &row, trace));
    assert(!ki_arcade_ai_load(&resumed, &restored, saved, size, NULL, NULL, trace));
    assert(!memcmp(saved, "KAI2", 4) && resumed.frame_clock == e->frame_clock);
    const size_t offsets[] = {8, 50, size - 1};
    for (unsigned j = 0; j < sizeof offsets / sizeof *offsets; ++j) {
        size_t i = offsets[j];
        saved[i] ^= 1;
        assert(!ki_arcade_ai_load(&resumed, &restored, saved, size, hud74_read, &row, trace));
        saved[i] ^= 1;
    }
    assert(ki_arcade_ai_save(&resumed, &restored, actual, size) == size &&
           !memcmp(saved, actual, size));
    KiArcadeAiFrame phase = {.frame = (1ull << 35) + 71,
                             .epoch = (1ull << 33),
                             .timer = {1ull << 35, (1ull << 35) + 31, 59},
                             .flip = 1};
    size_t bytes = ki_arcade_ai_save_clocked(e, g, &phase, NULL, 0);
    assert(bytes > size);
    uint8_t *image = malloc(bytes);
    assert(image && !ki_arcade_ai_save_clocked(e, g, &phase, image, bytes - 1));
    assert(ki_arcade_ai_save_clocked(e, g, &phase, image, bytes) == bytes);
    KiArcadeAiFrame loaded = {0};
    assert(!ki_arcade_ai_load_clocked(&resumed, &restored, &loaded, saved, size, hud74_read, &row,
                                      trace));
    image[32] ^= 1;
    assert(!ki_arcade_ai_load_clocked(&resumed, &restored, &loaded, image, bytes, hud74_read, &row,
                                      trace));
    assert(!loaded.frame && ki_arcade_ai_save(&resumed, &restored, actual, size) == size &&
           !memcmp(saved, actual, size));
    image[32] ^= 1;
    assert(ki_arcade_ai_load_clocked(&resumed, &restored, &loaded, image, bytes, hud74_read, &row,
                                     trace));
    assert(loaded.frame == phase.frame && loaded.epoch == phase.epoch && loaded.flip == phase.flip);
    assert(loaded.timer.earliest == phase.timer.earliest &&
           loaded.timer.latest == phase.timer.latest && loaded.timer.tick == phase.timer.tick);
    assert(!memcmp(image, "KAC1", 4));
    if (!e->attract_profile) {
        KiArcadeAi pending = *e;
        for (unsigned winner = 1; winner <= 2; ++winner) {
            pending.previous_result = winner;
            assert(ki_arcade_ai_save(&pending, g, actual, size) == size &&
                   !memcmp(actual, "KAI3", 4));
            actual[3] = '2';
            assert(!ki_arcade_ai_load(&resumed, &restored, actual, size, hud74_read, &row, trace));
            assert(ki_arcade_ai_save_clocked(&pending, g, &phase, image, bytes) == bytes);
            assert(ki_arcade_ai_load_clocked(&resumed, &restored, &loaded, image, bytes, hud74_read,
                                             &row, trace));
            assert(resumed.previous_result == winner &&
                   resumed.arcade_human_on_right == e->arcade_human_on_right);
        }
        pending.previous_result = 3;
        assert(!ki_arcade_ai_save_clocked(&pending, g, &phase, image, bytes));
    }
    free(image);
    phase.projection.clip[0] = 2;
    phase.projection.clip[31 + KI_PARTICLES] = 7;
    size_t extended = ki_arcade_ai_save_clocked(e, g, &phase, NULL, 0);
    assert(extended == bytes + sizeof phase.projection);
    image = malloc(extended);
    assert(image && !ki_arcade_ai_save_clocked(e, g, &phase, image, bytes));
    assert(ki_arcade_ai_save_clocked(e, g, &phase, image, extended) == extended);
    assert(!memcmp(image, "KAC2", 4));
    image[42] ^= 1;
    assert(!ki_arcade_ai_load_clocked(&resumed, &restored, &loaded, image, extended, hud74_read,
                                      &row, trace));
    assert(!loaded.projection.clip[0]);
    image[42] ^= 1;
    assert(ki_arcade_ai_load_clocked(&resumed, &restored, &loaded, image, extended, hud74_read,
                                     &row, trace));
    assert(!memcmp(&loaded.projection, &phase.projection, sizeof phase.projection));
    free(image);
    phase.timer.latest = phase.frame + 1;
    assert(!ki_arcade_ai_save_clocked(e, g, &phase, NULL, 0));
    unsigned draws = e->draws;
    for (unsigned tick = 0; tick < 180; ++tick) {
        KiTickInput in = {.tick = g->simulation.tick};
        if (!e->attract_profile && tick % 40 == 20) {
            in.held[e->arcade_human_on_right] = in.pressed[e->arcade_human_on_right] = 64;
        }
        assert(ki_arcade_ai_step(e, g, bank, &in, NULL, NULL));
        assert(ki_arcade_ai_step(&resumed, &restored, bank, &in, NULL, NULL));
        assert(e->called_slots == g->combat.cpu_mask && resumed.called_slots == e->called_slots);
        for (unsigned slot = 0; slot < 2; ++slot) {
            if (e->called_slots & (1u << slot)) {
                const KiCpuAiEngineResult *a = &e->slot_decision[slot];
                const KiCpuAiEngineResult *b = &resumed.slot_decision[slot];
                assert(a->event == b->event && a->stage == b->stage &&
                       a->stage_status == b->stage_status &&
                       a->source_address == b->source_address && a->local_pc == b->local_pc &&
                       a->read_address == b->read_address &&
                       e->slot_queued_BF[slot] == resumed.slot_queued_BF[slot]);
            }
        }
        assert(ki_arcade_ai_save(e, g, saved, size) == size &&
               ki_arcade_ai_save(&resumed, &restored, actual, size) == size &&
               !memcmp(saved, actual, size));
    }
    assert(row.calls == 180 * 32 && e->draws > draws);
    free(saved);
    free(actual);
}

static uint32_t trail_random(void *context) {
    unsigned *draws = context;
    ++*draws;
    return 0x10;
}

static void shake_clock(const uint8_t *bank) {
    for (unsigned phase = 0; phase < 4; ++phase) {
        KiGame g;
        assert(ki_game_reset_players(&g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 2));
        ki_simulation_shake(&g.simulation, 4);
        KiCombatRawActorHooks actors = {.stamp_actions = true};
        for (unsigned t = 0; t < 5; ++t) {
            actors.frame_clock = (uint16_t)(phase + t);
            assert(ki_game_step_raw_actors(&g, bank, t, (uint8_t[14]){0}, NULL, NULL, NULL, NULL,
                                           NULL, NULL, &actors));
            unsigned first = (4 - phase) & 3;
            assert(g.simulation.stage_shake == (t <= first ? 6 : -6));
            assert(g.simulation.shake_index == (phase + t) / 4 + !phase);
        }
    }
}

static void emitter_draws(const uint8_t *bank) {
    KiGame g;
    reset_arcade(&g, KI_CHARACTER_SPINAL, KI_CHARACTER_COMBO, KI1_STAGE_BOXING_GYM);
    unsigned draws = 0;
    uint32_t seed = g.effects.rng, clock = g.effects.random_clock;
    g.effects.actors[2] = (KiEffect){.type = 16, .victim = 0};
    g.effects.actors[7] = (KiEffect){.type = 16, .victim = 0};
    ki_effects_tick_actors_random(&g.effects, bank, &g.simulation, NULL, NULL, NULL, NULL, 0,
                                  trail_random, &draws);
    assert(draws == 6 && !g.effects.actors[2].type && !g.effects.actors[7].type);
    assert(g.effects.rng == seed && g.effects.random_clock == clock);
}

static void contact_sound_after_draw(void *ctx, const KiSoundEvent *event) {
    unsigned *step = ctx;
    assert((*step == 1 && event->source == 0x8800a674) ||
           (*step == 2 && event->source == 0x8800a69c));
    ++*step;
}

static void contact_draw(void) {
    KiGame g;
    reset_arcade(&g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_CASTLE_INTERIOR);
    unsigned step = 0;
    KiCombatRawActorHooks actor = {.actor_random = trail_random, .actor_random_context = &step};
    KiCombatHooks hooks = {
        .raw_actors = &actor, .sound = contact_sound_after_draw, .sound_context = &step};
    uint8_t row[32] = {[8] = 1, [18] = 2};
    KiHit hit = {.runtime = &g.combat,
                 .simulation = &g.simulation,
                 .hooks = &hooks,
                 .visual = row,
                 .response = row,
                 .attacker = 1,
                 .victim = 0,
                 .attacker_fighter = &g.simulation.fighters[1],
                 .victim_fighter = &g.simulation.fighters[0],
                 .reaction = 255};
    hit.victim_fighter->velocity_y_q8 = 0xf00;
    hit_present(&hit);
    hit_sounds(&hit);
    assert(step == 3);
    hooks.sound = NULL;
    hit.victim_fighter->velocity_y_q8 = -1536;
    hit_present(&hit);
    hit_sounds(&hit);
    assert(step == 4);
    hit.projectile = &(KiEffect){.type = 18};
    hit_present(&hit);
    hit_sounds(&hit);
    assert(step == 4);
    hit.projectile = NULL;
    hit.victim_fighter->velocity_y_q8 = 0xf01;
    hit_present(&hit);
    hit_sounds(&hit);
    assert(step == 4);
    row[6] = 22;
    g.combat.breaker_force = g.combat.breaker_notice = 1;
    hit.victim_fighter->velocity_y_q8 = -1536;
    hit_present(&hit);
    hit_victim_state(&hit);
    hit_impact_motion(&hit, 0, -1536);
    assert(g.combat.breaker_force && g.combat.breaker_notice);
    hit_sounds(&hit);
    assert(!g.combat.breaker_force && !g.combat.breaker_notice);
    assert(hit.victim_fighter->velocity_y_q8 == 5632 && step == 4);
}

static uint32_t fixed_damage_count(void *context, unsigned victim, unsigned range) {
    assert(!context && victim < 2 && !range);
    return 0;
}

static uint32_t shield_damage_count(void *context, unsigned victim, unsigned range) {
    assert(context && victim < 2 && !range);
    ++((unsigned *)context)[victim];
    return 0;
}

/* 095CC can force the guard response. A full shield with F5 set bypasses
 * that test, but 09834 still skips the late damage and reaction work. */
static void protected_contacts(void) {
    for (unsigned victim = 0; victim < 2; ++victim) {
        unsigned attacker = 1 - victim;
        static KiGame initial, g;
        reset_arcade(&initial, KI_CHARACTER_SPINAL, KI_CHARACTER_SPINAL, KI1_STAGE_BOXING_GYM);
        for (unsigned ticks = 0; ticks < 256; ++ticks) {
            for (unsigned path = 0; path < 4; ++path) {
                g = initial;
                KiCombatRuntime *r = &g.combat;
                KiActorCommands *c = &r->commands[victim];
                KiVitalState *v = &r->vitals[victim];
                r->reaction_ticks[victim] = ticks;
                r->players[victim].flags = 8;
                r->guards[victim].active = true;
                r->players[attacker].flags = 0xc4;
                r->commands[attacker].hit_action = 9;
                c->absorb_enabled = path != 0;
                c->charge_count = path >= 2 ? 5 : 4;
                c->absorb_overflow = path == 3;
                c->stun = 103;
                c->finish = 1;
                c->render_flags = 7;
                c->glow_phase = 37;
                v->danger_ticks = 370;
                v->life_q8 = 0x6500;
                uint8_t row[32] = {[0] = 5, [1] = 8, [12] = 10, [19] = 0x81, [30] = 4};
                uint8_t guard[32] = {0};
                unsigned samples[2] = {0};
                KiCpuAiDifficultyState level = {.effective_level = 13};
                KiCombatRawActorHooks actor = {.damage_difficulty = &level,
                                               .damage_count = shield_damage_count,
                                               .damage_context = samples};
                KiCombatHooks hooks = {.raw_actors = &actor};
                KiHit h = {.runtime = r,
                           .hooks = &hooks,
                           .simulation = &g.simulation,
                           .attacker = attacker,
                           .victim = victim,
                           .response = row,
                           .visual = row,
                           .attacker_fighter = &g.simulation.fighters[attacker],
                           .victim_fighter = &g.simulation.fighters[victim]};
                h.attacker_fighter->velocity_y_q8 = 128;
                hit_absorb(&h);
                hit_guard(&h, guard);
                assert(h.blocked == (path != 3) && h.absorbed == (path == 1 || path == 2));
                assert(h.response == (path == 3 ? row : guard));
                assert(c->charge_count == (path ? 5 : 4));
                assert(r->commands[attacker].hit_action == (path == 3 ? 9 : 0));
                uint32_t sample = hit_sample(&h);
                hit_count(&h);
                hit_select_reaction(&h);
                unsigned prior;
                unsigned damage = hit_damage(&h, &prior, sample);
                assert(samples[victim] == 1 && !samples[attacker]);
                assert(prior == 0x6500 && v->quarter_threshold == 0x3500 && h.hit_count == 1);
                if (ticks || h.absorbed) {
                    hit_knockdown(&h, damage, prior);
                    hit_victim_state(&h);
                    assert(!damage && v->life_q8 == prior && h.reaction == 255);
                    assert(c->stun == 103 && c->finish && v->danger_ticks == 370);
                    assert(c->render_flags == 7 && c->glow_phase == 37);
                    assert(c->absorb_overflow == (path == 3 ? 255 : 0));
                } else {
                    assert(damage && !c->finish && v->danger_ticks == (path == 3 ? 10 : 0));
                }
            }
        }
    }
}

static void knockdown_glow(void) {
    for (unsigned victim = 0; victim < 2; ++victim) {
        for (unsigned stun = 100; stun <= 101; ++stun) {
            for (unsigned launch = 2; launch <= 3; ++launch) {
                KiGame g;
                reset_arcade(&g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_BOXING_GYM);
                uint8_t response[32] = {[6] = launch};
                KiHit hit = {.runtime = &g.combat,
                             .simulation = &g.simulation,
                             .character = g.simulation.fighters[1 - victim].character,
                             .attacker = 1 - victim,
                             .victim = victim,
                             .victim_fighter = &g.simulation.fighters[victim],
                             .response = response};
                KiActorCommands *commands = &g.combat.commands[victim];
                commands->stun = stun;
                commands->glow_phase = 0xd5;
                hit_knockdown(&hit, 0, 0x7800);
                hit_victim_state(&hit);
                assert(commands->glow_phase == (stun == 101 && launch == 2 ? 0xc0 : 0));
            }
        }
    }
}

static void arcade_special_damage(void) {
    for (unsigned victim = 0; victim < 2; ++victim) {
        KiGame g;
        reset_arcade(&g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_BOXING_GYM);
        unsigned attacker = 1 - victim;
        g.combat.cpu_mask = 1u << attacker;
        KiCpuAiDifficultyState level = {.effective_level = 50};
        KiCombatRawActorHooks actor = {.damage_difficulty = &level,
                                       .damage_count = fixed_damage_count};
        KiCombatHooks hooks = {.raw_actors = &actor};
        uint8_t response[32] = {[1] = 8};
        KiHit hit = {.runtime = &g.combat,
                     .hooks = &hooks,
                     .attacker = attacker,
                     .victim = victim,
                     .victim_fighter = &g.simulation.fighters[victim],
                     .response = response};
        KiVitalState *v = &g.combat.vitals[victim];
        /* A shield hit still samples Count and refreshes the first-hit
         * threshold before it skips damage. A follow-up preserves it. */
        unsigned samples[2] = {0};
        actor.damage_count = shield_damage_count;
        actor.damage_context = samples;
        hit.absorb_response = true;
        for (unsigned chain = 1; chain <= 2; ++chain) {
            hit.hit_count = chain;
            v->life_q8 = chain == 1 ? 0x6500 : 0x6100;
            unsigned prior;
            assert(hit_damage(&hit, &prior, hit_sample(&hit)) == 0 && prior == v->life_q8);
            assert(samples[victim] == chain && !samples[attacker]);
            assert(v->quarter_threshold == 0x3500);
        }
        hit.absorb_response = false;
        actor.damage_count = fixed_damage_count;
        actor.damage_context = NULL;
        for (unsigned adjustment = 9; adjustment <= 11; ++adjustment) {
            level.adjustment = adjustment;
            level.special_actor = adjustment == 9 ? 0 : 0x8808bc00u + victim * 256;
            for (unsigned target = 0; target < 2; ++target) {
                if (target && level.special_actor) {
                    level.special_actor ^= 256;
                }
                bool special = adjustment >= 10 && !target;
                /* Include every possible retained byte, then zero. */
                for (unsigned n = 1; n <= 256; ++n) {
                    unsigned chain = (uint8_t)n;
                    hit.hit_count = chain;
                    v->life_q8 = g.combat.vitals[attacker].life_q8 = 0x7800;
                    unsigned prior;
                    unsigned damage = hit_damage(&hit, &prior, hit_sample(&hit));
                    assert(prior == 0x7800 && v->quarter_threshold == (special ? 0x2800 : 0x4800));
                    unsigned units = special ? (adjustment == 10 ? 12 : 15) : 10;
                    unsigned expected = units * combo_damage_scale[chain + (special ? 48 : 0)];
                    assert(damage == expected);
                    if (chain == 2) {
                        /* Between the two thresholds, only ordinary damage is quartered. */
                        v->life_q8 = g.combat.vitals[attacker].life_q8 = 0x3800;
                        assert(hit_damage(&hit, &prior, hit_sample(&hit)) ==
                               (special ? expected : expected >> 2));
                    }
                }
            }
        }
    }
}

static void arcade_landing_branch(void) {
    for (unsigned p = 0; p < 2; ++p) {
        KiGame g;
        reset_arcade(&g, p ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF,
                     p ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO, KI1_STAGE_CASTLE_INTERIOR);
        KiCombatRawActorHooks raw = {.stamp_actions = true};
        KiCombatHooks hooks = {.raw_actors = &raw};
        KiInput input[2] = {0};
        KiCombatActorContext ctx = {.runtime = &g.combat, .hooks = &hooks, .input = input};
        KiCombatState *state = &g.combat.players[p];
        KiGuardState *guard = &g.combat.guards[p];
        KiFighter *fighter = &g.simulation.fighters[p];
        ctx.prior_animation[p] = KI_ANIM_JUMP;
        fighter->animation = KI_ANIM_LANDING;
        fighter->shadow_height_q8 = 506;
        fighter->airborne = true;
        state->active = state->air = 1;
        state->flags = 6;
        state->group = 86;
        actor_landing_entry(&ctx, &g.simulation, p);
        assert(guard->block_script && guard->block_group == 86);
        uint32_t branch = guard->block_script;
        advance_fighter_script(&g.combat, &hooks, &g.simulation, p, &input[p]);
        assert(!state->active && guard->block_script == branch && guard->block_group == 86);

        ctx.prior_animation[p] = KI_ANIM_LANDING;
        fighter->animation = KI_ANIM_JUMP;
        actor_jump_entry(&ctx, &g.simulation, p);
        assert(!guard->block_script && guard->block_group == 86);
    }
}

static void crouch_order(void *context, unsigned actor, unsigned position) {
    assert(position == 1);
    ki_effects_order(context, actor, position);
}

static void arcade_crouch_order(void) {
    KiGame g;
    for (unsigned p = 0; p < 2; ++p) {
        reset_arcade(&g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_BOXING_GYM);
        KiCombatHooks hooks = {.context = &g.effects, .order = crouch_order};
        KiCombatActorContext actor = {.runtime = &g.combat, .hooks = &hooks};
        g.simulation.fighters[p].animation = KI_ANIM_CROUCH;
        ki_effects_order(&g.effects, 8, 1);
        actor_crouch_entry(&actor, &g.simulation, p);
        assert(g.effects.order[0] == p && g.effects.order[1] == 8);

        ki_effects_order(&g.effects, 8, 1);
        actor.prior_animation[p] = KI_ANIM_CROUCH;
        actor_crouch_entry(&actor, &g.simulation, p);
        assert(g.effects.order[0] == 8);
        actor.prior_animation[p] = KI_ANIM_IDLE;
        actor.guard_finished_crouch = 1u << p;
        actor_crouch_entry(&actor, &g.simulation, p);
        assert(g.effects.order[0] == 8);
    }
}

static void arcade_trail(const uint8_t *bank, FILE *trace) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        KiGame g;
        unsigned left = slot ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF;
        unsigned right = slot ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO;
        reset_arcade(&g, left, right, KI1_STAGE_BOXING_GYM);
        g.combat.cpu_mask = 1u << slot;
        KiArcadeAi e;
        ki_arcade_ai_new_run(&e, trace);
        KiArcadeAiBout bout = {
            KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_BOXING_GYM, {13, 0, 0}};
        Hud74Input row = {.be = hud74_be, .game = &g, .fail = 32};
        assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &row));
        unsigned draws = 0;
        KiCombatAiHintHooks ai = {
            .random = trail_random, .random_context = &draws, .trail_ticks = e.trail_ticks};
        KiCombatHooks hooks = {.ai_hints = &ai};
        apply_hit(&g.combat, &hooks, &g.simulation, slot, 1, NULL);
        assert(e.trail_ticks[slot] == 200 && !e.trail_ticks[1 - slot]);
        KiEffectsState pool;
        ki_effects_reset(&pool);
        hooks.effects = &pool;
        hooks.effect_bank = bank;
        KiCombatActorContext actor = {.hooks = &hooks, .runtime = &g.combat};
        g.combat.commands[slot].charge_count = 0;
        sabrewulf_trail(&actor, &g.simulation, slot, 4, g.combat.input.held[slot]);
        assert(!pool.actors[2].type);
        assert(draws == 1 && e.trail_ticks[slot] == 199);
        sabrewulf_trail(&actor, &g.simulation, slot, 0, g.combat.input.held[slot]);
        assert(draws == 3 && e.trail_ticks[slot] == 198);
        e.trail_ticks[slot] = 1;
        sabrewulf_trail(&actor, &g.simulation, slot, 0, g.combat.input.held[slot]);
        assert(draws == 4 && !e.trail_ticks[slot]);
        assert(pool.actors[2].type == 29 && pool.actors[2].script == 1 && !pool.actors[3].type);
        g.combat.commands[slot].charge_count = 1;
        sabrewulf_trail(&actor, &g.simulation, slot, 0, g.combat.input.held[slot]);
        assert(pool.actors[3].type == 29 && pool.actors[3].script == 15 && !pool.actors[4].type);
        ki_effects_tick(&pool, bank, &g.simulation);
        assert(pool.actors[2].group == 1 && pool.actors[2].frame == 7);
        assert(pool.actors[3].group == 62 && pool.actors[3].frame == 11);
        assert(pool.actors[3].y == 0x4200 - 432 && pool.actors[3].vy == -432);
        assert(pool.order[0] == 3 && pool.order[1] == 2);
        for (unsigned i = 0; i < 63; ++i) {
            ki_effects_tick(&pool, bank, &g.simulation);
        }
        assert(!pool.active && !pool.errors);
        g.combat.commands[slot].charge_count = 0;
        assert(draws == 6);
        e.trail_ticks[slot] = 200;
        arcade_continuation(&e, &g, bank, trace);
        assert(e.trail_ticks[slot] < 200 && e.draws >= 180);
    }
}

/* A hit posts +7AED after the actor phase. The next phase consumes it
 * and starts +7AEC at three. Keep the CPU timer and raw history running
 * for all three stopped actor passes, including cursor wrap. */
/* Isolate the 0964 post-actor transfer. A new request replaces the
 * current hold before decrement, even when the hold is longer. */
static void freeze_transfer(void) {
    KiGame g;
    reset_eyedol(&g);
    g.simulation.freeze_actors = true;
    for (unsigned hold = 0; hold <= UINT8_MAX; ++hold) {
        for (unsigned pending = 0; pending <= UINT8_MAX; ++pending) {
            g.combat.freeze_ticks = hold;
            g.combat.pending_freeze = pending;
            ki_combat_tick_state(&g.combat, NULL, &g.simulation, NULL);
            unsigned current = pending ? pending : hold;
            assert(g.combat.freeze_ticks == (current ? current - 1 : 0));
            assert(!g.combat.pending_freeze);
        }
    }
}

static void arcade_hit_freeze(const uint8_t *bank, FILE *trace) {
    for (unsigned mask = 1; mask <= 3; mask++) {
        KiGame g;
        reset_arcade(&g, KI_CHARACTER_JAGO, KI_CHARACTER_THUNDER, KI1_STAGE_BOXING_GYM);
        g.combat.cpu_mask = mask;
        KiArcadeAi e;
        Hud74Input row = {.be = hud74_be, .game = &g, .fail = 32};
        if (mask == 3) {
            assert(ki_arcade_ai_attract_begin(&e, &g, KI_CHARACTER_JAGO, KI_CHARACTER_THUNDER,
                                              KI1_STAGE_BOXING_GYM, 50, hud74_read, &row, trace));
        } else {
            ki_arcade_ai_new_seeded_run(&e, 81234, trace);
            KiArcadeAiBout bout = {mask == 1 ? KI_CHARACTER_THUNDER : KI_CHARACTER_JAGO,
                                   mask == 1 ? KI_CHARACTER_JAGO : KI_CHARACTER_THUNDER,
                                   KI1_STAGE_BOXING_GYM,
                                   {13, 0, 0}};
            assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &row));
        }
        assert(!e.frame_clock);
        e.frame_clock = UINT32_MAX - 2u;
        g.combat.round_ticks = 0;
        g.combat.input.cursor = 254;
        g.combat.input.count = 254;
        g.combat.pending_freeze = 4;
        for (unsigned p = 0; p < 2; p++) {
            g.combat.ai_actors[p].history_cursor = 126;
        }
        for (unsigned p = 0; p < 2; p++) {
            uint8_t *r = g.cpu_ai_state.records[p].bytes;
            r[4] = 11;
            r[5] = 0x6d;
            r[9] = p + 1;
            r[10] = 2 + p;
        }
        for (unsigned step = 0; step < 5; step++) {
            KiTickInput in = {.tick = g.simulation.tick};
            unsigned cursor = g.combat.input.cursor;
            unsigned calls = e.calls;
            unsigned frames[] = {g.combat.players[0].frame, g.combat.players[1].frame};
            assert(ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
            assert(e.frame_clock == UINT32_MAX - 1u + step);
            assert(e.called_slots == mask && e.calls == calls + (mask == 3 ? 2 : 1));
            assert(g.combat.input.cursor == ((cursor + 1) & 255) && !g.combat.pending_freeze);
            assert(g.combat.freeze_ticks == (step < 3 ? 3 - step : 0));
            for (unsigned p = 0; p < 2; p++) {
                bool active = (mask & (1u << p)) != 0;
                uint32_t expected = active ? ((p + 1) << 8) | ((p + 2) << 16) : 0;
                assert(g.cpu_ai_state.records[p].bytes[5] == (active ? 0x6c - step : 0x6d));
                assert(g.combat.ai_actors[p].history_cursor ==
                       (active ? ((127 + step) & 127) : 126));
                assert(word(e.published + 4 * p) == expected);
                assert(g.combat.input.samples[p][cursor] == expected);
                if (step >= 1 && step <= 3) {
                    assert(g.combat.players[p].frame == frames[p]);
                    assert(g.simulation.fighters[p].frozen);
                }
            }
        }
    }
}

/* Hold the interpreter on a timed wait and supply BF separately. F6 is
 * the frame low half at dispatch, before the global post-actor increment. */
static uint32_t idle_draw(void *context) {
    unsigned *calls = context;
    assert(*calls < 2);
    return (*calls)++ ? 4u : 12u;
}

static void scripted_jump_side(void) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (int gap = -1; gap <= 1; gap++) {
            for (int direction = -1; direction <= 1; ++direction) {
                KiGame game;
                reset_arcade(&game, slot ? KI_CHARACTER_COMBO : KI_CHARACTER_EYEDOL,
                             slot ? KI_CHARACTER_EYEDOL : KI_CHARACTER_COMBO, KI1_STAGE_BOXING_GYM);
                KiCombatRawActorHooks raw = {.stamp_actions = true};
                KiCombatHooks hooks = {.raw_actors = &raw};
                KiCombatActorContext actor = {.runtime = &game.combat, .hooks = &hooks};
                KiSimulation *sim = &game.simulation;
                KiFighter *f = sim->fighters + slot;
                sim->fighters[slot ^ 1].screen_x_q16 = f->screen_x_q16 + gap * 65536;
                int toward = gap < 0 ? -1 : 1;
                f->facing = -toward;
                f->motion_controls = true;
                f->action_mask = 255;
                KiInput input = {.up = true, .direction = direction};
                assert(actor_free_jump(&actor, sim, slot, &input));
                assert(actor.eyedol_jump == (1u << slot));
                assert(game.combat.commands[slot].action == (!direction            ? 22
                                                             : direction == toward ? 15
                                                                                   : 23));
            }
        }
    }
}

static void idle_glow(const uint8_t *bank) {
    const unsigned ids[] = {KI_CHARACTER_GLACIUS, KI_CHARACTER_CINDER, KI_CHARACTER_ORCHID,
                            KI_CHARACTER_FULGORE, KI_CHARACTER_JAGO};
    const unsigned expected[] = {2, 2, 7, 8, 10};
    for (unsigned side = 0; side < 2; side++) {
        for (unsigned i = 0; i < sizeof ids / sizeof ids[0]; i++) {
            KiGame game;
            reset_arcade(&game, side ? KI_CHARACTER_COMBO : ids[i],
                         side ? ids[i] : KI_CHARACTER_COMBO, KI1_STAGE_BOXING_GYM);
            game.animation[0].script_active = game.animation[1].script_active = 0;
            game.combat.commands[side].glow_override = 10;
            KiCombatRawActorHooks actors = {.stamp_actions = true};
            uint8_t input[14] = {0};
            assert(ki_game_step_raw_actors(&game, bank, 0, input, NULL, NULL, NULL, NULL, NULL,
                                           NULL, &actors));
            assert(game.combat.commands[side].glow_override == expected[i]);
            game.combat.commands[side].glow_override = 9;
            assert(ki_game_step_raw_actors(&game, bank, 1, input, NULL, NULL, NULL, NULL, NULL,
                                           NULL, &actors));
            assert(game.combat.commands[side].glow_override == 9);
        }
    }
}

static void arcade_idle(const uint8_t *bank) {
    KiGame game;
    reset_arcade(&game, KI_CHARACTER_CINDER, KI_CHARACTER_SABREWULF, KI1_STAGE_BOXING_GYM);
    game.animation[0].script_active = game.animation[1].script_active = 0;
    KiGame before = game;
    unsigned calls = 0;
    KiCombatRawActorHooks actors = {.actor_random = idle_draw, .actor_random_context = &calls};
    uint8_t input[14] = {0};
    assert(!ki_game_step_raw_actors(&game, bank, 0, input, (int[2]){0}, NULL, NULL, NULL, NULL,
                                    NULL, &actors));
    assert(!calls && !memcmp(&game, &before, sizeof game));
    assert(ki_game_step_raw_actors(&game, bank, 0, input, NULL, NULL, NULL, NULL, NULL, NULL,
                                   &actors));
    assert(calls == 2 && game.animation[0].idle_variant == 2 &&
           game.animation[1].idle_variant == 1);
    game.animation[1].script_active = 0;
    game.combat.freeze_ticks = 1;
    assert(ki_game_step_raw_actors(&game, bank, 1, input, NULL, NULL, NULL, NULL, NULL, NULL,
                                   &actors));
    assert(calls == 2);
}

static uint32_t ambient_draw(void *context) {
    unsigned *calls = context;
    return ++*calls;
}

static void rooftop_render_order(void) {
    static KiEffectsState effects;
    ki_effects_reset(&effects);
    ki_effects_order(&effects, 3, 1);
    ki_effects_order(&effects, 2, 3);
    uint8_t original[32];
    memcpy(original, effects.order, 32);
    ki_effects_rooftop_order(&effects, 481, 511);
    assert(!memcmp(original, effects.order, 32));
    ki_effects_rooftop_order(&effects, 489, 520);
    assert(effects.order[0] == 3 && effects.order[1] == 1 && effects.order[2] == 2 &&
           effects.order[3] == 0);
    ki_effects_rooftop_order(&effects, 520, 519);
    assert(effects.order[1] == 1);
    ki_effects_rooftop_order(&effects, 520, 489);
    assert(!memcmp(original, effects.order, 32));

    /* At ground height Canyon and the rooftops share a stride,
     * but their simulation X coordinates have opposite signs. */
    uint8_t raw[8 + 8 * 24] = {2, 0, 4, 0, 4, 0, 24, 0};
    for (unsigned i = 8; i < sizeof raw; i += 8) {
        raw[i] = 8;
        raw[i + 3] = 4;
    }
    static uint16_t expected[320 * 240], actual[320 * 240];
    KiSpriteFrame frame = {.raw_bytes = sizeof raw, .reserved = 1};
    KiFighter fighter = {.projection_scale = 4096,
                         .facing = 1,
                         .x_q8 = 96 * 256,
                         .screen_x_q16 = 160 << 16,
                         .screen_y_q16 = 100 << 16};
    memset(expected, 255, sizeof expected);
    ki_shadow_draw_stage(expected, &fighter, &frame, raw, KI1_STAGE_CANYON);
    assert(expected[104 * 320 + 154] != 65535);
    fighter.x_q8 = -fighter.x_q8;
    for (unsigned stage = 6; stage <= 8; stage++) {
        memset(actual, 255, sizeof actual);
        ki_shadow_draw_stage(actual, &fighter, &frame, raw, stage);
        assert(!memcmp(actual, expected, sizeof actual));
    }
}

static void rooftop_extra_pass(const uint8_t *bank) {
    static KiGame game;
    unsigned calls = 0;
    for (unsigned desert = 0; desert < 2; desert++) {
        if (desert) {
            reset_cinder(&game);
        } else {
            reset_spinal(&game, NULL);
        }
        KiProjectedScene6 six = game.projected_scene6;
        KiProjectedScene8 eight = game.projected_scene8;
        KiCombatRawActorHooks actors = {.opening = {.pass = 1, .extra = true},
                                        .actor_random = ambient_draw,
                                        .actor_random_context = &calls};
        uint8_t input[14] = {0};
        assert(ki_game_step_raw_actors(&game, bank, 0, input, NULL, NULL, NULL, NULL, NULL, NULL,
                                       &actors));
        assert(!memcmp(&six, &game.projected_scene6, sizeof six));
        assert(!memcmp(&eight, &game.projected_scene8, sizeof eight));
        actors.opening = (KiProjectedOpening){.pass = 2, .double_step = true};
        assert(ki_game_step_raw_actors(&game, bank, 1, input, NULL, NULL, NULL, NULL, NULL, NULL,
                                       &actors));
        if (desert) {
            for (unsigned i = 0; i < 2; i++) {
                ki_projected_world8_tick(&eight.objects, &game.simulation.projected_motion.camera);
            }
            assert(!memcmp(&eight.objects, &game.projected_scene8.objects, sizeof eight.objects));
        } else {
            assert(game.projected_scene6.objects.elapsed == six.objects.elapsed + 2);
        }
    }
}

static void arcade_projectile_draws(const uint8_t *bank) {
    for (unsigned n = 0; n < 7; ++n) {
        KiGame g;
        reset_arcade(&g, KI_CHARACTER_COMBO, KI_CHARACTER_EYEDOL, KI1_STAGE_BOXING_GYM);
        g.animation[0].script_active = g.animation[1].script_active = 0;
        KiEffect *shot = &g.effects.actors[2];
        *shot = (KiEffect){.type = 18,
                           .owner = 1,
                           .character = KI_CHARACTER_EYEDOL,
                           .timer = 1024,
                           .sx = 160 << 16,
                           .scale = 4096,
                           .x = 90000,
                           .y = 0x5500,
                           .z = 68608,
                           .dx = -256,
                           .speed = 0x600,
                           .color = 9,
                           .kind = n == 4 ? 1 : 0,
                           .impulse = n == 5 ? 512 : 0};
        if (n == 6) {
            for (unsigned i = 0; i < KI_PARTICLES; ++i) {
                g.effects.particles[i] = (KiParticle){.type = 1, .life = 40, .y = 8192};
            }
        }
        unsigned calls = 0;
        KiCombatRawActorHooks actors = {.stamp_actions = true,
                                        .frame_clock = 112 + (n < 4 ? n : 0),
                                        .actor_random = ambient_draw,
                                        .actor_random_context = &calls};
        assert(ki_game_step_raw_actors(&g, bank, 0, (uint8_t[14]){0}, NULL, NULL, NULL, NULL, NULL,
                                       NULL, &actors));
        assert(shot->type == 18);
        assert(calls == 2 + (n == 0 ? 3 : 0));
        if (!n) {
            assert(g.effects.particles[0].type == 1 && g.effects.particles[0].color == 9);
        }
    }
    for (unsigned side = 0; side < 2; ++side) {
        for (unsigned n = 0; n < 3; n++) {
            KiGame game;
            reset_arcade(&game, side ? KI_CHARACTER_COMBO : KI_CHARACTER_FULGORE,
                         side ? KI_CHARACTER_FULGORE : KI_CHARACTER_COMBO, KI1_STAGE_BOXING_GYM);
            game.animation[0].script_active = game.animation[1].script_active = 0;
            game.effects.actors[2] = (KiEffect){.type = 18,
                                                .owner = side,
                                                .character = KI_CHARACTER_FULGORE,
                                                .flags = 68,
                                                .timer = 1024,
                                                .sx = 160 << 16,
                                                .scale = 4096,
                                                .dx = 256,
                                                .facing = 1,
                                                .speed = n ? 0x600 : 0};
            if (n == 2) {
                for (unsigned j = 0; j < KI_PARTICLES - 3; j++) {
                    game.effects.particles[j] = (KiParticle){.type = 1, .life = 40, .y = 8192};
                }
            }
            unsigned calls = 0;
            KiCombatRawActorHooks actors = {.stamp_actions = true,
                                            .actor_random = ambient_draw,
                                            .actor_random_context = &calls};
            assert(ki_game_step_raw_actors(&game, bank, 0, (uint8_t[14]){0}, NULL, NULL, NULL, NULL,
                                           NULL, NULL, &actors));
            /* Two idle entries. Life 20 adds a fourth draw per available particle. */
            assert(!game.effects.actors[2].type);
            assert(calls == 2 + (n == 0 ? 45 * 3 : n == 1 ? 150 * 4 : 3 * 4));
        }
    }
}

static void arcade_ambient(const uint8_t *bank) {
    for (unsigned frame = 0xfff0; frame <= 0x10000; ++frame) {
        for (unsigned side = 0; side < 2; ++side) {
            KiGame game;
            reset_arcade(&game, side ? KI_CHARACTER_GLACIUS : KI_CHARACTER_CINDER,
                         side ? KI_CHARACTER_CINDER : KI_CHARACTER_GLACIUS, KI1_STAGE_BOXING_GYM);
            game.animation[0].script_active = game.animation[1].script_active = 0;
            unsigned calls = 0;
            KiCombatRawActorHooks actors = {.frame_clock = (uint16_t)frame,
                                            .stamp_actions = true,
                                            .actor_random = ambient_draw,
                                            .actor_random_context = &calls};
            assert(ki_game_step_raw_actors(&game, bank, 0, (uint8_t[14]){0}, NULL, NULL, NULL, NULL,
                                           NULL, NULL, &actors));
            unsigned sparks = (frame & 1) ? 0 : 4;
            unsigned frost = (frame & 15) ? 0 : 5;
            assert(calls == 2 + sparks + frost);
            /* Slot zero consumes its tail draws before slot one's idle entry. */
            unsigned second = 2 + (side ? frost : sparks);
            assert(game.animation[1].idle_variant == ((second >> 2) & (side ? 2 : 3)));
        }
    }
}

static void arcade_groups(const uint8_t *bank) {
    for (unsigned side = 0; side < 2; ++side) {
        KiGame g;
        reset_arcade(&g, side ? KI_CHARACTER_COMBO : KI_CHARACTER_EYEDOL,
                     side ? KI_CHARACTER_EYEDOL : KI_CHARACTER_COMBO, KI1_STAGE_BOXING_GYM);
        KiCombatRawActorHooks actors = {.stamp_actions = true};
        for (unsigned i = 0; i < 3; ++i) {
            uint8_t raw[14] = {0};
            if (i == 1) {
                raw[side * 4 + 1] = 2;
            }
            if (!i) {
                g.animation[side].script_active = 0;
            }
            g.combat.players[side].group = 0xdeadbe21;
            g.combat.base_group[side] = 0xfe;
            assert(ki_game_step_raw_actors(&g, bank, i, raw, NULL, NULL, NULL, NULL, NULL, NULL,
                                           &actors));
            assert(g.combat.players[side].group == (i == 1));
            assert(g.combat.base_group[side] == (i == 1));
        }
        KiCombatState *state = &g.combat.players[side];
        state->active = 1;
        state->timer_q8 = 0;
        state->script = 0x8807d99au; /* Eyedol SH +34 followed by a timed pose. */
        state->group = 0xa5b6ff20u;
        g.combat.base_group[side] = 0x41;
        advance_fighter_script(&g.combat, NULL, &g.simulation, side, &(KiInput){0});
        assert(!state->error && state->script == 0x8807d9a0u);
        assert(state->group == 0xa5b60022u && g.combat.base_group[side] == 0x41);

        for (unsigned jump = 0; jump < 2; ++jump) {
            reset_arcade(&g, side ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF,
                         side ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO, KI1_STAGE_BOXING_GYM);
            uint8_t inputs[14] = {0};
            inputs[4 * side] = jump ? 64 : 128;
            for (unsigned t = 0; t < 12; t++) {
                assert(ki_game_step_raw_actors(&g, bank, t, inputs, NULL, NULL, NULL, NULL, NULL,
                                               NULL, &actors));
                assert(g.combat.base_group[side] == (jump ? 28 : 11));
                assert(state->group == g.simulation.fighters[side].motion_group);
            }
            assert(state->group == (jump ? 28 : 10));
        }
    }
}

static void arcade_action_clock(const uint8_t *bank, FILE *trace) {
    for (unsigned slot = 0; slot < 2; slot++) {
        for (unsigned frame = 0xffff; frame <= 0x10000; frame++) {
            KiGame g;
            reset_arcade(&g, slot ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF,
                         slot ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO, KI1_STAGE_BOXING_GYM);
            g.combat.cpu_mask = 1u << slot;
            KiArcadeAi e;
            ki_arcade_ai_new_run(&e, trace);
            KiArcadeAiBout bout = {
                KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_BOXING_GYM, {13, 0, 0}};
            Hud74Input row = {.be = hud74_be, .game = &g, .fail = 32};
            assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &row));
            e.frame_clock = frame;
            g.combat.round_ticks = 0;
            g.combat.commands[slot].queued_action = 0x25;
            g.combat.commands[slot].action_tick = 123;
            uint8_t *r = g.cpu_ai_state.records[slot].bytes;
            r[4] = 11;
            r[5] = 5;
            g.combat.ai_actors[slot].hint.cooldown = 1;
            KiTickInput in = {0};
            assert(ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
            assert(!g.combat.commands[slot].queued_action &&
                   g.combat.commands[slot].action == 0x25);
            assert(g.combat.commands[slot].action_tick == (uint16_t)frame &&
                   e.frame_clock == frame + 1);
        }
    }
}

static void arcade_other_slots(const uint8_t *bank, FILE *trace) {
    for (unsigned mask = 1; mask <= 3; mask += 2) {
        KiGame g;
        reset_arcade(&g, KI_CHARACTER_JAGO, KI_CHARACTER_THUNDER, KI1_STAGE_BOXING_GYM);
        g.combat.cpu_mask = mask;
        KiArcadeAi e;
        Hud74Input row = {.be = hud74_be, .game = &g, .fail = 32};
        if (mask == 3) {
            assert(ki_arcade_ai_attract_begin(&e, &g, KI_CHARACTER_JAGO, KI_CHARACTER_THUNDER,
                                              KI1_STAGE_BOXING_GYM, 50, hud74_read, &row, trace));
        } else {
            ki_arcade_ai_new_seeded_run(&e, 81234, trace);
            KiArcadeAiBout bout = {
                KI_CHARACTER_THUNDER, KI_CHARACTER_JAGO, KI1_STAGE_BOXING_GYM, {13, 0, 0}};
            assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &row));
        }
        for (unsigned t = 0; t < 90; ++t) {
            KiTickInput in = {.tick = t};
            assert(ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
        }
        arcade_continuation(&e, &g, bank, trace);
    }
}

/* Phoenix uses the action descriptor. Endokuken uses fighter opcode 60. */
static void arcade_projectile_hints(const uint8_t *bank, FILE *trace) {
    enum { FORWARD = 2, DOWN = 8, LP = 16, MK = 256, PROJECTILE = 11 };

    const unsigned attackers[] = {KI_CHARACTER_THUNDER, KI_CHARACTER_JAGO};
    for (unsigned i = 0; i < 2; ++i) {
        KiGame g;
        reset_arcade(&g, attackers[i], KI_CHARACTER_CINDER, KI1_STAGE_DESERT_ROOFTOP);
        KiArcadeAi e;
        ki_arcade_ai_new_seeded_run(&e, 4938268u, trace);
        KiArcadeAiBout bout = {
            attackers[i], KI_CHARACTER_CINDER, KI1_STAGE_DESERT_ROOFTOP, {20, 0, 0}};
        Hud74Input row = {.be = hud74_be, .game = &g, .fail = 32};
        assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &row));
        for (unsigned tick = 0; tick < KI_SESSION_READY_TICKS; ++tick) {
            KiTickInput in = {.tick = tick};
            assert(ki_arcade_ai_step_quiet(&e, &g, bank, &in, NULL, NULL));
        }
        /* Force the probability check to pass independently of earlier CPU draws. */
        g.cpu_ai_state.hints.chance[PROJECTILE] = 255;
        unsigned attack = attackers[i] == KI_CHARACTER_THUNDER ? MK : LP;
        for (unsigned t = 0; t <= 7; ++t) {
            KiTickInput in = {.tick = g.simulation.tick};
            in.held[0] = (t < 6 ? DOWN : 0) | (t >= 3 ? FORWARD : 0) | (t == 6 ? attack : 0);
            in.pressed[0] = in.held[0] & ~g.previous_held[0];
            assert(ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
            if (t >= 6) {
                KiCpuAiHint hint = g.combat.ai_actors[1].hint;
                assert(hint.category == PROJECTILE && hint.delay == (t == 6 ? 39 : 38));
            }
        }
        arcade_continuation(&e, &g, bank, trace);
    }
}

static void arcade_adapter(const uint8_t *bank, FILE *trace) {
    /* First-call coverage is an identity/transport qualification, not complete
     * roster/stage or source session acceptance. Real recovered decisions run. */
    unsigned pairs = 0;
    /* Enhanced exposes Eyedol as a human; retain the actual recovered CPU. */
    for (unsigned h = 0; h < KI_CHARACTER_COUNT; ++h) {
        for (unsigned cpu = 0; cpu < KI_CHARACTER_COUNT; ++cpu) {
            KiGame g;
            reset_arcade(&g, h, cpu, 0);
            KiArcadeAi e;
            ki_arcade_ai_new_run(&e, trace);
            KiArcadeAiBout bout = {
                .human_character = h, .cpu_character = cpu, .stage = 0, .difficulty = {13, 0, 0}};
            uint8_t human_palette = g.combat.commands[0].body_palette,
                    cpu_palette = g.combat.commands[1].body_palette;
            Hud74Input r = {.be = hud74_be, .game = &g, .fail = 32};
            assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &r));
            if (h == KI_CHARACTER_CINDER || cpu == KI_CHARACTER_CINDER) {
                for (unsigned i = 0; i < KI_PARTICLES; ++i) {
                    assert(!g.effects.particles[i].type);
                }
            }
            assert(e.arcade_profile && e.arcade_human_character == h &&
                   e.arcade_palette[0] == human_palette && e.arcade_palette[1] == cpu_palette);
            unsigned forbidden = 0;
            ki_arcade_ai_bind_projected_logical1(&e, logical_one, &forbidden);
            KiTickInput in = {0};
            bool ok = ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL);
            if (!ok) {
                fprintf(stderr, "ARCADE firstpair h=%u cpu=%u stop=%s pc=%08x read=%08x\n", h, cpu,
                        e.stop_reason, e.source_pc, e.read_address);
            }
            assert(ok && e.calls == 1 && e.ticks == 1 && r.calls == 32 && !forbidden);
            assert(g.palette_commands.scratch_01 == 0 && g.palette_commands.scratch_49 == 0x17 &&
                   g.simulation.tick == 1);
            assert(!g.combat.players[0].error && !g.combat.players[1].error);
            ++pairs;
        }
    }
    /* Every admitted actual stage keeps its canonical identity. The mirrored
     * routes use actual scene owners rather than a changed flat-stage ID. */
    const unsigned stages[] = {0, 1, 2, 3, 4, 6, 8, 10, 11, 12, 13, 14, 15};
    KiArcadeAi e;
    ki_arcade_ai_new_run(&e, trace);
    KiGame g;
    for (unsigned k = 0; k < sizeof stages / sizeof stages[0]; ++k) {
        reset_arcade(&g, KI_CHARACTER_ORCHID, KI_CHARACTER_EYEDOL, stages[k]);
        KiArcadeAiBout bout = {KI_CHARACTER_ORCHID, KI_CHARACTER_EYEDOL, stages[k], {50, 0, 0}};
        Hud74Input r = {.be = hud74_be, .game = &g, .fail = 32};
        uint32_t rng = e.rng_state, count = e.experimental_count;
        unsigned calls = e.calls, draws = e.draws, ticks = e.ticks;
        assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &r));
        assert(e.rng_state == rng && e.experimental_count == count && e.calls == calls &&
               e.draws == draws && e.ticks == ticks);
        KiTickInput in = {0};
        assert(ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
        assert(g.simulation.stage == stages[k] && e.calls == calls + 1 && e.ticks == ticks + 1 &&
               r.calls == 32);
    }
    assert(e.draws);
    uint32_t retained_rng = e.rng_state, retained_count = e.experimental_count;
    unsigned retained_draws = e.draws, retained_calls = e.calls, retained_ticks = e.ticks;
    reset_arcade(&g, KI_CHARACTER_RIPTOR, KI_CHARACTER_SPINAL, 1);
    KiArcadeAiBout retry = {KI_CHARACTER_RIPTOR, KI_CHARACTER_SPINAL, 1, {18, 4, 0x11223344}};
    Hud74Input r = {.be = hud74_be, .game = &g, .fail = 32};
    memset(&g.cpu_ai_globals, 0xa5, sizeof g.cpu_ai_globals);
    memset(g.cpu_ai_output, 0xa5, sizeof g.cpu_ai_output);
    assert(e.frame_clock);
    assert(ki_arcade_ai_begin_bout(&e, &g, &retry, hud74_read, &r));
    assert(!e.frame_clock);
    assert(!memcmp(g.cpu_ai_output, (uint8_t[14]){0}, sizeof g.cpu_ai_output));
    assert(!memcmp(g.cpu_ai_globals.selection_latch, (uint8_t[4]){0}, 4));
    assert(!g.cpu_ai_globals.opponent_size && g.cpu_ai_globals.global_danger == 0xa5);
    assert(e.rng_state == retained_rng && e.experimental_count == retained_count &&
           e.draws == retained_draws && e.calls == retained_calls && e.ticks == retained_ticks);
    assert(g.cpu_ai_globals.difficulty.effective_level == 18 &&
           g.cpu_ai_globals.difficulty.adjustment == 4 &&
           g.cpu_ai_globals.difficulty.special_actor == 0x11223344);
    /* Palette capture follows the caller's real selection publication. Actual
     * legacy53/54 supplies savedBC/BD and opponent palette; no TJ/13 constants. */
    for (unsigned morph_slot = 0; morph_slot < 2; ++morph_slot) {
        unsigned h = morph_slot ? KI_CHARACTER_RIPTOR : KI_CHARACTER_SPINAL,
                 cpu = morph_slot ? KI_CHARACTER_SPINAL : KI_CHARACTER_JAGO;
        reset_arcade(&g, h, cpu, 0);
        g.combat.commands[morph_slot].body_palette = 27;
        g.combat.commands[1 - morph_slot].body_palette = 22;
        KiArcadeAiBout bout = {h, cpu, 0, {13, 0, 0}};
        r = (Hud74Input){.be = hud74_be, .game = &g, .fail = 32};
        assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &r));
        g.combat.players[morph_slot].active = 1;
        g.combat.players[morph_slot].script = 0x8804fcf2;
        g.combat.players[morph_slot].timer_q8 = 0;
        KiInput inputs[2] = {{0}, {0}};
        advance_fighter_script(&g.combat, NULL, &g.simulation, morph_slot, &inputs[morph_slot]);
        assert(g.combat.commands[morph_slot].morph_character == 3 &&
               g.combat.commands[morph_slot].morph_palette == 27 &&
               g.simulation.fighters[morph_slot].character == (morph_slot ? h : cpu));
        KiGame producer = g;
        KiArcadeAi producer_context = e;
        KiTickInput in = {.tick = g.simulation.tick};
        assert(ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
        assert(!e.stopped);
        /* Contradicting the captured owner is rejected before another native tick. */
        ++g.combat.commands[morph_slot].morph_palette;
        KiGame before = g;
        in.tick = g.simulation.tick;
        assert(!ki_arcade_ai_step_quiet(&e, &g, bank, &in, NULL, NULL) &&
               !memcmp(&g, &before, sizeof g));
        g = producer;
        e = producer_context;
        r.calls = 0;
        g.combat.players[morph_slot].active = 1; /* Explicit legacy VM-entry fixture. */
        g.combat.players[morph_slot].script = 0x8804f7d0;
        g.combat.players[morph_slot].timer_q8 = 0;
        advance_fighter_script(&g.combat, NULL, &g.simulation, morph_slot, &inputs[morph_slot]);
        assert(g.simulation.fighters[morph_slot].character == KI_CHARACTER_SPINAL &&
               !g.combat.commands[morph_slot].morph_character &&
               g.combat.commands[morph_slot].body_palette == 27);
        in.tick = g.simulation.tick;
        assert(ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
    }
    /* Actual native heal action publishes current34 before the first AI read;
     * contradictory action/base/opposite values must not replace that owner. */
    reset_arcade(&g, KI_CHARACTER_THUNDER, KI_CHARACTER_EYEDOL, 14);
    assert(select_action(&g.combat, NULL, &g.simulation, 1, 14, 0));
    g.combat.base_group[1] = 0x21;
    g.combat.players[0].group = 0x21;
    KiArcadeAiBout eye = {KI_CHARACTER_THUNDER, KI_CHARACTER_EYEDOL, 14, {50, 0, 0}};
    r = (Hud74Input){.be = hud74_be, .game = &g, .fail = 32};
    assert(ki_arcade_ai_begin_bout(&e, &g, &eye, hud74_read, &r));
    unsigned eye_draws = e.draws;
    KiTickInput heal = {0};
    KiGame initial = g;
    KiArcadeAi first = e;
    /* Keep both actors inside a pose to isolate the no-draw interrupt.
     * Also check the original fresh idle entries below. */
    for (unsigned p = 0; p < 2; ++p) {
        g.animation[p].script_active = 1;
        g.animation[p].timer_q8 = 512;
    }
    assert(ki_arcade_ai_step(&e, &g, bank, &heal, NULL, NULL) &&
           e.last_decision.stage == KI_CPU_AI_ENGINE_INTERRUPT && e.draws == eye_draws &&
           r.calls == 32);
    r.calls = 0;
    r.game = &initial;
    assert(ki_arcade_ai_step(&first, &initial, bank, &heal, NULL, NULL));
    assert(first.last_decision.stage == KI_CPU_AI_ENGINE_INTERRUPT &&
           first.draws == eye_draws + 2 && r.calls == 32);
    uint32_t idle_rng = e.rng_state;
    for (unsigned p = 0; p < 2; ++p) {
        uint32_t draw =
            ki_cpu_ai_random_advance(&idle_rng, e.experimental_count + (p + 1) * 0x12345u);
        assert(initial.animation[p].idle_variant == ((draw >> 2) & 3u));
    }
    assert(first.rng_state == idle_rng);
    /* Missing actual HUD input retains exact partial command stores and stops
     * before AI, physical sampling or native stepping, even on the new profile. */
    reset_arcade(&g, KI_CHARACTER_FULGORE, KI_CHARACTER_JAGO, 0);
    KiArcadeAiBout bout = {KI_CHARACTER_FULGORE, KI_CHARACTER_JAGO, 0, {13, 0, 0}};
    r = (Hud74Input){.be = hud74_be, .game = &g, .fail = 9};
    assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &r));
    g.palette_commands = (KiPaletteCommandState){0xdeadbeef, 0xa5, 0xb6};
    KiGame before = g;
    unsigned calls = e.calls, draws = e.draws;
    KiTickInput in = {0};
    assert(!ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL) && e.source_pc == 0x88002018 &&
           e.read_address == 0x88094b48 && e.calls == calls && e.draws == draws);
    before.palette_commands.source_cache_359c8 = 0x88094b00;
    before.palette_commands.scratch_01 = hud74_be[0];
    assert(!memcmp(&before, &g, sizeof g));
    /* a24aa1b2 admitted flat 2, 4, 11 and 13. Sky Platform and unused IDs stay out. */
    const unsigned rejected[] = {9, 16, 17, 18, 19, 21};
    const unsigned rejections = sizeof rejected / sizeof *rejected;
    for (unsigned bad = 0; bad <= rejections; ++bad) {
        const bool no_reader = bad == rejections;
        reset_arcade(&g, KI_CHARACTER_FULGORE, KI_CHARACTER_JAGO, 0);
        before = g;
        bout = (KiArcadeAiBout){
            KI_CHARACTER_FULGORE, KI_CHARACTER_JAGO, no_reader ? 0 : rejected[bad], {13, 0, 0}};
        if (!no_reader) {
            g.simulation.stage = bout.stage;
        }
        before = g;
        assert(!ki_arcade_ai_begin_bout(&e, &g, &bout, no_reader ? NULL : hud74_read, &r) &&
               !memcmp(&g, &before, sizeof g));
        assert(no_reader ? (!e.source_pc && !e.read_address)
                         : (e.source_pc == 0x88000854 && e.read_address == 0x88086238));
    }
    ki_arcade_ai_new_run(&e, trace);
    assert(e.arcade_run && !e.initialized && !e.stopped && !e.calls && !e.draws && !e.ticks &&
           e.rng_state == 0x13579bdf && e.experimental_count == 0x40000000);
    ki_arcade_ai_new_seeded_run(&e, 0x05274823, trace);
    assert(e.arcade_run && !e.initialized && e.rng_state == 0x05274823 && !e.draws);
    fprintf(stderr,
            "ARCADE_ADAPTER_PASS first_pairs=%u stages=13 run_rng_carry supplied_difficulty "
            "bothslot_actual53_palette missingHUDpartial unsupportedstages\n",
            pairs);
}

/* CONDITIONED low cursor3: the original byte at3 is opcode0, followed by
 * policy's fresh byte4 read. This is a focused supplied-phase regression, not
 * a natural Cinder trajectory; the retained host replay supplies that evidence. */
static void arcade_palette_window(const uint8_t *bank, FILE *trace) {
    unsigned draws[2];
    uint32_t rng[2];
    for (unsigned kind = 0; kind < 2; ++kind) {
        uint8_t row[256];
        memcpy(row, hud74_be, sizeof row);
        row[3u ^ 1u] = 0;
        row[4u ^ 1u] = kind ? 1 : 0x80;
        KiGame g;
        reset_arcade(&g, KI_CHARACTER_RIPTOR, KI_CHARACTER_SPINAL, 0);
        KiArcadeAi e;
        ki_arcade_ai_new_run(&e, trace);
        KiArcadeAiBout bout = {KI_CHARACTER_RIPTOR, KI_CHARACTER_SPINAL, 0, {50, 0, 0}};
        Hud74Input r = {.be = row, .game = &g, .fail = 32};
        assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &r));
        uint8_t *record = g.cpu_ai_state.records[1].bytes;
        memset(record, 0, 6);
        record[0] = 3;
        /* Opponent airborne triggers the source reactive gate before low4. */
        g.simulation.fighters[0].shadow_height_q8 = 256;
        long start = ftell(trace);
        assert(start >= 0);
        KiTickInput in = {0};
        bool ok = ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL);
        if (!ok) {
            fprintf(stderr, "ARCADE_WINDOW_FAILURE kind=%u source=%08x read=%08x reason=%s\n", kind,
                    e.source_pc, e.read_address, e.stop_reason);
        }
        assert(ok && !e.stopped && r.calls == 32 && e.calls == 1 && e.ticks == 1 &&
               !g.combat.players[0].error && !g.combat.players[1].error);
        draws[kind] = e.draws;
        rng[kind] = e.rng_state;
        assert(g.palette_commands.scratch_01 == row[0]);
        long end = ftell(trace);
        assert(end > start);
        char *segment = malloc((size_t)(end - start) + 1);
        assert(segment);
        assert(!fseek(trace, start, SEEK_SET) &&
               fread(segment, 1, (size_t)(end - start), trace) == (size_t)(end - start));
        segment[end - start] = 0;
        assert(strstr(segment, "source=VM_BYTE address=00000003 value=00"));
        assert(strstr(segment, kind ? "source=8800f29c address=00000004 value=01"
                                    : "source=8800f29c address=00000004 value=80"));
        assert(!fseek(trace, end, SEEK_SET));
        free(segment);
    }
    fprintf(stderr, "ARCADE_LOW4_CANARY byte80_draws=%u byte01_draws=%u rng80=%08x rng01=%08x\n",
            draws[0], draws[1], rng[0], rng[1]);
    assert(draws[1] == draws[0] + 1 &&
           rng[0] != rng[1]); /* exact extra F2AC/5BDC draw for low4==1 */
    /* Failures at the first or tenth LD keep the existing exact partial-store
     * envelope and do not invoke the engine with a poisoned or stale window. */
    for (unsigned n = 0; n < 2; ++n) {
        unsigned fail = n ? 9 : 0;
        KiGame g;
        reset_arcade(&g, KI_CHARACTER_RIPTOR, KI_CHARACTER_CINDER, 0);
        KiArcadeAi e;
        ki_arcade_ai_new_run(&e, trace);
        KiArcadeAiBout bout = {KI_CHARACTER_RIPTOR, KI_CHARACTER_CINDER, 0, {45, 0, 0}};
        Hud74Input r = {.be = hud74_be, .game = &g, .fail = fail};
        assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &r));
        g.palette_commands = (KiPaletteCommandState){0xdeadbeef, 0xa5, 0xb6};
        KiGame before = g;
        KiTickInput in = {0};
        assert(!ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL) && e.stopped && !e.calls &&
               !e.draws && !e.ticks && r.calls == fail + 1 && e.source_pc == 0x88002018 &&
               e.read_address == 0x88094b00 + fail * 8);
        before.palette_commands.source_cache_359c8 = 0x88094b00;
        if (fail) {
            before.palette_commands.scratch_01 = hud74_be[0];
        }
        assert(!memcmp(&g, &before, sizeof g));
        KiArcadeAi latched = e;
        assert(!ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL) &&
               !memcmp(&g, &before, sizeof g) && !memcmp(&e, &latched, sizeof e));
    }
    fputs("ARCADE_PALETTE_WINDOW_PASS conditioned_cursor3 fresh_sensitive4 exact32loads "
          "failed0_9_beforeAI\n",
          stderr);
}

/* Actual native handlers, entered under an explicit controlled VM envelope.
 * These are writer/admission tests, not natural copied-ender reachability. */
static void arcade_spinal_entry(KiGame *g, unsigned slot, bool restore) {
    g->combat.players[slot].active = 1;
    g->combat.players[slot].timer_q8 = 0;
    g->combat.players[slot].script = restore ? 0x8804f7d0 : 0x8804fcf2;
    KiInput idle = {0};
    advance_fighter_script(&g->combat, NULL, &g->simulation, slot, &idle);
    assert(!g->combat.players[slot].error);
}

static void arcade_spinal_codec(const KiGame *g) {
    uint8_t wire[KI_GAME_STATE_CAPACITY], again[KI_GAME_STATE_CAPACITY];
    KiGame restored;
    assert(ki_game_save(g, wire, sizeof wire) == 94912 && ki_game_load(&restored, wire, 94912));
    assert(ki_game_save(&restored, again, sizeof again) == 94912 && !memcmp(wire, again, 94912));
}

static void arcade_spinal_pair(const uint8_t *bank, FILE *trace) {
    for (unsigned first = 0; first < 2; ++first) {
        KiGame g;
        reset_arcade(&g, KI_CHARACTER_SPINAL, KI_CHARACTER_SPINAL, 3);
        /* Exact source selection variants0/1 (metadata rawactor8), captured AFTER
         * the caller applies selection. Keep distinct palette owners throughout. */
        g.combat.commands[0].body_palette = 13;
        g.combat.commands[1].body_palette = 14;
        KiArcadeAi e;
        ki_arcade_ai_new_run(&e, trace);
        KiArcadeAiBout bout = {KI_CHARACTER_SPINAL, KI_CHARACTER_SPINAL, 3, {13, 0, 0}};
        Hud74Input row = {.be = hud74_be, .game = &g, .fail = 32};
        assert(ki_arcade_ai_begin_bout(&e, &g, &bout, hud74_read, &row));
        arcade_spinal_entry(&g, first, false);
        arcade_spinal_codec(&g);
        assert(g.combat.commands[first].morph_character == 3 &&
               g.combat.commands[first].morph_palette == e.arcade_palette[first]);
        arcade_spinal_entry(&g, 1 - first, false);
        arcade_spinal_codec(&g);
        unsigned copied = e.arcade_palette[1 - first] | 128u;
        assert(g.combat.commands[0].morph_character == 3 &&
               g.combat.commands[1].morph_character == 3 &&
               g.combat.commands[0].body_palette == copied &&
               g.combat.commands[1].body_palette == copied);
        KiGame both = g;
        KiArcadeAi entry = e;
        /* Both simultaneously morphed and either one-side restoration must admit a
         * real recovered decision followed by native-only session continuation. */
        for (unsigned phase = 0; phase < 3; ++phase) {
            g = both;
            e = entry;
            row.calls = 0;
            if (phase) {
                unsigned restored = phase == 1 ? first : 1 - first;
                arcade_spinal_entry(&g, restored, true);
                assert(!g.combat.commands[restored].morph_character &&
                       g.combat.commands[restored].body_palette == e.arcade_palette[restored]);
                assert(g.combat.commands[1 - restored].body_palette == copied);
            }
            arcade_spinal_codec(&g);
            KiTickInput in = {.tick = g.simulation.tick};
            assert(ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL) && e.calls == 1 &&
                   e.ticks == 1 && row.calls == 32);
            unsigned draws = e.draws;
            uint32_t rng = e.rng_state, count = e.experimental_count;
            in.tick = g.simulation.tick;
            assert(ki_arcade_ai_step_quiet(&e, &g, bank, &in, NULL, NULL));
            assert(e.calls == 1 && e.ticks == 1 && e.draws == draws && e.rng_state == rng &&
                   e.experimental_count == count && row.calls == 32);
            assert(!g.combat.players[0].error && !g.combat.players[1].error);
            arcade_spinal_codec(&g);
        }
        /* Reject corrupted canonical ownership before HUD/AI/history/native writes.
         * The fifth case corrupts the already-restored opponent's own palette. */
        for (unsigned bad = 0; bad < 5; ++bad) {
            g = both;
            e = entry;
            row.calls = 0;
            if (bad == 0) {
                g.combat.commands[first].morph_character = 6;
            }
            if (bad == 1) {
                ++g.combat.commands[first].morph_palette;
            }
            if (bad == 2) {
                g.simulation.fighters[first].character = KI_CHARACTER_JAGO;
            }
            if (bad == 3) {
                g.combat.commands[first].body_palette = 140;
            }
            if (bad == 4) {
                arcade_spinal_entry(&g, first, true);
                ++g.combat.commands[first].body_palette;
            }
            KiGame before = g;
            KiTickInput in = {.tick = g.simulation.tick};
            assert(!ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL) && e.stopped &&
                   !strcmp(e.stop_reason, "native_input_or_fixed_domain") && !e.source_pc &&
                   !e.read_address && !row.calls && !e.calls && !e.draws && !e.ticks &&
                   e.rng_state == entry.rng_state &&
                   e.experimental_count == entry.experimental_count &&
                   !memcmp(&g, &before, sizeof g));
            KiArcadeAi latched = e;
            assert(!ki_arcade_ai_step_quiet(&e, &g, bank, &in, NULL, NULL) &&
                   !memcmp(&g, &before, sizeof g) && !memcmp(&latched, &e, sizeof e));
        }
    }
    fprintf(stderr, "ARCADE_SPINAL_PAIR_PASS CONDITIONED_VM_ENTRY bothorders simultaneous53 "
                    "retained_palette_restore real_engine quiet codec wrongowners_latch\n");
}

static void signed_redirects(void) {
    KiCombatRawActorHooks actors = {.stamp_actions = true, .original_cancels = true};
    KiCombatRuntime r = {0};
    KiSimulation sim = {0};
    KiInput input = {0};
    for (unsigned p = 0; p < 2; ++p) {
        KiFighter *self = &sim.fighters[p], *other = &sim.fighters[1 - p];
        self->character = KI_CHARACTER_EYEDOL;
        self->screen_x_q16 = 300 * 65536;
        self->screen_x = other->screen_x = 300;
        sim.separation_distance_q8 = 160 * 256;
        r.players[p].active = true;
        r.players[p].age = 89;
        for (int facing = -1; facing <= 1; facing += 2) {
            self->facing = facing;
            for (int diff = -1; diff <= 1; ++diff) {
                other->screen_x_q16 = self->screen_x_q16 + diff;
                r.cancels[p] = (KiCancelState){.mask = 0x8030, .script = 0x8807ccd4u};
                bool taken = facing > 0 ? diff < 0 : diff >= 0;
                assert(actor_cancel_redirect(&r, &sim, p, &input, &actors) == taken);
                assert(r.cancels[p].mask == (taken ? 0u : 0x8030u));
            }
        }
        /* Conditioned v1.5d action 24 continues past 90. At the boundary
         * 03410 rejects 50 units but takes one Q8 step below it. */
        r.players[p].age = 100;
        r.cancels[p] = (KiCancelState){.mask = 0x8010, .script = 0x8807cd74u};
        sim.separation_distance_q8 = 50 * 256;
        assert(!actor_cancel_redirect(&r, &sim, p, &input, &actors));
        --sim.separation_distance_q8;
        assert(actor_cancel_redirect(&r, &sim, p, &input, &actors));
        assert(r.players[p].script == 0x8807cd74u);
        actors.original_cancels = false;
        r.cancels[p].mask = 0x8010;
        sim.separation_distance_q8 = 160 * 256;
        assert(actor_cancel_redirect(&r, &sim, p, &input, &actors));
        actors.original_cancels = true;
    }
}

typedef struct {
    const KiCombatRuntime *runtime;
    unsigned loser, calls;
} TimeoutProbe;

static void timeout_sound(void *context, const KiSoundEvent *event) {
    TimeoutProbe *p = context;
    const KiCombatRuntime *runtime = p->runtime;
    assert(!runtime->round_ticks && !runtime->round_6229 && !runtime->round_loser);
    assert(!runtime->finishing.result_owner && !runtime->finishing.result_ticks);
    assert(runtime->finishing.cinematic[p->loser].index == 9);
    assert(!runtime->finishing.cinematic[1 - p->loser].remaining);
    assert(event->side == p->loser && event->direct);
    if (!p->calls && !runtime->announcer.ultra_mode) {
        assert(event->source == 0x88006f8c && event->value == 5389 && !event->suppression);
    } else {
        assert(event->source == 0x88006fa4 && event->value == 3);
        assert(event->suppression == (runtime->announcer.ultra_mode ? 0 : 80));
    }
    ++p->calls;
}

typedef struct {
    unsigned count;
    KiSoundEvent events[2];
} DefeatSounds;

static void defeat_sound(void *context, const KiSoundEvent *event) {
    DefeatSounds *sounds = context;
    assert(sounds->count < 2);
    sounds->events[sounds->count++] = *event;
}

static void defeat_announcer(void) {
    uint8_t bytes[] = {2, 3, 0, 22};
    KiCombatVmReadContext reader = {single_store_byte, bytes};
    for (unsigned loser = 0; loser < 2; ++loser) {
        for (unsigned mask = 0; mask < 4; ++mask) {
            for (unsigned ultra = 0; ultra < 2; ++ultra) {
                KiGame game;
                assert(ki_game_reset_players(&game, KI_CHARACTER_COMBO, KI_CHARACTER_JAGO, mask));
                KiCombatRuntime *c = &game.combat;
                c->players[loser].active = 1;
                c->players[loser].script = 0x880a1002u;
                game.simulation.fighters[loser].script_rate = 208;
                c->vitals[loser].second_bar = 1;
                c->vitals[loser].life_q8 = 0;
                c->vitals[loser].danger = 43;
                c->announcer.ultra_mode = ultra;
                c->announcer.suppression = 82;
                DefeatSounds sounds = {0};
                KiCombatHooks hooks = {.sound = defeat_sound, .sound_context = &sounds};
                KiCombatVmResult result;
                advance_fighter_script_run(c, &hooks, &game.simulation, loser, &(KiInput){0}, true,
                                           &reader, &result);
                assert(result.status == KI_COMBAT_VM_RETURNED);
                bool cue = !ultra && !(mask & (1u << (1 - loser)));
                assert(sounds.count == 1u + cue);
                if (cue) {
                    assert(sounds.events[0].source == 0x88006f8c && sounds.events[0].value == 5384);
                }
                assert(sounds.events[cue].source == 0x88006fa4 && sounds.events[cue].value == 3);
                assert(c->announcer.suppression == (cue ? 80 : 82));
                assert(sounds.events[cue].suppression == c->announcer.suppression);
                assert(c->finishing.result_owner == loser + 8 && c->finishing.result_ticks == 240);
            }
        }
    }
}

static void cinematic_sector_rate(void) {
    static const unsigned rates[] = {208, 255, 256, 320};
    for (unsigned i = 0; i < sizeof rates / sizeof *rates; ++i) {
        KiGame game;
        assert(ki_game_reset_players(&game, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
        KiFighter *winner = &game.simulation.fighters[1];
        unsigned chunk = i < 2 ? 30 : 60;
        winner->motion_rate = rates[i];
        winner->script_rate = game.simulation.fighters[0].motion_rate = i < 2 ? 320 : 208;
        assert(cinematic_load(&game.combat, &game.simulation, 1, 0));
        KiCinematicState *stream = &game.combat.finishing.cinematic[1];
        assert(stream->first && stream->rate == chunk);
        unsigned start = stream->sector;
        winner->motion_rate = winner->script_rate;
        /* Captured fast victory transfers four full chunks and a six-sector tail. */
        assert(stream->remaining == 246);
        for (unsigned done = 0; done < 240; done += chunk) {
            cinematic_advance(&game.combat, &game.simulation, 1);
            assert(!stream->first && stream->sector == start + done + chunk);
            assert(stream->remaining == 246 - done - chunk);
        }
        cinematic_advance(&game.combat, &game.simulation, 1);
        assert(stream->sector == start + 246 && !stream->remaining);
    }
}

static void timeout_publication(void) {
    for (unsigned winner = 0; winner <= 2; ++winner) {
        for (unsigned ultra = 0; ultra <= 1; ++ultra) {
            KiGame game;
            assert(ki_game_reset_players(&game, KI_CHARACTER_COMBO, KI_CHARACTER_JAGO, 0));
            KiCombatRuntime *runtime = &game.combat;
            runtime->round_loser = 1;
            runtime->round_6229 = 111;
            runtime->round_ticks = 19;
            runtime->announcer.suppression = 70;
            runtime->announcer.ultra_mode = ultra;
            TimeoutProbe probe = {runtime, winner == 1 ? 0u : 1u, 0};
            assert(
                ki_combat_begin_timeout(runtime, &game.simulation, winner, timeout_sound, &probe));
            assert(probe.calls == 2 - ultra);
            assert(runtime->finishing.result_owner == 8 + probe.loser &&
                   runtime->finishing.result_ticks == 240);
            assert(runtime->finishing.cinematic[1 - probe.loser].index == (winner == 2 ? 9u : 0u));
            assert(runtime->result_mode ==
                   (winner == 2 ? KI_RESULT_TIMEOUT_DRAW : KI_RESULT_TIMEOUT));
            KiCombatRuntime before = *runtime;
            assert(
                !ki_combat_begin_timeout(runtime, &game.simulation, winner, timeout_sound, &probe));
            assert(!memcmp(runtime, &before, sizeof before));
        }
    }
}

typedef struct {
    KiArcadeAi *driver;
    KiGame *game;
    unsigned count;
} ReadySoundProbe;

static void ready_sound(void *context, const KiSoundEvent *event) {
    ReadySoundProbe *probe = context;
    assert(probe->game->simulation.tick == 1 && probe->driver->frame_clock == 1);
    assert(event->value == probe->count && event->side == (probe->count & 1));
    ++probe->count;
}

static void ready_publication(void) {
    static KiArcadeAiTrial trial;
    static KiGame game;
    KiArcadeAi driver = {0};
    ReadySoundProbe probe = {&driver, &game, 0};
    trial.game.simulation.tick = 1;
    trial.ai.frame_clock = 1;
    for (unsigned i = 0; i < KI_AI_FRAME_SOUNDS + 2; i++) {
        KiSoundEvent sound = {.value = i, .side = i & 1};
        ki_arcade_ai_trial_sound(&trial, &sound);
    }
    assert(trial.sound_count > KI_AI_FRAME_SOUNDS);
    assert(!ki_arcade_ai_publish_ready(&driver, &game, ready_sound, &probe, &trial));
    assert(!probe.count && !driver.frame_clock && !game.simulation.tick);
    trial.sound_count = 0;
    for (unsigned i = 0; i < KI_AI_FRAME_SOUNDS; i++) {
        KiSoundEvent sound = {.value = i, .side = i & 1};
        ki_arcade_ai_trial_sound(&trial, &sound);
    }
    assert(ki_arcade_ai_publish_ready(&driver, &game, ready_sound, &probe, &trial));
    assert(!ki_arcade_ai_publish_ready(&driver, &game, ready_sound, &probe, &trial));
    assert(probe.count == KI_AI_FRAME_SOUNDS);
    trial.game.simulation.tick = 2;
    trial.ai.frame_clock = 2;
    trial.sound_count = 0;
    assert(ki_arcade_ai_publish_ready(&driver, &game, ready_sound, &probe, &trial));
    assert(probe.count == KI_AI_FRAME_SOUNDS && driver.frame_clock == 2 &&
           game.simulation.tick == 2);
}

/* Inactive projected buffers can hold valid old geometry after restoration.
 * A borrowed scratch area, by contrast, may hold completely unrelated data. */
static void flat_publication(void) {
    static KiArcadeAiTrial trial;
    static KiGame game, expected, restored;
    static uint8_t wire[94912], reference[94912];
    KiArcadeAi driver = {0};
    KiTickInput input = {0};
    assert(ki_game_reset_players(&game, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 2));
    game.simulation.stage = KI1_STAGE_CASTLE_INTERIOR;
    game.projected_scene.initialized = 1;
    game.projected_scene.world[0][0] = 18.0f;
    game.projected_scene6.world[0][1] = 2.0f;
    game.projected_scene7.world[0][2] = 6.0f;
    game.projected_scene8.world[0][0] = 9.0f;
    memset(&trial.game, 0xa5, sizeof trial.game);
    ki_arcade_ai_copy_flat(&trial.game, &game);
    memcpy(&expected, &game, sizeof game);
    ++trial.game.simulation.tick;
    ++expected.simulation.tick;
    ++trial.game.match_clock;
    ++expected.match_clock;
    trial.ai.frame_clock = 1;
    assert(ki_arcade_ai_publish_flat(&driver, &game, &input, NULL, NULL, &trial));
    assert(!ki_arcade_ai_publish_flat(&driver, &game, &input, NULL, NULL, &trial));
    assert(!memcmp(&game, &expected, sizeof game));
    assert(ki_game_save(&game, wire, sizeof wire) == sizeof wire);
    assert(ki_game_save(&expected, reference, sizeof reference) == sizeof wire);
    assert(!memcmp(wire, reference, sizeof wire));
    assert(ki_game_load(&restored, wire, sizeof wire));
    assert(ki_game_save(&restored, wire, sizeof wire) == sizeof wire);
    assert(!memcmp(wire, reference, sizeof wire));
    input.tick = game.simulation.tick;
    ++trial.game.simulation.tick;
    ++trial.ai.frame_clock;
    for (unsigned stage = KI1_STAGE_CASTLE_ROOFTOP; stage <= KI1_STAGE_SKY_PLATFORM; ++stage) {
        game.simulation.stage = trial.game.simulation.stage = stage;
        assert(!ki_arcade_ai_publish_flat(&driver, &game, &input, NULL, NULL, &trial));
        assert(driver.frame_clock == 1 && game.simulation.tick == 1);
    }
}

int main(int argc, char **argv) {
    ready_publication();
    cinematic_sector_rate();
    timeout_publication();
    defeat_announcer();
    signed_redirects();
    assert(argc == 5);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank && fread(bank, 1, KI_FX_BYTES, f) == KI_FX_BYTES && !fclose(f));
    FILE *scene = fopen(argv[2], "rb");
    assert(scene);
    uint8_t *bundle = malloc(523264);
    assert(bundle && fread(bundle, 1, 523264, scene) == 523264 && fgetc(scene) == EOF &&
           !fclose(scene));
    KiProjectedAsset asset;
    assert(ki_projected_asset_open(&asset, bundle, 523264, 6) &&
           ki_projected_scene6_boot(&castle_rooftop_seed, &asset));
    free(bundle);
    scene = fopen(argv[3], "rb");
    assert(scene);
    bundle = malloc(748544);
    assert(bundle && fread(bundle, 1, 748544, scene) == 748544 && fgetc(scene) == EOF &&
           !fclose(scene));
    assert(ki_projected_asset_open(&asset, bundle, 748544, 8) &&
           ki_projected_scene8_boot(&desert_rooftop_seed, &asset));
    free(bundle);
    flat_publication();
    FILE *hud = fopen(argv[4], "rb");
    assert(hud);
    uint8_t header[16];
    assert(fread(header, 1, 16, hud) == 16 && !memcmp(header, "KIHU", 4) && header[7] == 2);
    assert(fread(hud74_be, 1, 256, hud) == 256 && !fclose(hud));
    KiGame g;
    assert(ki_game_reset_players(&g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 2));
    g.simulation.stage = 0; /* Explicit Boxing Gym choice; reset defaults to Mountain Temple. */
    FILE *trace = tmpfile();
    assert(trace);
    KiArcadeAi e;
    if (!ki_arcade_ai_init(&e, &g, trace)) {
        rewind(trace);
        int c;
        while ((c = fgetc(trace)) != EOF) {
            fputc(c, stderr);
        }
        fprintf(stderr, "reset tick=%u stage=%u depth=%d/%d mask=%u\n", g.simulation.tick,
                g.simulation.stage, g.simulation.fighters[0].depth_q8,
                g.simulation.fighters[1].depth_q8, g.combat.cpu_mask);
        assert(0);
    }
    unsigned previous = 0, changes = 0, repeats = 0, queued = 0, matched = 0, contacts = 0,
             human_hits = 0, cpu_hits = 0, jumps = 0, crouches = 0, moves = 0, last_serial = 0,
             bar_transitions = 0;
    uint32_t last_word = 0;
    unsigned prior_actions = 0, starts = 0;
    for (unsigned t = 0; t < 1800; ++t) {
        unsigned held = human(t);
        KiTickInput in = {
            .tick = g.simulation.tick, .held = {held, 0}, .pressed = {held & ~previous, 0}};
        previous = held;
        unsigned oldbar = g.combat.vitals[0].second_bar;
        unsigned cursor = g.combat.input.cursor, count = g.combat.input.count;
        int32_t x = g.simulation.fighters[0].x_q8;
        bool ok = ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL);
        if (!ok) {
            fprintf(stderr,
                    "EXPERIMENT first stop t=%u source=%08x read=%08x event=%u stage=%u raw=%08x "
                    "action=%u pc=%08x life=%u/%u\n",
                    t, e.source_pc, e.read_address, e.last_decision.event, e.last_decision.stage,
                    word(e.published + 4), e.native_action, e.script, g.combat.vitals[0].life_q8,
                    g.combat.vitals[1].life_q8);
            assert(ok);
        }
        assert(g.combat.input.count == (count < 256 ? count + 1 : 256) &&
               g.combat.input.cursor == ((cursor + 1) & 255));
        assert(g.combat.input.samples[0][cursor] == word(e.published) &&
               g.combat.input.samples[1][cursor] == word(e.published + 4));
        uint32_t w = word(e.published + 4);
        changes += w != last_word;
        repeats += w && w == last_word;
        last_word = w;
        queued += e.queued_BF != 0;
        matched += e.queued_BF && !e.after_BF && e.native_action == e.queued_BF;
        bar_transitions += oldbar != g.combat.vitals[0].second_bar;
        moves += g.simulation.fighters[0].x_q8 != x;
        jumps += g.simulation.fighters[0].airborne;
        crouches += g.simulation.fighters[0].crouching;
        if (g.combat.hit_event.serial != last_serial) {
            ++contacts;
            human_hits += g.combat.hit_event.attacker == 0;
            cpu_hits += g.combat.hit_event.attacker == 1;
            last_serial = g.combat.hit_event.serial;
        }
        if (g.combat.players[1].active && !prior_actions) {
            ++starts;
        }
        prior_actions = g.combat.players[1].active;
    }
    fprintf(stderr,
            "EXPERIMENT ticks=%u calls=%u draws=%u changes=%u repeats=%u queued=%u contacts=%u "
            "starts=%u moves=%u jumps=%u crouches=%u life=%u/%u\n",
            e.ticks, e.calls, e.draws, changes, repeats, queued, contacts, starts, moves, jumps,
            crouches, g.combat.vitals[0].life_q8, g.combat.vitals[1].life_q8);
    fprintf(stderr, "Native BFmatched=%u human_hits=%u cpu_hits=%u bar_transitions=%u\n", matched,
            human_hits, cpu_hits, bar_transitions);
    assert(queued && matched == queued && human_hits && cpu_hits && bar_transitions);
    assert(e.calls == 1800 && e.ticks == 1800 && changes && starts && moves && jumps && crouches &&
           contacts);
    /* Defined routine failures pause before sampling/AI/native physics. */
    for (unsigned kind = 0; kind < 8; ++kind) {
        KiGame invalid;
        assert(ki_game_reset_players(&invalid, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 2));
        invalid.simulation.stage = 0;
        KiArcadeAi test;
        assert(ki_arcade_ai_init(&test, &invalid, trace));
        KiTickInput in = {.tick = invalid.simulation.tick};
        if (kind == 0) {
            invalid.simulation.stage = 1;
        }
        if (kind == 1) {
            invalid.simulation.fighters[1].depth_q8++;
        }
        if (kind == 2) {
            invalid.simulation.fighters[1].character = KI_CHARACTER_EYEDOL;
        }
        if (kind == 3) {
            invalid.combat.cpu_mask = 3;
        }
        if (kind == 4) {
            in.tick++;
        }
        if (kind == 5) {
            in.held[0] = 1024;
        }
        if (kind == 6) {
            invalid.simulation.fighters[0].facing = 0;
        }
        if (kind == 7) {
            invalid.combat.players[0].error = 0x8804ffff;
        }
        KiGame before = invalid;
        assert(!ki_arcade_ai_step(&test, &invalid, bank, &in, NULL, NULL));
        assert(test.stopped && test.stop_reason && !test.calls && !test.draws &&
               !memcmp(&invalid, &before, sizeof before));
        KiArcadeAi latched = test;
        assert(!ki_arcade_ai_step(&test, &invalid, bank, &in, NULL, NULL));
        assert(!memcmp(&test, &latched, sizeof test) && !memcmp(&invalid, &before, sizeof before));
    }
    /* Reached original timed-dispatch stop, not an invented zero or custom action. */
    KiGame bad;
    assert(ki_game_reset_players(&bad, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 2));
    bad.simulation.stage = 0;
    KiArcadeAi failed;
    assert(ki_arcade_ai_init(&failed, &bad, trace));
    bad.cpu_ai_state.records[1].bytes[4] = 255;
    bad.cpu_ai_state.records[1].bytes[5] = 1;
    bad.combat.ai_actors[1].hint.cooldown = 2;
    KiCommandHistory history = bad.combat.input;
    KiTickInput no_input = {0};
    assert(!ki_arcade_ai_step(&failed, &bad, bank, &no_input, NULL, NULL));
    assert(failed.stopped && failed.calls == 1 && !failed.ticks &&
           failed.last_decision.event == KI_CPU_AI_ENGINE_UNSUPPORTED && failed.source_pc &&
           !memcmp(&history, &bad.combat.input, sizeof history));
    KiGame partial = bad;
    KiArcadeAi saved = failed;
    assert(!ki_arcade_ai_step(&failed, &bad, bank, &no_input, NULL, NULL));
    assert(!memcmp(&partial, &bad, sizeof bad) && !memcmp(&saved, &failed, sizeof saved));
    fprintf(stderr, "Expected engine stop=%08x read=%08x reason=%s\n", failed.source_pc,
            failed.read_address, failed.stop_reason);
    glacius(bank, trace);
    spinal_canaries(bank, trace);
    spinal(bank, trace);
    cinder(bank, trace);
    eyedol(bank, trace);
    eyedol_hud_phase(bank, trace);
    session_quiet(bank, trace);
    arcade_speed(bank, trace);
    castle_measurement();
    arcade_timing(bank, trace);
    arcade_ready_flat(bank, trace);
    arcade_ready_bats(bank, trace);
    opponent_jitter_store();
    copied_riptor_velocity();
    copied_sprite_scale();
    interrupted_indexed_stores();
    palette_halfword_neighbors();
    bat_priority_alias();
    bat_selection_counter();
    castle_reaction_height();
    airborne_hit_velocity();
    scripted_half_velocity();
    bat_selection_expiry();
    arcade_adapter(bank, trace);
    arcade_projectile_hints(bank, trace);
    arcade_idle(bank);
    idle_glow(bank);
    scripted_jump_side();
    arcade_ambient(bank);
    rooftop_render_order();
    rooftop_extra_pass(bank);
    arcade_projectile_draws(bank);
    arcade_groups(bank);
    arcade_action_clock(bank, trace);
    shake_clock(bank);
    emitter_draws(bank);
    knockdown_glow();
    arcade_special_damage();
    contact_draw();
    protected_contacts();
    freeze_transfer();
    arcade_hit_freeze(bank, trace);
    arcade_other_slots(bank, trace);
    arcade_landing_branch();
    arcade_crouch_order();
    arcade_trail(bank, trace);
    arcade_palette_window(bank, trace);
    arcade_spinal_pair(bank, trace);
    fclose(trace);
    free(bank);
    puts("ARCADE_AI_PASS recovered_engine native_combat "
         "human_movement_crouch_jump_contact provisional_clock");
    return 0;
}
