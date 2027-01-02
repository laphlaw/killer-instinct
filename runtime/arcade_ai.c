/* Runs arcade CPU bouts against the native game state and emits diagnostic traces. */
#include "arcade_ai.h"
#include "runtime/clock_copy.h"
#include "session.h"
#include "arcade_sound.h"
#include "core/ai/cpu_ai_lifecycle.h"
#include "core/ai/cpu_ai_data.h"
#include "core/platform_policy.h"
#include "core/combat/work.h"
#include "core/stages.h"
#include <inttypes.h>
#include <string.h>

/* The arcade's F5E2 gate at 03e28 silences attract fights. Scored two-CPU
 * diagnostics keep their sound independently of the player's choice. */
#ifndef KI_ARCADE_AI_MUTES_ATTRACT
#define KI_ARCADE_AI_MUTES_ATTRACT 1
#endif

static bool mute_demo(const KiArcadeAi *s, const KiGame *g) {
    return KI_ARCADE_AI_MUTES_ATTRACT && s->attract_profile &&
           !(g->combat.bug_fixes & KI_BUG_FIX_DEMO_SOUNDS);
}

typedef struct {
    KiArcadeAi *experiment;
    const KiGame *game;
    uint64_t hud74_first_word;
    bool hud74_first_available, provisional;
} ExperimentPolicyInput;

static bool arcade_palette_byte(const ExperimentPolicyInput *input, uint32_t address,
                                uint8_t *value) {
    if (!input->experiment->arcade_profile || address >= 8u || !input->hud74_first_available) {
        return false;
    }
    *value = address == 1u ? input->game->palette_commands.scratch_01
                           : (uint8_t)(input->hud74_first_word >> (8u * address));
    return true;
}

static bool capture_hud74_word(void *context, uint32_t address, uint64_t *value) {
    ExperimentPolicyInput *input = context;
    KiArcadeAi *s = input->experiment;
    if (!s->read_hud74 || !s->read_hud74(s->hud74_context, address, value)) {
        return false;
    }
    if (address == 0x88094b00u) {
        input->hud74_first_word = *value;
        input->hud74_first_available = true;
    }
    return true;
}

static bool experiment_policy_read(void *context, uint32_t source, uint32_t address,
                                   uint8_t *value) {
    ExperimentPolicyInput *input = context;
    KiArcadeAi *s = input->experiment;
    if (address != 1u && arcade_palette_byte(input, address, value)) {
        fprintf(s->trace,
                "ARCADE_AI INPUT tick=%" PRIu32 " source=%08" PRIx32 " address=%08" PRIx32
                " value=%02x"
                " qualification=CAPTURED_HUD74_FIRST_SD phase=EXPERIMENTAL_POST_HUD74"
                " original_Count_display_schedule=UNQUALIFIED\n",
                input->game->simulation.tick, source, address, *value);
        return true;
    }
    if (s->read_hud74 && address == 1u &&
        (s->arcade_profile || (s->config.cpu_character == KI_CHARACTER_EYEDOL &&
                               (source == 0x8800f29cu || source == 0x8800f368u)))) {
        *value = input->game->palette_commands.scratch_01;
        fprintf(s->trace,
                "ARCADE_AI INPUT tick=%" PRIu32 " source=%08" PRIx32 " address=00000001 value=%02x"
                " qualification=CANONICAL_MODELED_POST_HUD74 phase=EXPERIMENTAL_POST_HUD74"
                " original_Count_display_schedule=UNQUALIFIED\n",
                input->game->simulation.tick, source, *value);
        return true;
    }
    /* First offer the strict reached provider exactly once. Its failure does
     * not qualify any palette value. Immutable program bytes stay canonical. */
    bool available =
        address == 1
            ? (s->read_castle_rooftop_logical1 &&
               s->read_castle_rooftop_logical1(s->castle_rooftop_logical1_context, address, value))
            : ki_cpu_ai_data_read_byte(NULL, address, value);
    if (available) {
        return true;
    }
    if (source != 0x8800f368u || address != 1u) {
        return false;
    }
    /* Original F368..F380 is identical for every U8 value: both BNE edges
     * converge before category1/cooldown0, without RNG or intervening stores.
     * This explicit functional quotient is NOT a recovered palette read and
     * does not apply to decision-sensitive F29C or any other address/consumer. */
    *value = 0;
    fprintf(s->trace,
            "ARCADE_AI INPUT tick=%" PRIu32
            " source=8800f368 address=00000001 value=00 qualification=VALUE_INDEPENDENT_F368"
            " palette_owner=UNAVAILABLE representative=EXPLICIT_FUNCTIONAL_EQUIVALENCE\n",
            input->game->simulation.tick);
    return true;
}

static bool arcade_logical_read(void *context, uint32_t address, uint8_t *value) {
    ExperimentPolicyInput *input = context;
    if (!arcade_palette_byte(input, address, value)) {
        return false;
    }
    if (!input->provisional && address != 1u) {
        fprintf(input->experiment->trace,
                "ARCADE_AI INPUT tick=%" PRIu32 " source=VM_BYTE address=%08" PRIx32 " value=%02x"
                " qualification=CAPTURED_HUD74_FIRST_SD phase=EXPERIMENTAL_POST_HUD74"
                " original_Count_display_schedule=UNQUALIFIED\n",
                input->game->simulation.tick, address, *value);
    }
    return true;
}

static unsigned arcade_cpu_side(const KiArcadeAi *s) {
    return !s->arcade_human_on_right;
}

static bool eyedol_native_group(void *context, unsigned slot, uint8_t *value) {
    ExperimentPolicyInput *input = context;
    if ((slot >= 2 ||
         (!input->experiment->attract_profile && slot != arcade_cpu_side(input->experiment))) ||
        (!input->experiment->arcade_profile &&
         input->game->simulation.fighters[slot].character != KI_CHARACTER_EYEDOL)) {
        return false;
    }
    uint32_t group = input->game->combat.players[slot].group;
    *value = (uint8_t)group; /* EFC4 LBU observes only low8; full owner retained. */
    if (input->provisional) {
        return true;
    }
    fprintf(input->experiment->trace,
            "ARCADE_AI INPUT tick=%" PRIu32 " slot=%u source=8800efc4 group=%08" PRIx32 " low8=%02x"
            " group34=NATIVE_COMBAT_PRE_AI_LOW8 original_full_phase=UNQUALIFIED\n",
            input->game->simulation.tick, slot, group, *value);
    return true;
}

const KiArcadeAiConfig ki_arcade_ai_sabrewulf_config = {KI_CHARACTER_SABREWULF,
                                                        KI1_STAGE_BOXING_GYM, 13};
const KiArcadeAiConfig ki_arcade_ai_glacius_config = {KI_CHARACTER_GLACIUS,
                                                      KI1_STAGE_MOUNTAIN_TEMPLE, 13};
const KiArcadeAiConfig ki_arcade_ai_spinal_config = {KI_CHARACTER_SPINAL, KI1_STAGE_CASTLE_ROOFTOP,
                                                     50};
const KiArcadeAiConfig ki_arcade_ai_cinder_config = {KI_CHARACTER_CINDER, KI1_STAGE_DESERT_ROOFTOP,
                                                     13};
const KiArcadeAiConfig ki_arcade_ai_eyedol_config = {KI_CHARACTER_EYEDOL, KI1_STAGE_LAVA_BRIDGE,
                                                     50};

const char *ki_arcade_ai_cpu_name(const KiArcadeAi *s) {
    static const char *const names[KI_CHARACTER_COUNT] = {
        "TJ",      "Fulgore", "Sabrewulf", "Jago",   "Orchid", "Thunder",
        "Glacius", "Cinder",  "Riptor",    "Spinal", "Eyedol"};
    if (s && s->arcade_profile && s->config.cpu_character < KI_CHARACTER_COUNT) {
        return names[s->config.cpu_character];
    }
    if (s && s->config.cpu_character == KI_CHARACTER_SABREWULF) {
        return "Sabrewulf";
    }
    if (s && s->config.cpu_character == KI_CHARACTER_GLACIUS) {
        return "Glacius";
    }
    if (s && s->config.cpu_character == KI_CHARACTER_SPINAL) {
        return "Spinal";
    }
    if (s && s->config.cpu_character == KI_CHARACTER_CINDER) {
        return "Cinder";
    }
    if (s && s->config.cpu_character == KI_CHARACTER_EYEDOL) {
        return "Eyedol";
    }
    return "unsupported";
}

static bool supported_config(const KiArcadeAiConfig *c) {
    return c &&
           ((c->effective_level == 50 &&
             ((c->cpu_character == KI_CHARACTER_SPINAL && c->stage == KI1_STAGE_CASTLE_ROOFTOP) ||
              (c->cpu_character == KI_CHARACTER_EYEDOL && c->stage == KI1_STAGE_LAVA_BRIDGE))) ||
            (c->effective_level == 13 &&
             ((c->cpu_character == KI_CHARACTER_SABREWULF && c->stage == KI1_STAGE_BOXING_GYM) ||
              (c->cpu_character == KI_CHARACTER_GLACIUS && c->stage == KI1_STAGE_MOUNTAIN_TEMPLE) ||
              (c->cpu_character == KI_CHARACTER_CINDER && c->stage == KI1_STAGE_DESERT_ROOFTOP))));
}

void ki_arcade_ai_bind_castle_rooftop_logical1(KiArcadeAi *s, KiCpuAiVmReadByte read,
                                               void *context) {
    ki_arcade_ai_bind_projected_logical1(s, read, context);
}

void ki_arcade_ai_bind_projected_logical1(KiArcadeAi *s, KiCpuAiVmReadByte read, void *context) {
    if (!s) {
        return;
    }
    s->read_castle_rooftop_logical1 = read;
    s->castle_rooftop_logical1_context = context;
}

bool ki_arcade_ai_bind_hud74_phase(KiArcadeAi *s, KiPaletteRead64 reader, void *context) {
    if (!s || !s->initialized || s->config.cpu_character != KI_CHARACTER_EYEDOL ||
        s->config.stage != KI1_STAGE_LAVA_BRIDGE) {
        return false;
    }
    s->read_hud74 = reader;
    s->hud74_context = reader ? context : NULL;
    fprintf(s->trace,
            "ARCADE_AI BIND phase=EXPERIMENTAL_POST_HUD74 enabled=%u"
            " original_postHUD_AI_boundary=880013c0 original_Count_display_schedule=UNQUALIFIED\n",
            reader != NULL);
    return true;
}

static bool projected_config(const KiArcadeAiConfig *c) {
    return c->stage == KI1_STAGE_CASTLE_ROOFTOP || c->stage == KI1_STAGE_CHICAGO_ROOFTOP ||
           c->stage == KI1_STAGE_DESERT_ROOFTOP;
}

static int32_t signed_word(uint32_t v) {
    return v <= INT32_MAX ? (int32_t)v : -1 - (int32_t)(UINT32_MAX - v);
}

static uint32_t word(const uint8_t *b) {
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static void put32(uint8_t *b, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        b[i] = (uint8_t)(v >> (i * 8));
    }
}

/* Same explicit native -> original bit permutation already checked by raw_step.
 * Keep opposing held directions and all attack/up taps at the raw boundary. */
static uint16_t physical(unsigned v) {
    return (uint16_t)(((v >> 4) & 63u) | (v & 4 ? 64u : 0u) | (v & 8 ? 128u : 0u) |
                      (v & 1 ? 256u : 0u) | (v & 2 ? 512u : 0u));
}

static bool fixed_domain_mask(const KiGame *g, const KiArcadeAiConfig *config, unsigned mask) {
    if (!supported_config(config) || !g) {
        return false;
    }
    bool spinal = config->cpu_character == KI_CHARACTER_SPINAL;
    bool identity = g->simulation.fighters[1].character == config->cpu_character &&
                    !g->combat.commands[1].morph_character;
    if (spinal && g->simulation.fighters[1].character == KI_CHARACTER_COMBO &&
        g->combat.commands[1].morph_character == 3 && g->combat.commands[1].morph_palette == 13 &&
        g->combat.commands[1].body_palette == (g->combat.commands[0].body_palette | 128u)) {
        identity = true; /* Source53: only the actual human TJ target and saved Spinal. */
    }
    return supported_config(config) && g && g->simulation.stage == config->stage &&
           g->simulation.fighters[0].character == KI_CHARACTER_COMBO && identity && mask == 2 &&
           (projected_config(config) ||
            g->simulation.fighters[0].depth_q8 == g->simulation.fighters[1].depth_q8) &&
           (g->simulation.fighters[0].facing == 1 || g->simulation.fighters[0].facing == -1) &&
           (g->simulation.fighters[1].facing == 1 || g->simulation.fighters[1].facing == -1) &&
           !g->combat.commands[0].morph_character;
}

static bool fixed_domain(const KiGame *g, const KiArcadeAiConfig *config) {
    return fixed_domain_mask(g, config, g ? g->combat.cpu_mask : 0);
}

static bool arcade_scene(const KiGame *g) {
    switch (g->simulation.stage) {
    case KI1_STAGE_CANYON:
        return g->layered_scene.initialized && g->canyon_scene.initialized;
    case KI1_STAGE_COLISEUM:
        return g->layered_scene.initialized;
    case KI1_STAGE_CASTLE_ROOFTOP:
        return g->projected_scene6.initialized;
    case KI1_STAGE_CHICAGO_ROOFTOP:
        return g->projected_scene7.initialized;
    case KI1_STAGE_DESERT_ROOFTOP:
        return g->projected_scene8.initialized;
    default:
        return true;
    }
}

static bool arcade_domain_mask(const KiArcadeAi *s, const KiGame *g, unsigned mask) {
    if (!s->arcade_run || !g || !ki_arcade_ai_stage_supported(s->config.stage) ||
        g->simulation.stage != s->config.stage ||
        mask != (s->attract_profile ? 3u : 1u << arcade_cpu_side(s)) ||
        s->arcade_human_character >= KI_CHARACTER_COUNT ||
        s->config.cpu_character >= KI_CHARACTER_COUNT || !s->read_hud74) {
        return false;
    }
    unsigned cpu = arcade_cpu_side(s);
    unsigned identities[2];
    identities[cpu] = s->config.cpu_character;
    identities[cpu ^ 1] = s->arcade_human_character;
    for (unsigned p = 0; p < 2; ++p) {
        const KiFighter *fighter = &g->simulation.fighters[p];
        const KiActorCommands *command = &g->combat.commands[p];
        if (fighter->facing != 1 && fighter->facing != -1) {
            return false;
        }
        if (!command->morph_character) {
            if (fighter->character != identities[p]) {
                return false;
            }
            if (identities[0] == KI_CHARACTER_SPINAL && identities[1] == KI_CHARACTER_SPINAL &&
                command->body_palette != s->arcade_palette[p]) {
                return false;
            }
        } else {
            if (identities[p] != KI_CHARACTER_SPINAL || command->morph_character != 3 ||
                command->morph_palette != s->arcade_palette[p] ||
                fighter->character != identities[1 - p]) {
                return false;
            }
            if (identities[1 - p] == KI_CHARACTER_SPINAL) {
                /* Source53 copies the opponent's CURRENT palette once. Both
                 * Spinals may morph, then restore in either order; a retained
                 * copy need not equal the opponent's later palette. With the
                 * captured savedBD domain, either initial palette is a valid
                 * copy, including a copy of an already morphed opponent. */
                if (command->body_palette != (s->arcade_palette[0] | 128u) &&
                    command->body_palette != (s->arcade_palette[1] | 128u)) {
                    return false;
                }
            } else if (g->combat.commands[1 - p].morph_character ||
                       command->body_palette != (g->combat.commands[1 - p].body_palette | 128u)) {
                return false;
            }
        }
    }
    return true;
}

static bool arcade_domain(const KiArcadeAi *s, const KiGame *g) {
    return arcade_domain_mask(s, g, g ? g->combat.cpu_mask : 0);
}

static void axis_copy(const KiArcadeAi *s, const KiGame *g, KiSimulation *axes) {
    const bool mirrored = projected_config(&s->config);
    if (KI_COPY_AXIS_COORDINATES) {
        /* The flat axis leaf reads stage and these four coordinates. Its
         * three retained results are seeded below. Avoid copying the world,
         * camera, and prior fighter state through a small data cache. */
        if (!mirrored) {
            for (unsigned p = 0; p < 2; ++p) {
                axes->fighters[p].x_q8 = g->simulation.fighters[p].x_q8;
                axes->fighters[p].depth_q8 = g->simulation.fighters[p].depth_q8;
            }
        }
    } else {
        *axes = g->simulation;
    }
    axes->stage = KI1_STAGE_BOXING_GYM; /* Call-local source math only; never canonical stage. */
    axes->separation_distance_q8 = s->retained_distance;
    axes->axis_x = s->axis_x;
    axes->axis_z = s->axis_z;
    if (mirrored) {
        for (unsigned p = 0; p < 2; ++p) {
            axes->fighters[p].x_q8 = signed_word(0u - (uint32_t)g->simulation.fighters[p].x_q8);
            /* Flat kernel adds68608 before CVT.S: reconstruct exact source raw08,
             * not a shifted float domain whose subtraction only looks equivalent. */
            axes->fighters[p].depth_q8 =
                signed_word(0u - (uint32_t)g->simulation.fighters[p].depth_q8 - 68608u);
        }
    }
}

static void publish_axes(KiArcadeAi *s, KiGame *g, const KiSimulation *axes) {
    s->retained_distance = axes->separation_distance_q8;
    s->axis_x = axes->axis_x;
    s->axis_z = axes->axis_z;
    g->simulation.separation_distance_q8 = s->retained_distance;
    bool mirror = projected_config(&s->config);
    g->simulation.axis_x = mirror ? signed_word(0u - (uint32_t)s->axis_x) : s->axis_x;
    g->simulation.axis_z = mirror ? signed_word(0u - (uint32_t)s->axis_z) : s->axis_z;
}

static bool stop(KiArcadeAi *s, const char *reason, uint32_t pc, uint32_t read) {
    s->stopped = true;
    s->source_pc = pc;
    s->read_address = read;
    s->stop_reason = reason;
    fprintf(s->trace ? s->trace : stderr,
            "ARCADE_AI STOP reason=%s cpu=%s source=%08" PRIx32 " read=%08" PRIx32
            " calls=%u ticks=%u draws=%u clock=PROVISIONAL_NATIVE_MODEL no_fallback\n",
            reason, ki_arcade_ai_cpu_name(s), pc, read, s->calls, s->ticks, s->draws);
    fflush(s->trace ? s->trace : stderr);
    return false;
}

/* Original source mix, supplied NON-ORIGINAL clock model. This is deliberately
 * the legacy conditioned callback: it is not the checked Count provider. */
/* Damage reads Count without advancing the shared RNG. This is still the
 * experimental clock at the most recent draw, not a cycle prediction. */
static uint32_t experimental_damage_count(void *u, unsigned victim, unsigned range) {
    (void)victim;
    (void)range;
    return ((const KiArcadeAi *)u)->experimental_count;
}

static uint32_t experimental_random(void *u) {
    KiArcadeAi *s = u;
    s->experimental_count += 0x12345u;
    ++s->draws;
    uint32_t before = s->rng_state;
    uint32_t value = ki_cpu_ai_random_advance(&s->rng_state, s->experimental_count);
    fprintf(s->trace,
            "ARCADE_AI DRAW role=recovered_decision draw=%u "
            "modeled_count=%08" PRIx32 " old=%08" PRIx32 " result=%08" PRIx32
            " provenance=PROVISIONAL_DRAW_STRIDE_12345 originalCount=UNQUALIFIED\n",
            s->draws, s->experimental_count, before, value);
    return value;
}

bool ki_arcade_ai_init(KiArcadeAi *s, KiGame *g, FILE *trace) {
    return ki_arcade_ai_init_config(s, g, &ki_arcade_ai_sabrewulf_config, trace);
}

bool ki_arcade_ai_init_config(KiArcadeAi *s, KiGame *g, const KiArcadeAiConfig *config,
                              FILE *trace) {
    if (!s) {
        return false;
    }
    KiArcadeAiConfig selected = config ? *config : (KiArcadeAiConfig){0};
    bool supplied = config != NULL;
    memset(s, 0, sizeof *s);
    s->trace = trace ? trace : stderr;
    s->config = selected;
    config = supplied ? &s->config : NULL;
    if (!supported_config(config)) {
        return stop(s, "unsupported_matchup_config", 0, 0);
    }
    if (!g || g->simulation.tick || g->simulation.stage != config->stage ||
        g->simulation.fighters[0].character != KI_CHARACTER_COMBO ||
        g->simulation.fighters[1].character != config->cpu_character) {
        return stop(s, "fixed_reset_domain", 0, 0);
    }
    /* Explicit native experiment ownership, not original CPU-enable/lifecycle. */
    if (!fixed_domain_mask(g, config, 2)) {
        return stop(s, "fixed_reset_domain", 0, 0);
    }
    KiSimulation axes;
    bool published = false;
    axis_copy(s, g, &axes);
    /* Same typed projection as the production raw feed: original1A1E8 reads
     * X/Z, no stage; admitted0/3 share the proved mapping. Keep Game.stage. */
    if (!ki_simulation_axis_original_flat_published(&axes, &published) || !published) {
        return stop(s, "initial_axis_unavailable", 0x88000854u, 0);
    }
    s->retained_distance = axes.separation_distance_q8;
    s->axis_x = axes.axis_x;
    s->axis_z = axes.axis_z;
    g->combat.cpu_mask = 2;
    ki_cpu_ai_state_reset_projection(&g->cpu_ai_state);
    ki_cpu_ai_hints_initialize(&g->cpu_ai_state.hints, config->effective_level);
    g->cpu_ai_globals.difficulty.effective_level = config->effective_level;
    g->cpu_ai_globals.difficulty.adjustment = 0;
    if (projected_config(config) || config->cpu_character == KI_CHARACTER_EYEDOL) {
        g->cpu_ai_globals.difficulty.special_actor = 0;
    }
    memset(g->cpu_ai_output, 0, sizeof g->cpu_ai_output);
    publish_axes(s, g, &axes);
    s->rng_state = 0x13579bdfu;
    s->experimental_count = 0x40000000u;
    s->initialized = true;
    fprintf(s->trace,
            "ARCADE_AI INIT human=TJ cpu=%s original_id=%u stage=%s level=%u "
            "strategy=RECOVERED_SOURCE_TABLES rng_mix=ORIGINAL seed=PROVISIONAL_13579bdf "
            "clock=PROVISIONAL_DRAW_STRIDE_12345 match=NATIVE_PROVISIONAL combat=NATIVE "
            "logicalAI1=%s full_fidelity=UNACCEPTED no_custom_cpu\n",
            ki_arcade_ai_cpu_name(s), ki_character_original(config->cpu_character),
            config->stage == KI1_STAGE_BOXING_GYM        ? "Gym0"
            : config->stage == KI1_STAGE_MOUNTAIN_TEMPLE ? "Glacius3"
            : config->stage == KI1_STAGE_CASTLE_ROOFTOP  ? "Storm6"
            : config->stage == KI1_STAGE_DESERT_ROOFTOP  ? "Sunset8"
                                                         : "Lava14",
            config->effective_level,
            (projected_config(config) || config->stage == KI1_STAGE_LAVA_BRIDGE)
                ? "EXPLICIT_EXTERNAL_PHASE_INPUT"
                : "CONDITIONAL_LEGACY_ZERO");
    fflush(s->trace);
    return true;
}

void ki_arcade_ai_new_seeded_run(KiArcadeAi *s, uint32_t seed, FILE *trace) {
    if (!s) {
        return;
    }
    memset(s, 0, sizeof *s);
    s->trace = trace ? trace : stderr;
    s->arcade_run = true;
    s->rng_state = seed ? seed : 0x13579bdfu;
    s->experimental_count = 0x40000000u;
    fprintf(s->trace,
            "ARCADE_AI ARCADE_RUN rng_mix=ORIGINAL seed=%08" PRIx32 " seed_source=%s"
            " clock=PROVISIONAL_DRAW_STRIDE_12345 match=NATIVE_PROVISIONAL no_custom_cpu\n",
            s->rng_state, seed ? "SESSION" : "DIAGNOSTIC");
    fflush(s->trace);
}

void ki_arcade_ai_new_run(KiArcadeAi *s, FILE *trace) {
    ki_arcade_ai_new_seeded_run(s, 0, trace);
}

/* 02B8E0 clears 625D. Only the joint F45B/F45C selection sets it. */
static bool selected_pair_speed(void *context, uint8_t *mode) {
    *mode = *(const uint8_t *)context == 3;
    return true;
}

static bool arcade_begin_bout(KiArcadeAi *s, KiGame *g, const KiArcadeAiBout *bout,
                              KiPaletteRead64 reader, void *context, bool endurance,
                              uint8_t speed_ports) {
    if (!s) {
        return false;
    }
    const unsigned human = g && g->combat.cpu_mask == 1;
    const unsigned cpu = human ^ 1;
    if (!s->arcade_run || !g || !bout || !reader || (!endurance && g->simulation.tick) ||
        bout->human_character >= KI_CHARACTER_COUNT || bout->cpu_character >= KI_CHARACTER_COUNT ||
        g->simulation.stage != bout->stage ||
        g->simulation.fighters[human].character != bout->human_character ||
        g->simulation.fighters[cpu].character != bout->cpu_character ||
        g->combat.commands[0].morph_character || g->combat.commands[1].morph_character) {
        return stop(s, "arcade_reset_domain", 0, 0);
    }
    if (!ki_arcade_ai_stage_supported(bout->stage)) {
        return stop(s, "arcade_unsupported_stage", 0x88000854u, 0x88086238u);
    }
    if (!arcade_scene(g)) {
        return stop(s, "arcade_scene_unavailable", 0, 0);
    }
    KiArcadeAi next = *s;
    next.config =
        (KiArcadeAiConfig){bout->cpu_character, bout->stage, bout->difficulty.effective_level};
    next.arcade_profile = true;
    memset(next.trail_ticks, 0, sizeof next.trail_ticks);
    next.arcade_human_character = bout->human_character;
    next.arcade_human_on_right = human;
    next.read_hud74 = reader;
    next.hud74_context = context;
    next.read_castle_rooftop_logical1 = NULL;
    next.castle_rooftop_logical1_context = NULL;
    for (unsigned p = 0; p < 2; ++p) {
        next.arcade_palette[p] = g->combat.commands[p].body_palette;
    }
    if (!arcade_domain_mask(&next, g, 1u << cpu)) {
        return stop(s, "arcade_reset_domain", 0, 0);
    }
    next.retained_distance = next.axis_x = next.axis_z = 0;
    KiSimulation axes;
    bool published = false;
    axis_copy(&next, g, &axes);
    if (!ki_simulation_axis_original_flat_published(&axes, &published) || !published) {
        return stop(s, "initial_axis_unavailable", 0x88000854u, 0);
    }
    if (!endurance && ki_combat_pair_rates_initialize_checked(&g->combat, &g->simulation,
                                                              selected_pair_speed, &speed_ports)
                              .status != KI_COMBAT_PAIR_RATES_COMPLETE) {
        return stop(s, "arcade_pair_rates", 0x8800e568u, 0x8808625du);
    }
    if (!endurance && g->combat.cpu_mask != 3 &&
        (bout->human_character == KI_CHARACTER_SABREWULF ||
         bout->cpu_character == KI_CHARACTER_SABREWULF)) {
        ki_combat_orbit_reset_for_ready(&g->combat, &g->effects);
    }
    g->combat.cpu_mask = 1u << cpu;
    if (endurance) {
        /* Fighter substitution doesn't establish a global reset boundary. */
        ki_cpu_ai_state_reset_projection(&g->cpu_ai_state);
        memset(g->cpu_ai_output, 0, sizeof g->cpu_ai_output);
    } else {
        /* The regular game reset warms Cinder's sparks up to clock 222.
         * Arcade READY starts with empty slots and spawns at clock zero. */
        if (bout->human_character == KI_CHARACTER_CINDER ||
            bout->cpu_character == KI_CHARACTER_CINDER) {
            memset(g->effects.particles, 0, sizeof g->effects.particles);
        }
        next.frame_clock = 0; /* 0294 global reset, not endurance substitution. */
        ki_cpu_ai_reset_owners(&g->cpu_ai_state, &g->cpu_ai_globals, g->cpu_ai_output);
    }
    ki_cpu_ai_hints_initialize(&g->cpu_ai_state.hints, bout->difficulty.effective_level);
    g->cpu_ai_globals.difficulty = bout->difficulty;
    memset(&next.last_decision, 0, sizeof next.last_decision);
    memset(next.sampled, 0, sizeof next.sampled);
    memset(next.published, 0, sizeof next.published);
    next.before_BF = next.queued_BF = next.after_BF = 0;
    next.native_action = next.frame = next.script = 0;
    next.stopped = false;
    next.source_pc = next.read_address = 0;
    next.stop_reason = NULL;
    next.initialized = true;
    *s = next;
    publish_axes(s, g, &axes);
    fprintf(s->trace,
            "ARCADE_AI ARCADE_BOUT human=%u cpu=%s original_id=%u stage=%u"
            " level=%u adjustment=%u special=%08" PRIx32 " palette=%u/%u calls=%u draws=%u"
            " rng_count=PRESERVED source_AI_reset=PER_NATIVE_BOUT_MODEL"
            " phase=EXPERIMENTAL_POST_HUD74 original_Count_display_schedule=UNQUALIFIED\n",
            bout->human_character, ki_arcade_ai_cpu_name(s),
            ki_character_original(bout->cpu_character), bout->stage,
            bout->difficulty.effective_level, bout->difficulty.adjustment,
            bout->difficulty.special_actor, s->arcade_palette[0], s->arcade_palette[1], s->calls,
            s->draws);
    fprintf(
        s->trace,
        "ARCADE_AI POOL_INPUT geometry=NATIVE_TYPED_WORLD_MAPPING"
        " projection=RETAINED_SX source_constructor_depth_and_lifetime=UNQUALIFIED no_fallback\n");
    fflush(s->trace);
    return true;
}

bool ki_arcade_ai_begin_bout(KiArcadeAi *s, KiGame *g, const KiArcadeAiBout *bout,
                             KiPaletteRead64 reader, void *context) {
    return ki_arcade_ai_begin_selected_bout(s, g, bout, reader, context, 0);
}

bool ki_arcade_ai_begin_selected_bout(KiArcadeAi *s, KiGame *g, const KiArcadeAiBout *bout,
                                      KiPaletteRead64 reader, void *context, uint8_t speed_ports) {
    return arcade_begin_bout(s, g, bout, reader, context, false, speed_ports);
}

bool ki_arcade_ai_endurance(KiArcadeAi *s, KiGame *g, const KiArcadeAiBout *bout,
                            KiPaletteRead64 reader, void *context) {
    if (!s) {
        return false;
    }
    if (!g || !bout || !s->arcade_profile ||
        (s->config.cpu_character != KI_CHARACTER_SPINAL &&
         s->config.cpu_character != KI_CHARACTER_FULGORE) ||
        bout->cpu_character == KI_CHARACTER_SPINAL || bout->cpu_character == KI_CHARACTER_FULGORE ||
        bout->cpu_character == KI_CHARACTER_EYEDOL || bout->stage != s->config.stage ||
        bout->difficulty.effective_level != s->config.effective_level) {
        return stop(s, "endurance_domain", 0, 0);
    }
    return arcade_begin_bout(s, g, bout, reader, context, true, 0);
}

static bool attract_begin(KiArcadeAi *s, KiGame *g, unsigned p1, unsigned p2, unsigned stage,
                          KiCpuAiDifficultyState difficulty, KiPaletteRead64 reader, void *context,
                          FILE *trace) {
    uint8_t level = difficulty.effective_level;
    if (!s) {
        return false;
    }
    ki_arcade_ai_new_run(s, trace);
    if (!g || g->combat.cpu_mask != 3 || p1 >= KI_REGULAR_CHARACTER_COUNT ||
        p2 >= KI_REGULAR_CHARACTER_COUNT || !level || level > 50) {
        return stop(s, "attract_reset_domain", 0, 0);
    }
    KiArcadeAiBout bout = {
        .human_character = p1, .cpu_character = p2, .stage = stage, .difficulty = difficulty};
    if (!ki_arcade_ai_begin_bout(s, g, &bout, reader, context)) {
        return false;
    }
    s->attract_profile = true;
    g->combat.cpu_mask = 3;
    fprintf(s->trace,
            "ARCADE_AI ATTRACT_INIT fighters=%u/%u stage=%u level=%u"
            " enabled_slots=3 order=0_THEN_1 physics=ONCE shared_rng=1 source_schedule=UNQUALIFIED "
            "no_custom_cpu\n",
            p1, p2, stage, level);
    fflush(s->trace);
    return true;
}

bool ki_arcade_ai_attract_begin(KiArcadeAi *s, KiGame *g, unsigned p1, unsigned p2, unsigned stage,
                                uint8_t level, KiPaletteRead64 reader, void *context, FILE *trace) {
    return attract_begin(s, g, p1, p2, stage, (KiCpuAiDifficultyState){.effective_level = level},
                         reader, context, trace);
}

bool ki_arcade_ai_attract_operator(KiArcadeAi *s, KiGame *g, unsigned p1, unsigned p2,
                                   unsigned stage, uint8_t setting, uint8_t adjustment,
                                   KiPaletteRead64 reader, void *context, FILE *trace) {
    /* 2BA40 sets progression before 00538 reads the operator row. */
    uint8_t progression = 9, cpu = 16;
    KiCpuAiDifficultyState difficulty = {.adjustment = adjustment};
    KiCpuAiDifficultyContext ctx = {.state = &difficulty,
                                    .progression_low = &progression,
                                    .operator_low = &setting,
                                    .cpu_p1 = &cpu,
                                    .cpu_p2 = &cpu,
                                    .read_byte = ki_cpu_ai_data_read_byte};
    KiCpuAiDifficultyResult result = ki_cpu_ai_difficulty_derive(&ctx);
    if (result.status != KI_CPU_AI_DIFFICULTY_INITIALIZER_REQUIRED) {
        if (!s) {
            return false;
        }
        ki_arcade_ai_new_run(s, trace);
        return stop(s, "attract_difficulty", result.source_address, result.read_address);
    }
    return attract_begin(s, g, p1, p2, stage, difficulty, reader, context, trace);
}

static bool admit_step(KiArcadeAi *s, KiGame *g, const uint8_t *bank, const KiTickInput *input) {
    if (!s) {
        return false;
    }
    if (s->stopped) {
        return false;
    }
    if (s->arcade_profile && g && !arcade_scene(g)) {
        return stop(s, "arcade_scene_unavailable", 0, 0);
    }
    if (!s->initialized || !bank || !input ||
        !(s->arcade_profile ? arcade_domain(s, g) : fixed_domain(g, &s->config)) ||
        input->tick != g->simulation.tick || g->combat.input.cursor >= 256 ||
        g->combat.input.count > 256 ||
        ((input->held[0] | input->held[1] | input->pressed[0] | input->pressed[1]) & ~1023u)) {
        return stop(s, "native_input_or_fixed_domain", 0, 0);
    }
    for (unsigned p = 0; p < 2; ++p) {
        if (g->combat.players[p].error) {
            return stop(s, "prior_native_vm_error", g->combat.players[p].error, 0);
        }
    }
    return true;
}

static bool arcade_ai_game_step(KiArcadeAi *, KiGame *, const uint8_t *, const KiTickInput *,
                                KiSoundSink, void *, KiArcadeAiTiming *);

static void arcade_ai_sample(KiArcadeAi *, KiGame *, const KiTickInput *, bool clocked);

static bool step_neutral(KiArcadeAi *s, KiGame *g, const uint8_t *bank, const KiTickInput *input,
                         KiSoundSink sound, void *sound_context, bool session,
                         KiArcadeAiTiming *time) {
    if (!admit_step(s, g, bank, input)) {
        return false;
    }
    if (mute_demo(s, g)) {
        sound = NULL;
        sound_context = NULL;
    }
    s->called_slots = 0;
    unsigned cpu = arcade_cpu_side(s);
    bool ready = session && s->arcade_profile && input->tick < KI_SESSION_CPU_START;
    bool human = ready && !s->attract_profile;
    if (input->held[cpu] || input->pressed[cpu] ||
        (!human && (input->held[cpu ^ 1] || input->pressed[cpu ^ 1]))) {
        return stop(s, "nonneutral_session_input", 0, 0);
    }
    arcade_ai_sample(s, g, input, time != NULL);
    memcpy(s->published, s->sampled, 14);
    s->before_BF = s->queued_BF = g->combat.commands[cpu].queued_action;
    if (ready) {
        /* Fresh READY starts both scripts at PC zero. The scene reset
         * can also seed warmed-up poses for standalone combat replays. */
        if (!input->tick) {
            /* 6228 counts down after history and both actors. The AI
             * enters at 32, working controls at 31. 6229 stays clear. */
            if (time) {
                /* 006C0 calls D7C8. D7E4 marks the fighter stream banks loaded. */
                g->cpu_ai_state.reserved[4] = 1;
            }
            g->combat.round_ticks = KI_SESSION_READY_TICKS;
            if (s->attract_profile) {
                ki_combat_orbit_reset_for_ready(&g->combat, &g->effects);
            }
            if (ki_cpu_ai_flat_actors(g->simulation.stage) && !ki_cpu_ai_native_flat_setup(g)) {
                return stop(s, "invalid_flat_setup", 0x8800e7a8u, 0);
            }
            if (g->simulation.stage == KI1_STAGE_CASTLE_INTERIOR &&
                !ki_cpu_ai_native_castle_setup(g)) {
                return stop(s, "occupied_castle_setup", 0x8800e7a8u, 0);
            }
            /* D2B0..D2F4 offsets the opening camera toward the last
             * winner before the ordinary midpoint tracking starts. */
            if (s->previous_result && g->simulation.stage == KI1_STAGE_CASTLE_INTERIOR) {
                int32_t x = (g->simulation.fighters[0].x_q8 + g->simulation.fighters[1].x_q8) >> 1;
                x += s->previous_result == 2 ? 0xb000 : -0xb000;
                g->simulation.camera_x_q8 = x > 0 ? x : 0;
            }
            s->previous_result = 0;
            for (unsigned p = 0; p < 2; ++p) {
                if (!g->combat.players[p].active) {
                    g->animation[p].script_active = 0;
                    g->animation[p].timer_q8 = 0;
                }
            }
        }
        unsigned previous = g->combat.round_ticks;
        if (!arcade_ai_game_step(s, g, bank, input, sound, sound_context, time)) {
            return s->stopped ? false : stop(s, "native_ready_raw_step", 0, 0);
        }
        /* C33C decrements 6228 after both actors. C38C uses the opening
         * command when 6229 is clear. Refills happen outside READY. */
        if (human && sound && previous == 81 && g->combat.round_ticks == 80) {
            KiSoundEvent cue = {.tick = g->simulation.tick,
                                .source = 0x8800c38c,
                                .value =
                                    g->simulation.stage == KI1_STAGE_SKY_PLATFORM ? 1360 : 1388,
                                .direct = 1};
            sound(sound_context, &cue);
        }
    } else {
        KiArcadeSound audio = {experimental_random, s, sound, sound_context};
        if (s->arcade_profile) {
            sound = arcade_sound;
            sound_context = &audio;
        }
        KiCombatRawActorHooks actors = {.frame_clock = (uint16_t)s->frame_clock,
                                        .stamp_actions = s->arcade_profile,
                                        .geometry = KI_RAW_GEOMETRY_LEGACY};
        if (!ki_game_step_raw_actors(g, bank, input->tick, g->cpu_ai_output, NULL, NULL, NULL,
                                     sound, sound_context, NULL, &actors)) {
            return stop(s, "native_quiet_raw_step", 0, 0);
        }
    }
    ++s->frame_clock; /* 1518..1530, after both actor passes. */
    s->after_BF = g->combat.commands[cpu].queued_action;
    s->native_action = g->combat.players[cpu].action;
    s->script = g->combat.players[cpu].script;
    s->frame = g->combat.players[cpu].frame;
    fprintf(s->trace,
            "ARCADE_AI %s tick=%" PRIu32 " cpu=%s"
            " controls=%s ai_calls=%u ai_draws=%u native_VM_error=%08x/%08x"
            " scheduling=NATIVE_SESSION_UNQUALIFIED\n",
            s->attract_profile ? "ATTRACT_QUIET" : "QUIET", input->tick, ki_arcade_ai_cpu_name(s),
            human && (input->held[cpu ^ 1] || input->pressed[cpu ^ 1]) ? "HISTORY" : "NEUTRAL",
            s->calls, s->draws, g->combat.players[0].error, g->combat.players[1].error);
    fflush(s->trace);
    for (unsigned p = 0; p < 2; ++p) {
        if (g->combat.players[p].error) {
            return stop(s, "native_vm_error", g->combat.players[p].error, 0);
        }
    }
    return true;
}

bool ki_arcade_ai_step_quiet(KiArcadeAi *s, KiGame *g, const uint8_t *bank,
                             const KiTickInput *input, KiSoundSink sound, void *sound_context) {
    return step_neutral(s, g, bank, input, sound, sound_context, false, NULL);
}

bool ki_arcade_ai_step_inactive(KiArcadeAi *s, KiGame *g, const uint8_t *bank,
                                const KiTickInput *input, KiSoundSink sound, void *sound_context) {
    return step_neutral(s, g, bank, input, sound, sound_context, true, NULL);
}

/* The experimental post-HUD74 palette phase. False when it stops. */
static bool arcade_ai_hud74(KiArcadeAi *s, KiGame *g, ExperimentPolicyInput *experimental_input) {
    KiPaletteCommandResult palette = ki_palette_copy_row_projection(
        &g->palette_commands, 74, capture_hud74_word, experimental_input);
    if (palette.status != KI_PALETTE_COMMAND_COMPLETE) {
        return stop(s, "experimental_hud74_phase", palette.source_pc, palette.read_address);
    }
    if (experimental_input->provisional) {
        return true;
    }
    fprintf(s->trace,
            "ARCADE_AI PHASE tick=%" PRIu32
            " phase=EXPERIMENTAL_POST_HUD74 source_command=88001ffc row=74 groups=%u"
            " cache=%08" PRIx32 " logical01=%02x logical49=%02x"
            " original_Count_display_schedule=UNQUALIFIED\n",
            g->simulation.tick, palette.completed_groups, g->palette_commands.source_cache_359c8,
            g->palette_commands.scratch_01, g->palette_commands.scratch_49);
    return true;
}

/* Publishes the retained axes through the original flat conversion. */
static bool arcade_ai_axes(KiArcadeAi *s, KiGame *g) {
    if (KI_COPY_AXIS_COORDINATES && !projected_config(&s->config)) {
        const KiFighter *f = g->simulation.fighters;
        KiFlatAxis a = {s->retained_distance, s->axis_x, s->axis_z, false};
        if (!ki_flat_axis_measure(&a, f[0].x_q8, f[0].depth_q8, f[1].x_q8, f[1].depth_q8)) {
            return stop(s, "axis_conversion", 0x88000854u, 0);
        }
        g->simulation.separation_distance_q8 = s->retained_distance = a.separation_distance_q8;
        g->simulation.axis_x = s->axis_x = a.axis_x;
        g->simulation.axis_z = s->axis_z = a.axis_z;
        return true;
    }
    KiSimulation axes;
    axis_copy(s, g, &axes);
    /* Retention belongs to this initialized experiment, never the legacy actor
     * body's later axis refresh. Close no-store is a real source-kernel return. */
    axes.separation_distance_q8 = s->retained_distance;
    axes.axis_x = s->axis_x;
    axes.axis_z = s->axis_z;
    bool published = false;
    if (!ki_simulation_axis_original_flat_published(&axes, &published)) {
        return stop(s, "axis_conversion", 0x88000854u, 0);
    }
    (void)published;
    publish_axes(s, g, &axes);
    return true;
}

/* 8234 samples levels once per update. 826C..8274 leave the
 * halfword between the two releases untouched. Ordinary host input
 * additionally admits press events between polls. */
static void arcade_ai_sample(KiArcadeAi *s, KiGame *g, const KiTickInput *input, bool clocked) {
    uint8_t sampled[14] = {0};
    if (clocked) {
        sampled[10] = g->cpu_ai_output[10];
        sampled[11] = g->cpu_ai_output[11];
    }
    for (unsigned p = 0; p < 2; ++p) {
        uint16_t old = (uint16_t)word(g->cpu_ai_output + p * 4), now = physical(input->held[p]);
        uint16_t pressed = (uint16_t)(now & ~old);
        if (!clocked) {
            pressed |= physical(input->pressed[p]);
        }
        uint16_t release = (uint16_t)(old & ~now);
        sampled[8 + p * 4] = (uint8_t)release;
        sampled[9 + p * 4] = (uint8_t)(release >> 8);
        put32(sampled + p * 4, now | (uint32_t)pressed << 16);
    }
    memcpy(s->sampled, sampled, 14);
    memcpy(g->cpu_ai_output, sampled, 14);
}

/* Runs the recovered engine for each CPU slot. False when it stops. */
static bool arcade_ai_decide(KiArcadeAi *s, KiGame *g, const KiTickInput *input,
                             KiCpuAiNativeEngineContext *ctx,
                             ExperimentPolicyInput *experimental_input, KiArcadeAiTiming *time) {
    const unsigned cpu = arcade_cpu_side(s);
    for (unsigned slot = 0; slot < 2; ++slot) {
        if (!s->attract_profile && slot != cpu) {
            continue;
        }
        ctx->boundary.self_slot = slot;
        s->slot_before_BF[slot] = g->combat.commands[slot].queued_action;
        if (slot == cpu) {
            s->before_BF = s->slot_before_BF[slot];
        }
        if (time) {
            s->last_decision = ki_cpu_ai_native_engine_arcade_clocked(
                ctx, &time->engine, arcade_logical_read, experimental_input);
            s->rng_state = time->engine.rng_state;
            s->draws += time->engine.draws;
            if (time->engine.failure_pc || !time->engine.return_cycles) {
                return stop(s, "session_engine_clock",
                            time->engine.failure_pc ? time->engine.failure_pc
                                                    : s->last_decision.source_address,
                            s->last_decision.read_address);
            }
            s->experimental_count = (time->engine.return_cycles - time->epoch) >> 1;
        } else if (s->arcade_profile) {
            s->last_decision =
                ki_cpu_ai_native_engine_arcade(ctx, arcade_logical_read, experimental_input,
                                               experiment_policy_read, experimental_input);
        } else if (s->config.stage == KI1_STAGE_CASTLE_ROOFTOP) {
            s->last_decision = ki_cpu_ai_native_engine_castle_rooftop(
                ctx, s->read_castle_rooftop_logical1, s->castle_rooftop_logical1_context);
        } else if (s->config.stage == KI1_STAGE_DESERT_ROOFTOP) {
            s->last_decision = ki_cpu_ai_native_engine_desert_rooftop_with_policy_read(
                ctx, s->read_castle_rooftop_logical1, s->castle_rooftop_logical1_context,
                experiment_policy_read, experimental_input);
        } else if (s->config.stage == KI1_STAGE_LAVA_BRIDGE) {
            s->last_decision = ki_cpu_ai_native_engine_lava_bridge_with_policy_read(
                ctx, s->read_castle_rooftop_logical1, s->castle_rooftop_logical1_context,
                experiment_policy_read, experimental_input);
        } else {
            s->last_decision = ki_cpu_ai_native_engine_game(ctx);
        }
        ++s->calls;
        s->called_slots |= 1u << slot;
        s->slot_decision[slot] = s->last_decision;
        s->slot_queued_BF[slot] = g->combat.commands[slot].queued_action;
        if (slot == cpu) {
            s->queued_BF = s->slot_queued_BF[slot];
        }
        if (s->attract_profile) {
            fprintf(s->trace,
                    "ARCADE_AI ATTRACT_DECISION tick=%" PRIu32 " slot=%u event=%u source=%08" PRIx32
                    " raw=%08" PRIx32 " calls=%u draws=%u\n",
                    input->tick, slot, s->last_decision.event, s->last_decision.source_address,
                    word(g->cpu_ai_output + 4 * slot), s->calls, s->draws);
        }
        memcpy(s->published, g->cpu_ai_output, 14);
        if (s->last_decision.event == KI_CPU_AI_ENGINE_UNSUPPORTED) {
            return stop(s, "recovered_engine", s->last_decision.source_address,
                        s->last_decision.read_address);
        }
    }
    return true;
}

/* Actor hooks cannot unwind a raw actor pass. Latch a bad sample and
 * reject the step before publishing success or advancing the session. */
typedef struct {
    KiArcadeAi *session;
    KiArcadeAiTiming *time;
    uint64_t last;
    bool failed;
} ActorClock;

static uint32_t actor_count(ActorClock *clock, bool damage, unsigned victim, unsigned range) {
    KiArcadeAiTiming *time = clock->time;
    if (clock->failed) {
        return 0;
    }
    uint64_t cycle = time->sample(time->context, &time->engine, damage, victim, range);
    if (cycle <= clock->last) {
        clock->failed = true;
        return 0;
    }
    clock->last = cycle;
    clock->session->experimental_count = (uint32_t)((cycle - time->epoch) >> 1);
    return clock->session->experimental_count;
}

static uint32_t timed_actor_random(void *context) {
    ActorClock *clock = context;
    uint32_t count = actor_count(clock, false, 0, 0);
    if (clock->failed) {
        return 0;
    }
    ++clock->session->draws;
    uint32_t draw = ki_cpu_ai_random_advance(&clock->session->rng_state, count);
    const KiCombatWorkHooks *work = clock->time->combat_work;
    if (work && work->actor_draw) {
        work->actor_draw(work->context, draw);
    }
    return draw;
}

static uint32_t timed_damage_count(void *context, unsigned victim, unsigned range) {
    return actor_count(context, true, victim, range);
}

/* 13D90 resets the entrance before the first projection. The ordinary
 * stage reset has already advanced the camera for standalone fights. */
static void reset_rooftop_opening(KiSimulation *s) {
    KiProjectedMotion *m = &s->projected_motion;
    *m = (KiProjectedMotion){0};
    ki_projected_motion_reset9(m);
    m->yaw_base = 0;
    m->camera.value[1] = s->stage == KI1_STAGE_CHICAGO_ROOFTOP ? 965222 : 939008;
    m->camera.value[7] = 1966080;
    m->camera.value[8] = m->camera.value[9] = 524288;
    m->camera.value[12] = 31;
    ki_projected_motion_origin(m);
    s->projected_actor_camera = m->camera;
    for (unsigned j = 0; j < 2; ++j) {
        KiFighter *f = &s->fighters[j];
        f->screen_x_q16 = -f->x_q8;
        f->screen_x = f->screen_x_q16 / 65536.0f;
        f->screen_y_q16 = 0;
        f->screen_y = 0;
        s->prior_fighters[j] = *f;
    }
}

/* 1782C..17A08, third script. Pitch uses an initial velocity of
 * 1800 and a decrement of 80. The tail decelerates yaw for nine
 * passes and then subtracts the same increment through pass 36. */
static KiProjectedOpening rooftop_opening(KiSimulation *s, const KiArcadeAiTiming *time) {
    KiProjectedOpening opening = {
        .pass = time->rooftop_pass, .extra = time->extra_update, .double_step = time->double_step};
    if (!s->tick) {
        reset_rooftop_opening(s);
    }
    if (opening.extra) {
        return opening;
    }
    const int32_t *script = ki_cpu_ai_rooftop_sweep();
    unsigned length = (unsigned)script[0];
    int32_t rate = script[1];
    KiProjectedMotion *m = &s->projected_motion;
    if (opening.pass <= length) {
        int n = (int)opening.pass;
        m->yaw_base = n * rate;
        m->pitch_base = -2 * (1800 * n - 40 * n * (n - 1));
        opening.scripted_yaw = true;
    } else if (opening.pass <= length + 36) {
        int n = (int)(opening.pass - length);
        m->yaw_base += n <= 9 ? rate - n * (rate >> 3) : -(rate >> 3);
    }
    return opening;
}

/* Action and opcode 60 hints target the opposite fighter, including in
 * two-CPU demos. Muting sound does not suppress shared simulation draws. */
static bool arcade_ai_game_step(KiArcadeAi *s, KiGame *g, const uint8_t *bank,
                                const KiTickInput *input, KiSoundSink sound, void *sound_context,
                                KiArcadeAiTiming *time) {
    bool stepped;
    if (s->arcade_profile) {
        if (time && time->plan_actors &&
            !time->plan_actors(time->context, &time->engine, g, s->trail_ticks)) {
            return stop(s, "actor_clock_plan", 0, 0);
        }
        ActorClock clock = {
            .session = s,
            .time = time,
            .last =
                time ? (time->engine.return_cycles ? time->engine.return_cycles : time->entry) : 0};
        uint32_t (*random)(void *) = time ? timed_actor_random : experimental_random;
        void *context = time ? (void *)&clock : (void *)s;
        const KiCombatAiHintHooks hints = {
            .shared = &g->cpu_ai_state.hints,
            .trail_ticks = s->trail_ticks,
            .reaction = ki_cpu_ai_hint_reaction,
            .effective_level = s->config.effective_level,
            .mode_625e = 0, /* Default cabinet switch at 003D0..003E4. */
            .random = random,
            .random_context = context,
            .result_owner = g->combat.finishing.result_owner,
            .action = ki_cpu_ai_hint_action_to,
            .opcode60 = ki_cpu_ai_hint_opcode60,
            .read_byte = ki_cpu_ai_data_read_byte,
        };
        KiCombatRawActorHooks actors = {
            .work = time ? time->work : NULL,
            .combat_work = time ? time->combat_work : NULL,
            .frame_clock = (uint16_t)s->frame_clock,
            .stamp_actions = true,
            .working_distance = s->called_slots ? &s->retained_distance : NULL,
            .opening = time && time->rooftop_pass
                           ? rooftop_opening(&g->simulation, time)
                           : (KiProjectedOpening){.extra = time && time->extra_update},
            .original_cancels = time != NULL,
            .actor_random = random,
            .actor_random_context = context,
            .damage_difficulty = &g->cpu_ai_globals.difficulty,
            .damage_count = time ? timed_damage_count : experimental_damage_count,
            .damage_context = context,
            .geometry = KI_RAW_GEOMETRY_LEGACY};
        /* Eyedol's READY idle script exits on the first walking input.
         * The CPU publishes that input now, and the next tick moves him. */
        const unsigned cpu = arcade_cpu_side(s);
        uint16_t held = (uint16_t)word(g->cpu_ai_output + 4 * cpu);
        if (s->config.cpu_character == KI_CHARACTER_EYEDOL &&
            input->tick == KI_SESSION_EYEDOL_CPU_START && !g->combat.commands[cpu].queued_action &&
            (held == 0x100u || held == 0x200u)) {
            actors.ready_walk_slots = 1u << cpu;
        }
        KiArcadeSound audio = {random, context, sound, sound_context};
        stepped = ki_game_step_raw_actors(g, bank, input->tick, g->cpu_ai_output, NULL, NULL, NULL,
                                          arcade_sound, &audio, &hints, &actors);
        /* 01238..012A4 negates the shared axes on a close crossover.
         * The next 00854 may retain them again. Distance at 61F4 stays put. */
        if (actors.opening.pass) {
            s->axis_x = signed_word(0u - (uint32_t)g->simulation.axis_x);
            s->axis_z = signed_word(0u - (uint32_t)g->simulation.axis_z);
        }
        if (!projected_config(&s->config) && !s->axis_z && !g->simulation.axis_z &&
            (uint32_t)g->simulation.axis_x == 0u - (uint32_t)s->axis_x) {
            s->axis_x = g->simulation.axis_x;
        }
        /* Script opcode 78 writes A578, immediately after the selector table. */
        g->cpu_ai_state.selector.bytes[0x660] = g->simulation.body_push_disabled;
        if (clock.failed) {
            return stop(s, "session_actor_clock", 0, 0);
        }
    } else {
        stepped = ki_game_step_raw(g, bank, input->tick, g->cpu_ai_output, NULL, NULL, NULL, sound,
                                   sound_context);
    }
    return stepped;
}

/* Records the tick's decision and its effect on the native fighter. */
static void arcade_ai_trace_tick(KiArcadeAi *s, KiGame *g, const KiTickInput *input, bool timed) {
    const unsigned cpu = arcade_cpu_side(s);
    for (unsigned slot = 0; slot < 2; ++slot) {
        if (!s->attract_profile && slot != cpu) {
            continue;
        }
        s->slot_after_BF[slot] = g->combat.commands[slot].queued_action;
    }
    ++s->ticks;
    s->after_BF = g->combat.commands[cpu].queued_action;
    s->native_action = g->combat.players[cpu].action;
    s->script = g->combat.players[cpu].script;
    s->frame = g->combat.players[cpu].frame;
    const uint8_t *age = g->cpu_ai_state.selector.bytes + 0x66e; /* A586 */
    const char *bf = s->queued_BF
                         ? (s->after_BF                        ? "pending"
                            : s->native_action == s->queued_BF ? "consumed_action_matched"
                                                               : "cleared_action_unmatched")
                         : "none";
    fprintf(
        s->trace,
        "ARCADE_AI %s tick=%" PRIu32 " cpu=%s event=%u stage=%u decision_pc=%08" PRIx32
        " program=%08" PRIx32 " cpu_raw=%08" PRIx32 " human_raw=%08" PRIx32
        " BF=%02x/%02x/%02x native_action=%u native_script=%08" PRIx32 " frame=%u"
        " BF_disposition=%s native_VM_error=%08x/%08x draws=%u native_character=%u BC=%02x BD=%02x"
        " depth=%d/%d round=%u age=%u history=%u/%u clock=%s combat=NATIVE\n",
        s->attract_profile ? "ATTRACT_TICK" : "TICK", input->tick, ki_arcade_ai_cpu_name(s),
        s->last_decision.event, s->last_decision.stage, s->last_decision.source_address,
        s->last_decision.local_pc, word(s->published + 4 * cpu), word(s->published + 4 * (cpu ^ 1)),
        s->before_BF, s->queued_BF, s->after_BF, s->native_action, s->script, s->frame, bf,
        g->combat.players[0].error, g->combat.players[1].error, s->draws,
        g->simulation.fighters[cpu].character, g->combat.commands[cpu].morph_character,
        g->combat.commands[cpu].morph_palette, g->simulation.fighters[0].depth_q8,
        g->simulation.fighters[1].depth_q8, g->combat.round_ticks, age[0] + 256u * age[1],
        g->combat.ai_actors[0].history_cursor, g->combat.ai_actors[1].history_cursor,
        timed ? "SUPPLIED_FRAME" : "PROVISIONAL_NATIVE_MODEL");
    fflush(s->trace);
}

static bool step_active(KiArcadeAi *s, KiGame *g, const uint8_t *bank, const KiTickInput *input,
                        KiSoundSink sound, void *sound_context, KiArcadeAiTiming *time,
                        bool provisional) {
    if (!admit_step(s, g, bank, input)) {
        return false;
    }
    if (mute_demo(s, g)) {
        sound = NULL;
        sound_context = NULL;
    }
    if (s->attract_profile &&
        (input->held[0] || input->held[1] || input->pressed[0] || input->pressed[1])) {
        return stop(s, "nonneutral_attract_input", 0, 0);
    }
    s->called_slots = 0;
    ExperimentPolicyInput experimental_input = {
        .experiment = s, .game = g, .provisional = provisional};
    if ((s->arcade_profile || s->config.cpu_character == KI_CHARACTER_EYEDOL) && s->read_hud74 &&
        !arcade_ai_hud74(s, g, &experimental_input)) {
        return false;
    }
    if (!arcade_ai_axes(s, g)) {
        return false;
    }
    arcade_ai_sample(s, g, input, time != NULL);
    KiCpuAiNativeEngineContext ctx = {.boundary = {.game = g,
                                                   .self_slot = 1,
                                                   .round_ticks = (uint8_t)g->combat.round_ticks,
                                                   .result_owner = g->combat.finishing.result_owner,
                                                   .random = experimental_random,
                                                   .random_context = s},
                                      .danger_lock = g->combat.danger_lock,
                                      .result_ticks = g->combat.finishing.result_ticks,
                                      .world_axis_x = (uint32_t)s->axis_x,
                                      .world_axis_z = (uint32_t)s->axis_z};
    if (s->arcade_profile || s->config.cpu_character == KI_CHARACTER_EYEDOL) {
        ctx.boundary.read_group_34 = eyedol_native_group;
        ctx.boundary.group_read_context = &experimental_input;
    }
    if (time) {
        put32(g->cpu_ai_state.reserved, (uint32_t)((time->frame - time->epoch) >> 1));
    }
    if (!arcade_ai_decide(s, g, input, &ctx, &experimental_input, time)) {
        return false;
    }
    bool stepped = arcade_ai_game_step(s, g, bank, input, sound, sound_context, time);
    if (!stepped) {
        return s->stopped ? false : stop(s, "native_raw_step", 0, 0);
    }
    ++s->frame_clock;
    if (!provisional) {
        arcade_ai_trace_tick(s, g, input, time != NULL);
    }
    for (unsigned p = 0; p < 2; ++p) {
        if (g->combat.players[p].error) {
            return stop(s, "native_vm_error", g->combat.players[p].error, 0);
        }
    }
    return true;
}

bool ki_arcade_ai_step(KiArcadeAi *s, KiGame *g, const uint8_t *bank, const KiTickInput *input,
                       KiSoundSink sound, void *sound_context) {
    return step_active(s, g, bank, input, sound, sound_context, NULL, false);
}

bool ki_arcade_ai_step_clocked(KiArcadeAi *s, KiGame *g, const uint8_t *bank,
                               const KiTickInput *input, KiSoundSink sound, void *sound_context,
                               KiArcadeAiTiming *time) {
    if (!s || s->stopped) {
        return false;
    }
    if (!time || !time->sample || !input || !g || !s->arcade_profile || s->attract_profile ||
        time->frame < time->epoch || time->entry < time->frame) {
        return stop(s, "session_clock_domain", 0, 0);
    }
    if (time->extra_update && (!input->tick || time->double_step)) {
        return stop(s, "extra_update_domain", 0, 0);
    }
    if (time->rooftop_pass &&
        (!projected_config(&s->config) || time->rooftop_pass > input->tick + 1 ||
         (!input->tick && time->double_step))) {
        return stop(s, "rooftop_clock_domain", 0, 0);
    }
    time->engine = (KiCpuAiClock){
        .entry_cycles = time->entry, .count_epoch = time->epoch, .rng_state = s->rng_state};
    if (input->tick < KI_SESSION_CPU_START) {
        return step_neutral(s, g, bank, input, sound, sound_context, true, time);
    }
    return step_active(s, g, bank, input, sound, sound_context, time, false);
}

/* KAI2 pairs run-owned fields with one canonical game image. KAI3
 * also retains the winner that offsets the next READY camera. The
 * side stays in bit zero of byte 46, with result A1 in bits 1 and 2. */
enum { AI_HEADER_BYTES = 54 };

static uint32_t checkpoint_digest(const uint8_t *data, size_t size) {
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < size; ++i) {
        hash = (hash ^ data[i]) * 16777619u;
    }
    return hash;
}

static bool checkpoint_ready(const KiArcadeAi *s, const KiGame *g) {
    return s && g && s->initialized && !s->stopped && s->arcade_profile && arcade_domain(s, g) &&
           arcade_scene(g) && !g->combat.players[0].error && !g->combat.players[1].error &&
           s->config.effective_level == g->cpu_ai_globals.difficulty.effective_level;
}

size_t ki_arcade_ai_save(const KiArcadeAi *s, const KiGame *g, void *out, size_t capacity) {
    if (!checkpoint_ready(s, g) || s->previous_result > 2) {
        return 0;
    }
    size_t size = AI_HEADER_BYTES + ki_game_save(g, NULL, 0);
    if (!out) {
        return size;
    }
    uint8_t *p = out;
    if (capacity < size || ki_game_save(g, p + AI_HEADER_BYTES, capacity - AI_HEADER_BYTES) !=
                               size - AI_HEADER_BYTES) {
        return 0;
    }
    memcpy(p, s->previous_result ? "KAI3" : "KAI2", 4);
    put32(p + 8, s->rng_state);
    put32(p + 12, s->experimental_count);
    put32(p + 16, s->draws);
    put32(p + 20, s->ticks);
    put32(p + 24, s->calls);
    put32(p + 28, (uint32_t)s->retained_distance);
    put32(p + 32, (uint32_t)s->axis_x);
    put32(p + 36, (uint32_t)s->axis_z);
    p[40] = s->config.cpu_character;
    p[41] = s->config.stage;
    p[42] = s->config.effective_level;
    p[43] = s->arcade_human_character;
    p[44] = s->arcade_palette[0];
    p[45] = s->arcade_palette[1];
    p[46] = s->arcade_human_on_right | (s->previous_result << 1);
    p[47] = s->attract_profile;
    p[48] = s->trail_ticks[0];
    p[49] = s->trail_ticks[1];
    put32(p + 50, s->frame_clock);
    put32(p + 4, checkpoint_digest(p + 8, size - 8));
    return size;
}

bool ki_arcade_ai_load(KiArcadeAi *s, KiGame *g, const void *data, size_t size,
                       KiPaletteRead64 reader, void *context, FILE *trace) {
    const uint8_t *p = data;
    if (!s || !g || !reader || !p || size != AI_HEADER_BYTES + ki_game_save(g, NULL, 0) ||
        word(p + 4) != checkpoint_digest(p + 8, size - 8) || p[47] > 1 ||
        ((p[46] & 1) && p[47])) {
        return false;
    }
    unsigned previous = p[46] >> 1;
    if (previous > 2 || memcmp(p, previous ? "KAI3" : "KAI2", 4)) {
        return false;
    }
    KiArcadeAi next = {
        .initialized = true,
        .arcade_run = true,
        .arcade_profile = true,
        .rng_state = word(p + 8),
        .experimental_count = word(p + 12),
        .draws = word(p + 16),
        .ticks = word(p + 20),
        .frame_clock = word(p + 50),
        .calls = word(p + 24),
        .retained_distance = signed_word(word(p + 28)),
        .axis_x = signed_word(word(p + 32)),
        .axis_z = signed_word(word(p + 36)),
        .config = {p[40], p[41], p[42]},
        .arcade_human_character = p[43],
        .arcade_palette = {p[44], p[45]},
        .arcade_human_on_right = p[46] & 1,
        .previous_result = previous,
        .attract_profile = p[47],
        .trail_ticks = {p[48], p[49]},
        .read_hud74 = reader,
        .hud74_context = context,
        .trace = trace ? trace : stderr,
    };
    KiGame game;
    if (!ki_game_load(&game, p + AI_HEADER_BYTES, size - AI_HEADER_BYTES) ||
        !checkpoint_ready(&next, &game)) {
        return false;
    }
    *g = game;
    *s = next;
    return true;
}

enum { AI_CLOCK_HEADER_BYTES = 42 };

bool ki_arcade_ai_valid_phase(const KiArcadeAiFrame *f) {
    return f && f->epoch <= f->timer.earliest && f->timer.earliest <= f->timer.latest &&
           f->timer.latest <= f->frame && f->frame <= UINT64_MAX - 4 * 1695456u &&
           f->timer.tick < 60 && f->flip <= 1;
}

static void put_cycles(uint8_t *p, uint64_t cycles) {
    put32(p, (uint32_t)cycles);
    put32(p + 4, (uint32_t)(cycles >> 32));
}

static uint64_t read_cycles(const uint8_t *p) {
    return word(p) | (uint64_t)word(p + 4) << 32;
}

size_t ki_arcade_ai_save_clocked(const KiArcadeAi *s, const KiGame *g, const KiArcadeAiFrame *f,
                                 void *out, size_t capacity) {
    size_t payload = ki_arcade_ai_save(s, g, NULL, 0);
    if (!payload || !ki_arcade_ai_valid_phase(f)) {
        return 0;
    }
    const KiArcadeAiProjection empty = {0};
    bool extended = memcmp(&f->projection, &empty, sizeof empty) != 0;
    size_t header = AI_CLOCK_HEADER_BYTES + (extended ? sizeof empty : 0);
    size_t size = header + payload;
    if (!out) {
        return size;
    }
    uint8_t *p = out;
    if (capacity < size || ki_arcade_ai_save(s, g, p + header, payload) != payload) {
        return 0;
    }
    memcpy(p, extended ? "KAC2" : "KAC1", 4);
    if (extended) {
        memcpy(p + AI_CLOCK_HEADER_BYTES, &f->projection, sizeof f->projection);
    }
    put_cycles(p + 8, f->frame);
    put_cycles(p + 16, f->epoch);
    put_cycles(p + 24, f->timer.earliest);
    put_cycles(p + 32, f->timer.latest);
    p[40] = f->timer.tick;
    p[41] = f->flip;
    put32(p + 4, checkpoint_digest(p + 8, size - 8));
    return size;
}

bool ki_arcade_ai_load_clocked(KiArcadeAi *s, KiGame *g, KiArcadeAiFrame *f, const void *data,
                               size_t size, KiPaletteRead64 reader, void *context, FILE *trace) {
    const uint8_t *p = data;
    if (!s || !g || !f || !p || size < AI_CLOCK_HEADER_BYTES) {
        return false;
    }
    bool extended = !memcmp(p, "KAC2", 4);
    size_t header = AI_CLOCK_HEADER_BYTES + (extended ? sizeof f->projection : 0);
    if ((!extended && memcmp(p, "KAC1", 4)) ||
        size != header + AI_HEADER_BYTES + ki_game_save(g, NULL, 0) ||
        word(p + 4) != checkpoint_digest(p + 8, size - 8)) {
        return false;
    }
    KiArcadeAiFrame next = {.frame = read_cycles(p + 8),
                            .epoch = read_cycles(p + 16),
                            .timer = {read_cycles(p + 24), read_cycles(p + 32), p[40]},
                            .flip = p[41]};
    if (extended) {
        memcpy(&next.projection, p + AI_CLOCK_HEADER_BYTES, sizeof next.projection);
    }
    if (!ki_arcade_ai_valid_phase(&next) ||
        !ki_arcade_ai_load(s, g, p + header, size - header, reader, context, trace)) {
        return false;
    }
    *f = next;
    return true;
}

typedef struct {
    const KiArcadeAiModel *model;
    KiArcadeAiTrial *trial;
    unsigned cursor;
    bool overflow;
    const KiCpuAiTimerWindow *timer;
    bool *early;
    bool aging_service;
} FramePass;

void ki_arcade_ai_trial_sound(void *context, const KiSoundEvent *event) {
    KiArcadeAiTrial *trial = context;
    if (trial->sound_count >= KI_AI_FRAME_SOUNDS) {
        trial->sound_count = KI_AI_FRAME_SOUNDS + 1;
        return;
    }
    trial->sounds[trial->sound_count++] = *event;
}

static bool begin_pass(void *context, const KiCpuAiClock *engine, const KiGame *game,
                       const uint8_t trails[2]) {
    FramePass *pass = context;
    return pass->model->begin(pass->model->context, engine, game, trails);
}

static uint64_t predict_sample(void *context, const KiCpuAiClock *engine, bool damage,
                               unsigned victim, unsigned range) {
    FramePass *pass = context;
    KiArcadeAiSamples *plan = &pass->trial->samples;
    /* 09744 still reads Count in the branch delay slot when the
     * synthesized guard response skips the divide at zero range. */
    (void)range;
    if (pass->cursor == KI_AI_FRAME_SAMPLES || (damage && victim >= 2)) {
        pass->overflow = true;
        return 0;
    }
    unsigned i = pass->cursor++;
    plan->damage[i] = damage;
    /* Newly reached draws need a tentative Count until the complete pass
     * has revealed their cost. Never commit an unmeasured offset. */
    if (i >= plan->count) {
        unsigned last = i ? plan->offsets[i - 1] : 0;
        unsigned observed = pass->model->predict && !damage
                                ? pass->model->predict(pass->model->context, engine, i)
                                : 0;
        plan->offsets[i] = observed > last ? observed : last + 1;
    }
    return engine->return_cycles + plan->offsets[i];
}

/* A planar step never accesses the four projected world buffers in KiGame.
 * Only the bout owner opts in, for both directions of the same transaction.
 * Preserve the live inactive bytes even if scratch belonged to another scene.
 * Generic trials and saved games still include every byte. */
void ki_arcade_ai_copy_flat(KiGame *dst, const KiGame *src) {
    _Static_assert(offsetof(KiGame, projected_flash) - offsetof(KiGame, projected_scene) ==
                       sizeof(KiProjectedScene9) + sizeof(KiProjectedScene8) +
                           sizeof(KiProjectedScene7) + sizeof(KiProjectedScene6),
                   "Only the four inactive projected scenes may be skipped");
    const size_t first = offsetof(KiGame, projected_scene);
    const size_t after = offsetof(KiGame, projected_flash);
    ki_clock_copy(dst, src, first, after, sizeof *src);
}

/* Use the trial for predictions. A provider with its own observation
 * buffer writes only the active prefix. On convergence every predicted
 * entry agrees, so only the unused tail must be cleared for publication. */
static bool measure_pass(FramePass *pass, const KiCpuAiClock *engine, KiArcadeAiSamples *measured,
                         bool *stable) {
    const KiArcadeAiModel *model = pass->model;
    KiArcadeAiSamples *plan = &pass->trial->samples;
    if (measured == plan || !model->measure(model->context, engine, &pass->trial->game, measured) ||
        measured->count != pass->cursor) {
        return false;
    }
    unsigned last = 0;
    /* Silent Castle work can take Compare after CPU return but before
     * the first actor draw. Shift the predicted reads together, then
     * require convergence and a bounded work service before publication. */
    unsigned service = 0;
    if (pass->early) {
        const uint64_t period = 2 * 0xcb735u;
        const KiCpuAiTimerWindow *timer = pass->timer;
        *pass->early = false;
        /* EC84 increments the shared age. Every 64th call executes
         * 800 iterations of ECB0..ECF8 (at least ten cycles each)
         * before a strategy draw. Restrict service to the interior
         * of the sweep and require a draw-free engine call. */
        pass->aging_service =
            !(pass->trial->game.cpu_ai_state.selector.bytes[0x66e] & 63) && !engine->draws &&
            engine->return_cycles - engine->entry_cycles >= 8000 &&
            timer->earliest + period > engine->entry_cycles + 320 &&
            timer->latest + period + 320 < engine->entry_cycles + 8000;
        if (pass->cursor && (pass->aging_service || !pass->trial->sound_count) &&
            !measured->serviced_contact &&
            !measured->serviced_sound && model->max_delay >= 30 &&
            (pass->aging_service || timer->earliest + period > engine->return_cycles) &&
            timer->latest + period + model->max_delay - 30 <
                engine->return_cycles + measured->offsets[0]) {
            service = 291 + 11 * (timer->tick == 58);
            *pass->early = true;
        }
    }
    *stable = true;
    for (unsigned i = 0; i < pass->cursor; i++) {
        if (measured->damage[i] != plan->damage[i] || measured->offsets[i] <= last ||
            measured->offsets[i] > UINT32_MAX - service) {
            return false;
        }
        last = measured->offsets[i];
        if (plan->offsets[i] != last + service) {
            *stable = false;
            plan->offsets[i] = last + service;
        }
    }
    plan->count = pass->cursor;
    plan->serviced_sound = measured->serviced_sound;
    plan->serviced_contact = measured->serviced_contact;
    if (*stable && plan->count < KI_AI_FRAME_SAMPLES) {
        unsigned tail = KI_AI_FRAME_SAMPLES - plan->count;
        memset(plan->offsets + plan->count, 0, tail * sizeof plan->offsets[0]);
        memset(plan->damage + plan->count, 0, tail * sizeof plan->damage[0]);
    }
    return true;
}

static bool fit_update(const KiArcadeAi *s, const KiGame *g, const uint8_t *bank,
                       const KiTickInput *in, const KiArcadeAiFrame *frame, uint64_t entry,
                       KiProjectedOpening opening, const KiArcadeAiModel *model,
                       KiArcadeAiTrial *trial, bool flat, bool *early) {
    if (!s || !g || !in || !bank || !trial || !model || !model->begin || !model->measure ||
        !ki_arcade_ai_valid_phase(frame) || s == &trial->ai || g == &trial->game ||
        !s->arcade_profile || s->attract_profile || s->stopped || in->tick < KI_SESSION_CPU_START ||
        entry < frame->frame || entry - frame->frame >= 3 * 1695456u ||
        (opening.extra && opening.double_step) ||
        (opening.pass && (!projected_config(&s->config) || opening.pass > in->tick + 1)) ||
        (!opening.pass && (opening.extra || opening.double_step))) {
        return false;
    }
    trial->samples.count = 0;
    for (unsigned attempt = 0; attempt <= KI_AI_FRAME_SAMPLES; ++attempt) {
        if (flat) {
            ki_arcade_ai_copy_flat(&trial->game, g);
        } else {
            trial->game = *g;
        }
        trial->ai = *s;
        trial->sound_count = 0;
        trial->attempts = attempt + 1;
        FramePass pass = {.model = model, .trial = trial, .timer = &frame->timer, .early = early};
        KiArcadeAiTiming time = {.frame = frame->frame,
                                 .epoch = frame->epoch,
                                 .entry = entry,
                                 .rooftop_pass = opening.pass,
                                 .extra_update = opening.extra,
                                 .double_step = opening.double_step,
                                 .engine = {.entry_cycles = entry,
                                            .count_epoch = frame->epoch,
                                            .rng_state = s->rng_state},
                                 .sample = predict_sample,
                                 .plan_actors = begin_pass,
                                 .context = &pass,
                                 .work = model->work,
                                 .combat_work = model->combat};
        if (!step_active(&trial->ai, &trial->game, bank, in, ki_arcade_ai_trial_sound, trial, &time,
                         true) ||
            pass.overflow || trial->sound_count > KI_AI_FRAME_SOUNDS ||
            time.engine.return_cycles < entry) {
            return false;
        }
        bool stable;
        if (model->observation) {
            if (!measure_pass(&pass, &time.engine, model->observation, &stable)) {
                return false;
            }
        } else {
            KiArcadeAiSamples measured = {0};
            if (!measure_pass(&pass, &time.engine, &measured, &stable)) {
                return false;
            }
        }
        if (!stable) {
            continue;
        }
        trial->engine = time.engine;
        if (early && *early && pass.aging_service) {
            /* The predictions already include the handler. Move it
             * from the actor offsets into the CPU return timestamp. */
            unsigned service = 291 + 11 * (frame->timer.tick == 58);
            trial->engine.return_cycles += service;
            trial->ai.experimental_count = (trial->engine.return_cycles - frame->epoch) >> 1;
            for (unsigned i = 0; i < trial->samples.count; ++i) {
                trial->samples.offsets[i] -= service;
            }
        }
        return true;
    }
    return false;
}

bool ki_arcade_ai_fit_update(const KiArcadeAi *s, const KiGame *g, const uint8_t *bank,
                             const KiTickInput *in, const KiArcadeAiFrame *frame, uint64_t entry,
                             KiProjectedOpening opening, const KiArcadeAiModel *model,
                             KiArcadeAiTrial *trial) {
    return fit_update(s, g, bank, in, frame, entry, opening, model, trial, false, NULL);
}

/* The usual frame predictor deliberately rejects any service within
 * 320 cycles of the video edge. A silent, single-pass background service
 * can prove a more specific ordering when the next Compare is exact.
 * Keep the full margin after the last draw and before the gate. */
static bool background_edge(const KiArcadeAiModel *model, const KiArcadeAiFrame *frame,
                            KiArcadeAiTrial *trial, uint64_t last) {
    const unsigned video = 1695456, period = 2 * 0xcb735u;
    KiCpuAiTimerWindow timer = frame->timer;
    if (!model->background_sample || trial->sound_count || frame->epoch > timer.earliest ||
        timer.earliest != timer.latest || timer.latest > frame->frame || timer.tick >= 57 ||
        frame->frame > last || last > trial->gate || trial->gate > UINT64_MAX - 4 * video ||
        trial->gate - frame->frame >= video || timer.earliest + period <= last + 320 ||
        timer.latest + period + 320 >= trial->gate) {
        return false;
    }
    uint64_t gate = trial->gate + 291;
    uint64_t edge = frame->frame + video - frame->frame % video;
    if (gate + 320 >= edge ||
        ki_cpu_ai_extra_pass((gate - frame->epoch) >> 1, (frame->frame - frame->epoch) >> 1)) {
        return false;
    }
    uint64_t first = model->background_sample(model->context, &trial->game,
                                               trial->engine.return_cycles, timer);
    if (first < timer.earliest + period + 30 || first > timer.latest + period + 64) {
        return false;
    }
    uint64_t due = first + period;
    uint64_t base = gate + 13;
    /* A second service during polling resumes 261 cycles after
     * its Count sample. Require two complete polls before the video
     * edge. A later return could observe the edge in the handler. */
    if (due > gate + 320 && due < edge) {
        uint64_t phase = gate + 18;
        uint64_t sample = phase + ((due + 30 - phase + 5) / 6) * 6;
        if (sample + 261 + 12 >= edge) {
            return false;
        }
        base += 291;
        uint64_t ready = base + ((edge - base) / 6 + 1) * 6;
        trial->next = (KiCpuAiFrameAdvance){gate, gate, ready + 10,
                                             {sample, sample, timer.tick + 2}, frame->flip ^ 1u};
        return true;
    }
    uint64_t ready = base + ((edge - base) / 6 + 1) * 6;
    /* The last six-cycle Cause poll and the two instructions at
     * 0142C..01430 are charged together before 007E8. A deadline
     * during this group resumes at 007E8 with the handler paid once. */
    if (due < ready || due >= ready + 8) {
        return false;
    }
    uint64_t sample = ready + 8 + 29;
    trial->next = (KiCpuAiFrameAdvance){gate, gate, ready + 10 + 291,
                                         {sample, sample, timer.tick + 2}, frame->flip ^ 1u};
    return true;
}

static bool plan_frame(const KiArcadeAi *s, const KiGame *g, const uint8_t *bank,
                       const KiTickInput *in, KiArcadeAiFrame *frame, unsigned entry_offset,
                       const KiArcadeAiModel *model, KiArcadeAiTrial *trial, bool flat) {
    bool early = false;
    bool castle = flat && g && g->simulation.stage == KI1_STAGE_CASTLE_INTERIOR;
    if (!frame || !model || !model->finish || entry_offset >= 1695456u || model->max_delay < 30 ||
        model->max_delay > 128 ||
        !fit_update(s, g, bank, in, frame, frame->frame + entry_offset, (KiProjectedOpening){0},
                    model, trial, flat, castle ? &early : NULL)) {
        return false;
    }
    unsigned last = trial->samples.count ? trial->samples.offsets[trial->samples.count - 1] : 0;
    uint32_t duration;
    KiArcadeAiProjection projection = frame->projection;
    if (!model->finish(model->context, g, &trial->game, &projection, &duration) ||
        duration < last || duration > UINT64_MAX - trial->engine.return_cycles) {
        return false;
    }
    trial->gate = trial->engine.return_cycles + duration;
    if (early) {
        /* The handler precedes the first actor draw. For a selector
         * sweep the return already includes it. Let the window charge
         * the handler once and retain the original gate convention. */
        if (frame->timer.latest + 2 * 0xcb735u < trial->engine.return_cycles) {
            trial->gate -= 291 + 11 * (frame->timer.tick == 58);
        }
        KiCpuAiFrameWindow work;
        if (!ki_cpu_ai_frame_window_bounded(&work, frame->epoch, frame->frame,
                                            frame->frame, trial->gate, frame->flip,
                                            frame->timer, model->max_delay) ||
            !work.service_in_work) {
            return false;
        }
        trial->next = (KiCpuAiFrameAdvance){work.gate, work.gate, work.frame, work.timer, work.flip};
    } else if (trial->samples.serviced_contact) {
        unsigned i = trial->samples.serviced_contact - 1;
        unsigned service = 291 + 11 * (frame->timer.tick == 58);
        if (!i || i >= trial->samples.count || !trial->samples.damage[i] ||
            trial->samples.serviced_sound || trial->samples.offsets[i] < service ||
            frame->timer.latest + 2 * 0xcb735u + KI_AI_CONTACT_FOREGROUND >=
                trial->engine.return_cycles + trial->samples.offsets[i] - service ||
            !ki_cpu_ai_frame_advance(&trial->next, frame->epoch, frame->frame,
                                     trial->engine.return_cycles + trial->samples.offsets[i - 1],
                                     trial->gate, frame->flip, frame->timer, KI_AI_CONTACT_LATENCY) ||
            trial->next.gate_before != trial->gate + service ||
            trial->next.gate_after != trial->gate + service) {
            return false;
        }
    } else if (trial->samples.serviced_sound) {
        /* A masked command can consume the sole work interrupt.
         * Recheck the whole window before trusting its return phase. */
        if (duration >= 1695456u || trial->samples.serviced_sound >= duration) {
            return false;
        }
        uint64_t mask_start = trial->engine.return_cycles + trial->samples.serviced_sound;
        uint64_t sample = mask_start + 10249 + 29;
        uint64_t period = 2 * 0xcb735u;
        KiCpuAiFrame next;
        if (frame->timer.earliest + period <= mask_start + 320 ||
            frame->timer.latest + period >= mask_start + 10000 || sample + 320 >= trial->gate ||
            sample + period <= trial->gate + 320 ||
            frame->frame / 1695456u != trial->gate / 1695456u ||
            !ki_cpu_ai_frame_predict(&next, frame->epoch, trial->gate,
                                     (frame->frame - frame->epoch) >> 1, frame->flip, sample,
                                     (frame->timer.tick + 1) % 60)) {
            return false;
        }
        trial->next =
            (KiCpuAiFrameAdvance){.gate_before = trial->gate,
                                  .gate_after = trial->gate,
                                  .frame = next.frame_cycles,
                                  .flip = next.flip,
                                  .timer = {next.timer_sample, next.timer_sample, next.timer_tick}};
    } else if (!ki_cpu_ai_frame_advance(&trial->next, frame->epoch, frame->frame,
                                        trial->engine.return_cycles + last, trial->gate,
                                        frame->flip, frame->timer, model->max_delay) &&
               !(castle && background_edge(model, frame, trial, trial->engine.return_cycles + last))) {
        /* A deadline just after the final RNG read cannot move that
         * read. Prove forward order independently for silent flat work.
         * Keep both 320-cycle margins around the whole service (CPU
         * return to gate), and exclude masked writes and edge ambiguity. */
        KiCpuAiFrameWindow work;
        uint64_t end = trial->engine.return_cycles + last;
        /* 26754 schedules Compare relative to its previous sample.
         * A final isolated draw strictly before the earliest deadline
         * cannot move, even following an earlier non-damage draw that
         * is itself outside the 320-cycle service margin. Keep the
         * contact margin for damage or closely spaced draws. */
        const KiArcadeAiSamples *samples = &trial->samples;
        bool isolated = samples->count == 1 ||
                        (samples->count == 2 && !samples->damage[0] && !samples->damage[1] &&
                         last - samples->offsets[0] > 320);
        unsigned margin = isolated ? 0 : KI_AI_CONTACT_LATENCY;
        if (!flat || !last || trial->sound_count || end < frame->timer.earliest ||
            end - frame->timer.earliest >= 2 * 0xcb735u - margin ||
            !ki_cpu_ai_frame_window_bounded(&work, frame->epoch, frame->frame,
                                            trial->engine.return_cycles, trial->gate, frame->flip,
                                            frame->timer, model->max_delay) ||
            !work.service_in_work) {
            return false;
        }
        trial->next = (KiCpuAiFrameAdvance){work.gate, work.gate, work.frame, work.timer, work.flip};
    }
    frame->projection = projection;
    frame->frame = trial->next.frame;
    frame->timer = trial->next.timer;
    frame->flip = trial->next.flip;
    return true;
}

bool ki_arcade_ai_plan_frame(const KiArcadeAi *s, const KiGame *g, const uint8_t *bank,
                             const KiTickInput *in, KiArcadeAiFrame *frame, unsigned entry_offset,
                             const KiArcadeAiModel *model, KiArcadeAiTrial *trial) {
    return plan_frame(s, g, bank, in, frame, entry_offset, model, trial, false);
}

bool ki_arcade_ai_plan_flat_frame(const KiArcadeAi *s, const KiGame *g, const uint8_t *bank,
                                  const KiTickInput *in, KiArcadeAiFrame *frame,
                                  unsigned entry_offset, const KiArcadeAiModel *model,
                                  KiArcadeAiTrial *trial) {
    if (!g || (g->simulation.stage >= KI1_STAGE_CASTLE_ROOFTOP &&
               g->simulation.stage <= KI1_STAGE_SKY_PLATFORM)) {
        return false;
    }
    return plan_frame(s, g, bank, in, frame, entry_offset, model, trial, true);
}

bool ki_arcade_ai_solve_frame(KiArcadeAi *s, KiGame *g, const uint8_t *bank, const KiTickInput *in,
                              KiSoundSink sound, void *context, KiArcadeAiFrame *frame,
                              unsigned entry_offset, const KiArcadeAiModel *model,
                              KiArcadeAiTrial *trial) {
    if (!ki_arcade_ai_plan_frame(s, g, bank, in, frame, entry_offset, model, trial)) {
        return false;
    }
    ki_arcade_ai_publish_update(s, g, in, sound, context, trial);
    return true;
}

static void publish_sounds(KiSoundSink sound, void *context, const KiArcadeAiTrial *trial) {
    if (sound) {
        for (unsigned i = 0; i < trial->sound_count; ++i) {
            sound(context, &trial->sounds[i]);
        }
    }
}

bool ki_arcade_ai_publish_flat(KiArcadeAi *s, KiGame *g, const KiTickInput *in, KiSoundSink sound,
                               void *context, const KiArcadeAiTrial *trial) {
    if (!s || !g || !in || !trial || trial->sound_count > KI_AI_FRAME_SOUNDS ||
        g->simulation.stage != trial->game.simulation.stage ||
        (g->simulation.stage >= KI1_STAGE_CASTLE_ROOFTOP &&
         g->simulation.stage <= KI1_STAGE_SKY_PLATFORM) ||
        in->tick != g->simulation.tick || trial->game.simulation.tick != in->tick + 1 ||
        trial->ai.frame_clock != s->frame_clock + 1) {
        return false;
    }
    *s = trial->ai;
    ki_arcade_ai_copy_flat(g, &trial->game);
    if (in->tick >= KI_SESSION_CPU_START) {
        arcade_ai_trace_tick(s, g, in, true);
    }
    publish_sounds(sound, context, trial);
    return true;
}

bool ki_arcade_ai_publish_ready(KiArcadeAi *s, KiGame *g, KiSoundSink sound, void *context,
                                const KiArcadeAiTrial *trial) {
    if (!s || !g || !trial || trial->sound_count > KI_AI_FRAME_SOUNDS ||
        g->simulation.tick >= KI_SESSION_CPU_START ||
        trial->game.simulation.tick != g->simulation.tick + 1 ||
        trial->ai.frame_clock != s->frame_clock + 1) {
        return false;
    }
    *s = trial->ai;
    *g = trial->game;
    publish_sounds(sound, context, trial);
    return true;
}

void ki_arcade_ai_publish_update(KiArcadeAi *s, KiGame *g, const KiTickInput *in, KiSoundSink sound,
                                 void *context, const KiArcadeAiTrial *trial) {
    *s = trial->ai;
    *g = trial->game;
    arcade_ai_trace_tick(s, g, in, true);
    publish_sounds(sound, context, trial);
}
