/* The combat tick: preparation, ordered actor simulation, contact resolution
 * and the HUD-side clocks, plus raw input history and the working-input
 * selector. Most of the code lives in the .inc files included below. */

#include "core/combat/combat.h"
#include "core/combat/threat.h"
#include "core/combat/work.h"
#include "core/combat/commands.h"
#include "core/render/projection.h"
#include "core/render/projected_axis.h"
#include "core/combat/damage.h"
#include "core/render/projected_fall.h"
#include "core/generated/fighter_stream_data.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <assert.h>
#include "core/combat/crash_context.h"
#include "core/inline.h"

typedef struct {
    uint32_t script;
    unsigned group, flags, combo;
    uint8_t hint_category; /* Original descriptor byte5, read by06448. */
} KiActionDef;

#include "build/generated/combat_data.h"
#include "core/combat/eyedol_ultra.inc"

bool ki_combat_threat_crouch(const KiCombatRuntime *runtime, const KiSimulation *sim,
                             const KiEffectsState *effects, unsigned defender) {
    const KiGuardState *guard = &runtime->guards[defender];
    const unsigned source = guard->source - 1u;
    const unsigned fighter = sim->fighters[defender].character;
    if (source >= 32 || fighter >= KI_CHARACTER_COUNT || guard->kind >= 11) {
        return false;
    }
    const unsigned character =
        source < 2 ? sim->fighters[source].character : effects->actors[source].character;
    if (character >= KI_CHARACTER_COUNT) {
        return false;
    }
    const unsigned stand = guard_selection[fighter][2 * guard->kind];
    const unsigned crouch = guard_selection[fighter][2 * guard->kind + 1];
    if (stand >= 10 || crouch >= 10) {
        return false;
    }

    /* Use the same hit and guard classes as collision when an attack is live.
     * Before the hitbox appears, guard low against grounded threats. */
    for (unsigned i = 0; i < sizeof runtime->attacks / sizeof *runtime->attacks; ++i) {
        const KiAttack *attack = &runtime->attacks[i];
        if (!attack->life || attack->owner != source) {
            continue;
        }
        const unsigned kind = hit_defs[character][attack->type & 127][19] & 63;
        if (kind < 4) {
            const unsigned offset = 8 * kind;
            const bool high_blocks = block_eligibility[offset + guard_defs[fighter][stand][7]];
            const bool low_blocks = block_eligibility[offset + guard_defs[fighter][crouch][7]];
            if (high_blocks != low_blocks) {
                return low_blocks;
            }
        }
    }
    return !guard->source_air;
}

/* 02884 bypasses the working-input replacement while mode90 is active. */
static bool finishing_input_locked(const KiCombatRuntime *runtime) {
    return runtime->finishing.type != 90 && (runtime->finish_committed || runtime->finishing.type);
}

static uint32_t combat_random_word(KiCombatRuntime *runtime, unsigned player) {
    uint32_t x = runtime->vitals[player].rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return runtime->vitals[player].rng = x;
}

static bool script_shared_contains(uint32_t address) {
    return address - script_shared_base < sizeof script_shared;
}

static bool resident_script_byte(uint32_t address, uint8_t *value) {
    for (unsigned character = 0; character < KI_CHARACTER_COUNT; ++character) {
        unsigned offset = address - script_base[character];
        if (offset < script_size[character]) {
            *value = script_data[character][offset];
            return true;
        }
    }
    if (script_shared_contains(address)) {
        *value = script_shared[address - script_shared_base];
        return true;
    }
    if (eyedol_ultra_contains(address)) {
        *value = eyedol_ultra_script[address - EYEDOL_ULTRA_BASE];
        return true;
    }
    return false;
}

static unsigned script_byte(unsigned player, uint32_t address) {
    /* The address alone picks the bank; the player does not matter. */
    (void)player;
    uint8_t value;
    return resident_script_byte(address, &value) ? value : 0;
}

static uint32_t script_word(unsigned player, uint32_t address) {
    return script_byte(player, address) | (script_byte(player, address + 1) << 8) |
           (script_byte(player, address + 2) << 16) | (script_byte(player, address + 3) << 24);
}

static bool hint_script_byte(void *context, uint32_t address, uint8_t *value) {
    const KiCombatAiHintHooks *ai = context;
    return resident_script_byte(address, value) ||
           (ai->read_byte && ai->read_byte(ai->read_context, address, value));
}

static void emit_sound(const KiCombatRuntime *runtime, const KiCombatHooks *hooks, unsigned tick,
                       unsigned character, unsigned side, unsigned value, bool direct,
                       uint32_t source) {
    if (hooks && hooks->sound && (direct || value)) {
        KiSoundEvent event = {
            tick, source, value, character, side, direct, runtime->announcer.suppression};
        hooks->sound(hooks->sound_context, &event);
    }
}

/* Private implementation sections share the recovered tables and helpers.
 * Keep this include order: actions depend on presentation/projectiles, the VM
 * depends on actions, and actor callbacks depend on the VM. See docs/code-layout.md. */
static inline const KiCombatWorkHooks *combat_work(const KiCombatHooks *hooks) {
    return hooks && hooks->raw_actors ? hooks->raw_actors->combat_work : NULL;
}

bool ki_combat_resident_script_byte(uint32_t address, uint8_t *value) {
    return value && resident_script_byte(address, value);
}

#include "core/combat/idle_rates.inc"
#include "core/combat/idle_entry.inc"
#include "core/combat/presentation.inc"
#include "core/combat/projectiles.inc"
#include "core/combat/actions.inc"
#include "core/combat/script_vm.inc"
#include "core/combat/collision.inc"
#include "core/combat/actors.inc"

/* Data reader for the crouch-pose routine; context is unused. */
bool ki_combat_crouch_pose_read_byte(void *context, uint32_t address, uint8_t *value) {
    (void)context;
    if (!value) {
        return false;
    }
    uint32_t offset = address - 0x88033c9cu;
    if (offset < sizeof(crouch_pose_roots)) {
        *value = (uint8_t)(crouch_pose_roots[offset / 4u] >> ((offset & 3u) * 8u));
        return true;
    }
    return vm_read_byte(NULL, address, value); /* Same compiled banks, no hint/RAM fallback. */
}

void ki_combat_reset_state(KiCombatRuntime *runtime) {
    memset(runtime, 0, sizeof(*runtime));
    runtime->round_ticks = 0;
    runtime->round_loser = 0;
    runtime->pending_freeze = runtime->freeze_ticks = 0;
    memset(runtime->players, 0, sizeof(runtime->players));
    memset(&runtime->hit_event, 0, sizeof(runtime->hit_event));
    for (unsigned player = 0; player < 2; ++player) {
        runtime->vitals[player] =
            (KiVitalState){.life_q8 = 0x7800, .rng = player ? 0x46554c47 : 0x434f4d42};
        runtime->commands[player].body_palette = ki_combat_default_palette(player);
    }
}

void ki_combat_history_publish_raw(KiCommandHistory *history, const uint8_t input14[14]) {
    assert(history && input14 && history->cursor < 256 && history->count <= 256);
    unsigned cursor = history->cursor;
    for (unsigned player = 0; player < 2; ++player) {
        uint32_t word = read_le32(input14 + player * 4);
        const uint8_t *release = input14 + 8 + player * 4;
        history->samples[player][cursor] = word;
        history->held[player] = (uint16_t)word;
        history->pressed[player] = (uint16_t)(word >> 16);
        history->released[player] = (uint16_t)((uint32_t)release[0] | ((uint32_t)release[1] << 8));
    }
    history->cursor = (cursor + 1) & 255;
    if (history->count < 256) {
        ++history->count;
    }
}

static void assert_raw_input_owners(const KiCommandHistory *history, const uint8_t input14[14],
                                    unsigned player) {
    assert(history && input14 && player < 2);
    assert((uintptr_t)history <= (uintptr_t)input14
               ? (uintptr_t)input14 - (uintptr_t)history >= sizeof(*history)
               : (uintptr_t)history - (uintptr_t)input14 >= 14);
    (void)history;
    (void)input14;
    (void)player;
}

static void write_raw_input_word(KiCommandHistory *history, uint8_t input14[14], unsigned player,
                                 uint32_t word) {
    uint8_t *destination = input14 + player * 4;
    for (unsigned byte = 0; byte < 4; ++byte) {
        destination[byte] = (uint8_t)(word >> (byte * 8));
    }
    history->held[player] = (uint16_t)word;
    history->pressed[player] = (uint16_t)(word >> 16);
}

uint32_t ki_combat_input_begin_raw(KiCommandHistory *history, uint8_t input14[14], unsigned player,
                                   bool replace, uint32_t replacement_word) {
    assert_raw_input_owners(history, input14, player);
    uint32_t saved_word = read_le32(input14 + player * 4); /* 02870..02878. */
    if (replace) {
        write_raw_input_word(history, input14, player, replacement_word); /* 0298c. */
        if (!replacement_word) {
            unsigned represented_bytes = player ? 2 : 4;
            memset(input14 + 8 + player * 4, 0, represented_bytes); /* 02990 projection. */
            history->released[player] = 0;
        }
    }
    return saved_word;
}

void ki_combat_input_restore_raw(KiCommandHistory *history, uint8_t input14[14], unsigned player,
                                 uint32_t saved_word) {
    assert_raw_input_owners(history, input14, player);
    write_raw_input_word(history, input14, player, saved_word); /* 02098..0209c; no aux restore. */
}

static bool working_gate_read(KiWorkingInputSelection *selection, const KiWorkingInputGates *gates,
                              KiWorkingGateField field, uint32_t address) {
    selection->reads[selection->read_count++] = field;
    if (gates->present & (1u << field)) {
        return true;
    }
    selection->disposition = KI_WORKING_MISSING;
    selection->missing = field;
    selection->decision_address = address;
    return false;
}

static KiWorkingInputSelection working_decide(KiWorkingInputSelection selection,
                                              KiWorkingDisposition disposition, uint32_t word,
                                              uint32_t address) {
    selection.disposition = disposition;
    selection.replacement_word = word;
    selection.decision_address = address;
    return selection;
}

KiWorkingInputSelection ki_combat_input_select_raw(const KiWorkingInputGates *gates,
                                                   unsigned player) {
    assert(gates && player < 2);
    KiWorkingInputSelection s = {.disposition = KI_WORKING_MISSING};
#define READ(field, address)                                                                       \
    do {                                                                                           \
        if (!working_gate_read(&s, gates, field, address))                                         \
            return s;                                                                              \
    } while (0)
    /* a0=0 in the02890 delay slot precedes every replacement decision. */
    READ(KI_WORKING_GATE_FINISHING_TYPE, 0x88002880u);
    if (gates->finishing_type == 0x5a) {
        return working_decide(s, KI_WORKING_KEEP, 0, 0x88002888u);
    }
    if (gates->finishing_type) {
        return working_decide(s, KI_WORKING_REPLACE, 0, 0x88002890u);
    }
    READ(KI_WORKING_GATE_MATCH_CLOCK, 0x8800289cu);
    if (!gates->match_clock) {
        return working_decide(s, KI_WORKING_REPLACE, 0, 0x880028a0u);
    }
    READ(KI_WORKING_GATE_LIFE, 0x880028a8u);
    if (!gates->life) {
        READ(KI_WORKING_GATE_DANGER, 0x880028b4u);
        if (!gates->danger) {
            return working_decide(s, KI_WORKING_REPLACE, 0, 0x880028b8u);
        }
    }
    int32_t limit;  /* a2 at02964. */
    int32_t facing; /* v1: sign-extended LB, not an 8-bit value. */
    READ(KI_WORKING_GATE_BOSS_DEATH_TICKS, 0x880028c4u);
    if (gates->boss_death_ticks) {
        READ(KI_WORKING_GATE_DISTANCE, 0x880028d4u);
        if (gates->distance < 0x9000) {
            limit = 0x9000; /* 028dc branches to02964 with a2 still0x9000. */
        } else {
            if (gates->distance < 0xa000) {
                return working_decide(s, KI_WORKING_REPLACE, 0, 0x880028f0u);
            }
            READ(KI_WORKING_GATE_FACING, 0x880028f8u);
            facing = -(int32_t)gates->facing; /* 028fc NEGU of the sign-extended LB. */
            goto choose_direction;
        }
    } else {
        READ(KI_WORKING_GATE_FINISH_COMMITTED, 0x88002908u);
        if (gates->finish_committed) {
            return working_decide(s, KI_WORKING_REPLACE, 0, 0x8800290cu);
        }
        READ(KI_WORKING_GATE_RESULT_TICKS, 0x88002918u);
        if (gates->result_ticks) {
            return working_decide(s, KI_WORKING_REPLACE, 0, 0x8800291cu);
        }
        /* 02928 LBU8524 is overwritten by02930 before any use. */
        READ(KI_WORKING_GATE_ROUND_TICKS, 0x88002930u);
        if (gates->round_ticks < 0x20) {
            return working_decide(s, KI_WORKING_KEEP, 0, 0x88002938u);
        }
        READ(KI_WORKING_GATE_COUNTER_6229, 0x88002944u);
        if (!gates->counter_6229) {
            return working_decide(s, KI_WORKING_REPLACE, 0, 0x88002948u);
        }
        READ(KI_WORKING_GATE_ROUND_LOSER, 0x88002954u);
        if (gates->round_loser == player) {
            return working_decide(s, KI_WORKING_REPLACE, 0, 0x88002958u);
        }
        limit = 0xc000;
    }
    /* 02964 reloads61f4; the9f2c path already read it but the source reads again. */
    READ(KI_WORKING_GATE_DISTANCE, 0x88002968u);
    if (limit < gates->distance) {
        return working_decide(s, KI_WORKING_REPLACE, 0, 0x88002970u);
    }
    READ(KI_WORKING_GATE_FACING, 0x88002978u);
    facing = gates->facing;
choose_direction:
    /* 0297c: v1 is the sign-extended LB (or its 32-bit negation at028fc). */
    return working_decide(s, KI_WORKING_REPLACE, facing >= 0 ? 0x100u : 0x200u,
                          facing >= 0 ? 0x8800297cu : 0x88002984u);
#undef READ
}

KiWorkingInputToken ki_combat_input_admit_raw(KiCommandHistory *history, uint8_t input14[14],
                                              unsigned player, const KiWorkingInputGates *gates) {
    assert_raw_input_owners(history, input14, player);
    KiWorkingInputToken token = {.phase = KI_WORKING_PHASE_NONE, .player = player};
    token.selection = ki_combat_input_select_raw(gates, player);
    if (token.selection.disposition == KI_WORKING_MISSING) {
        return token;
    }
    token.saved_word = ki_combat_input_begin_raw(history, input14, player,
                                                 token.selection.disposition == KI_WORKING_REPLACE,
                                                 token.selection.replacement_word);
    token.phase = KI_WORKING_PHASE_ADMITTED;
    return token;
}

KiWorkingPhase ki_combat_input_freeze_gate_raw(KiWorkingInputToken *token, uint8_t freeze) {
    assert(token && token->phase == KI_WORKING_PHASE_ADMITTED);
    token->phase = freeze ? KI_WORKING_PHASE_FROZEN : KI_WORKING_PHASE_BODY; /* 02a74. */
    return token->phase;
}

void ki_combat_input_exit_normal_raw(KiCommandHistory *history, uint8_t input14[14],
                                     KiWorkingInputToken *token) {
    assert(token && token->phase == KI_WORKING_PHASE_BODY && token->player < 2); /* 02088. */
    ki_combat_input_restore_raw(history, input14, token->player, token->saved_word);
    token->phase = KI_WORKING_PHASE_RESTORED;
}

static void prepare_after_history(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                  KiSimulation *simulation);

void ki_combat_prepare_state(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                             KiSimulation *simulation, const KiInput input[2]) {
    (void)hooks; /* Action hooks run later in original actor order. */
    /* P1 body separation must see P2 before this tick's action setup changes
     * crouching/protection. Preserve that view before either actor executes. */
    simulation->prior_fighters[0] = simulation->fighters[0];
    simulation->prior_fighters[1] = simulation->fighters[1];
    /* 0x88008234 / 0x88000918: sample and append before actor freeze/locks.
     * Do not re-create an edge when a held input outlasts the freeze. */
    KiCommandHistory *history = &runtime->input;
    for (unsigned player = 0; player < 2; ++player) {
        unsigned held = input[player].attacks | (input[player].up ? 64 : 0) |
                        (input[player].down ? 128 : 0) |
                        (input[player].direction < 0   ? 256
                         : input[player].direction > 0 ? 512
                                                       : 0);
        unsigned pressed = (held & ~history->held[player]) | input[player].pressed_attacks |
                           (input[player].pressed_up ? 64 : 0);
        history->released[player] = history->held[player] & ~held;
        history->held[player] = held;
        history->pressed[player] = pressed;
        history->samples[player][history->cursor] = held | (pressed << 16);
    }
    history->cursor = (history->cursor + 1) & 255;
    if (history->count < 256) {
        ++history->count;
    }
    prepare_after_history(runtime, NULL, simulation);
}

void ki_combat_prepare_state_raw(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                 KiSimulation *simulation, const uint8_t input14[14]) {
    (void)hooks;
    simulation->prior_fighters[0] = simulation->fighters[0];
    simulation->prior_fighters[1] = simulation->fighters[1];
    /* 0091c..00958 after sampling/AI: both original words verbatim at the old
     * cursor; release halfwords as supplied (CPU entry ebcc clears its own). */
    ki_combat_history_publish_raw(&runtime->input, input14);
    prepare_after_history(runtime, hooks, simulation);
}

static void prepare_after_history(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                  KiSimulation *simulation) {
    KiCommandHistory *history = &runtime->input;
    bool raw = hooks && hooks->working_gates && hooks->working_input14;
    /* E174 maps Coliseum to stage 5 for the shared camera. 00AA4 reads
     * both round bytes before C350 decrements, including during hit freeze. */
    if (raw && (simulation->stage == KI1_STAGE_CANYON || simulation->stage == KI1_STAGE_COLISEUM)) {
        simulation->stage_zoom_ticks = (uint8_t)runtime->round_ticks;
        simulation->stage_zoom_hold = runtime->round_6229;
    }
    /* 02a24–02a68 precedes the freeze test: fade on even source clocks,
     * with signed top-two-bit increments and explicit terminal values. */
    if (!((simulation->tick + 222) & 1)) {
        for (unsigned player = 0; player < 2; ++player) {
            uint8_t *phase = &runtime->commands[player].glow_phase;
            if (*phase && *phase != 0x5f && *phase != 0xff && *phase != 0xc0) {
                int step = *phase < 128 ? *phase / 64 : ((int)*phase - 256 - 63) / 64;
                *phase = (uint8_t)(*phase + step);
            }
        }
    }
    if (runtime->freeze_ticks) {
        for (unsigned player = 0; player < 2; ++player) {
            cinematic_advance(runtime, simulation, player);
        }
    }

    if (!raw && finishing_input_locked(runtime)) {
        /* 0x88002988 suppresses working input after history is written. Ordinary
         * actor exit restores the saved word (0x88002094); freeze skips that exit.
         * Raw mode runs the original selector lifetime instead. */
        for (unsigned player = 0; player < 2; ++player) {
            history->released[player] = 0;
            if (runtime->freeze_ticks) {
                history->held[player] = history->pressed[player] = 0;
            }
        }
    }
    simulation->defer_finalize = true;
    simulation->freeze_actors = runtime->freeze_ticks > 0;
    for (unsigned player = 0; player < 2; ++player) {
        simulation->fighters[player].frozen = simulation->freeze_actors;
    }
    if (simulation->freeze_actors) {
        /* Raw mode: each actor still saves, selects and replaces its input
         * before 02a70; the nonzero freeze byte then skips the 02088 restore.
         * freeze_ticks stands in for 0x7AEC; that they always agree is
         * assumed, not checked. */
        for (unsigned player = 0; raw && player < 2; ++player) {
            KiWorkingInputGates gates = hooks->working_gates(hooks->context, player);
            KiWorkingInputToken token =
                ki_combat_input_admit_raw(history, hooks->working_input14, player, &gates);
            if (token.phase == KI_WORKING_PHASE_ADMITTED) {
                (void)ki_combat_input_freeze_gate_raw(&token, 1);
                const KiCombatWorkHooks *work = combat_work(hooks);
                if (work && work->entry) {
                    work->entry(work->context, simulation, runtime, player, &token.selection,
                                hooks->raw_actors->frame_clock);
                }
            }
        }
        return;
    }
    for (unsigned player = 0; player < 2; ++player) {
        KiFighter *fighter = &simulation->fighters[player];
        fighter->forced_control = finishing_input_locked(runtime) ||
                                  (runtime->finishing.type != 90 && runtime->round_ticks >= 32);
        /* 02944: the opening countdown has no first-bar retreat.
         * 06E54 sets 6229 together with 6228 only on bar recovery.
         * Both input paths retain the saved direction when inactive.
         * Motion consumes it only under forced control. */
        fighter->forced_direction =
            ((!fighter->forced_control || !raw || runtime->round_6229) &&
             !runtime->finish_committed && player != runtime->round_loser &&
             abs(simulation->fighters[1].x_q8 - simulation->fighters[0].x_q8) <= 192 * 256)
                ? -fighter->facing
                : 0;
    }
    /* With PREPARED geometry, the distance and both axes stored before the AI
     * stay as they are through selection. Otherwise refresh them here. */
    if (!hooks || !hooks->raw_actors || hooks->raw_actors->geometry != KI_RAW_GEOMETRY_PREPARED) {
        ki_simulation_axis(simulation);
    }
}

void ki_combat_round_tick_state(KiCombatRuntime *runtime) {
    /* 01440 loads 0x6228 and only then runs the LB at C340 and SB at C350,
     * after both actors and before the packed clock. Hit freeze does not
     * stop this count. */
    uint8_t old = (uint8_t)runtime->round_ticks;
    if (old) {
        runtime->round_ticks = (uint8_t)(old - 1);
    }
}

/* Propagate a reached working-input stop before any physical actor update. */
static bool actor_raw_gate(void *context, KiSimulation *simulation, unsigned player) {
    (void)simulation;
    KiCombatActorContext *actor = context;
    KiCombatRawActorHooks *raw = actor->hooks->raw_actors;
    if ((raw->slots & (1u << player)) && raw->results[player].status != KI_RAW_ACTOR_UNSUPPORTED &&
        actor->runtime->players[player].error &&
        (ki_combat_ai_hints_checked(actor->hooks->ai_hints) ||
         vm_source_support_stop(actor->runtime->players[player].error))) {
        uint32_t source = actor->runtime->players[player].error;
        raw->results[player] = raw_actor_stop((KiRawActorPhaseResult){0}, source, source);
    }
    return !(raw->slots & (1u << player)) ||
           raw->results[player].status != KI_RAW_ACTOR_UNSUPPORTED;
}

bool ki_combat_simulate_state_raw_actors(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                         KiSimulation *simulation, const KiInput input[2]) {
    /* With checked hint hooks, both actors must run the raw actor code: the
     * game's own actor code cannot report a stop from the after-hook. */
    if (hooks && ki_combat_ai_hints_checked(hooks->ai_hints) &&
        (!ki_combat_ai_hints_ready(hooks->ai_hints, true) || !hooks->raw_actors ||
         hooks->raw_actors->slots != 3u)) {
        return false;
    }
    if (hooks && hooks->raw_actors) {
        if ((hooks->raw_actors->slots & ~3u) ||
            (hooks->raw_actors->geometry != KI_RAW_GEOMETRY_LEGACY &&
             hooks->raw_actors->geometry != KI_RAW_GEOMETRY_PREPARED)) {
            return false;
        }
        memset(hooks->raw_actors->results, 0, sizeof hooks->raw_actors->results);
        if (hooks->raw_actors->slots &&
            (simulation->freeze_actors || !!hooks->working_gates != !!hooks->working_input14)) {
            unsigned player = (hooks->raw_actors->slots & 1u) ? 0 : 1;
            hooks->raw_actors->results[player] = (KiRawActorPhaseResult){
                .status = KI_RAW_ACTOR_UNSUPPORTED,
                .source_address = simulation->freeze_actors ? 0x88002a70u : 0x88002870u};
            return false;
        }
    }
    const KiInput empty[2] = {{0}};
    if (runtime->finish_committed && runtime->finishing.type != 90) {
        input = empty;
    }
    KiInput working[2] = {input[0], input[1]};
    if (hooks && hooks->raw_actors && hooks->raw_actors->ready_walk_slots) {
        for (unsigned player = 0; player < 2; ++player) {
            if (hooks->raw_actors->ready_walk_slots & (1u << player)) {
                working[player].direction = 0;
            }
        }
    }
    KiCombatActorContext actor_context = {.runtime = runtime, .hooks = hooks, .input = working};
    bool prepared =
        hooks && hooks->raw_actors && hooks->raw_actors->geometry == KI_RAW_GEOMETRY_PREPARED;
    const KiCombatRawActorHooks *raw = hooks ? hooks->raw_actors : NULL;
    simulation->mirror_depth = raw && raw->opening.pass;
    bool moved = ki_simulation_tick_observed(
        simulation, working, &actor_context, actor_before, actor_after, actor_post_vertical,
        raw ? actor_raw_gate : NULL, prepared, raw ? raw->work : NULL);
    simulation->mirror_depth = false;
    if (!moved) {
        return false;
    }
    if (simulation->stage_fall_ticks == 1) { /* A lethal hit may already have committed inputs. */
        unsigned player = simulation->stage_fall_player;
        if (player == 1) {
            publish_fall_locks(runtime);
        }
        emit_sound(runtime, hooks, simulation->tick + 1, simulation->fighters[player].character,
                   player, 1317, true, 0x880088cc);
        if (!cinematic_load(runtime, simulation, player, 13)) {
            runtime->players[player].error = 0x880088dc;
        }
    }
    /* With live working input, 02978 has already selected P2's retreat
     * after P1 published 6229. A second step here would also reset the
     * walking phase after projection. Keep the legacy input path. */
    const KiFighter *p2 = &simulation->fighters[1];
    if (!simulation->freeze_actors &&
        (!hooks || !hooks->working_gates || (!hooks->working_input14 && runtime->round_6229)) &&
        runtime->round_ticks == 111 && runtime->round_loser == 0 && !runtime->players[1].active &&
        !p2->airborne && p2->animation != KI_ANIM_LANDING) {
        ki_simulation_round_retreat(simulation, 1);
    }
    return true;
}

void ki_combat_simulate_state(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                              KiSimulation *simulation, const KiInput input[2]) {
    /* Callers that need to see a stop use the bool function above. */
    (void)ki_combat_simulate_state_raw_actors(runtime, hooks, simulation, input);
}

void ki_combat_tick_state(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                          KiSimulation *simulation, const KiInput input[2]) {
    (void)input;
    const KiCombatWorkHooks *work = combat_work(hooks);
    bool prior_shake = simulation->shake_active;
    bool finish_mesh = false;
    if (simulation->defer_finalize) {
        if (hooks && hooks->raw_actors && hooks->raw_actors->stamp_actions) {
            finish_mesh = !hooks->raw_actors->opening.extra;
            ki_simulation_finalize_opening(simulation, hooks->raw_actors->frame_clock,
                                           hooks->raw_actors->opening);
        } else {
            ki_simulation_finalize(simulation);
        }
        simulation->defer_finalize = false;
    }
    finishing_scene_tick(runtime, hooks, simulation);
    if (hooks && hooks->motion) {
        hooks->motion(hooks->context, simulation);
    }
    if (finish_mesh) {
        /* Particles sample the old deck at 08528 before the world pass. */
        ki_simulation_finish_mesh(simulation);
    }
    if (work && work->world) {
        work->world(work->context, simulation, runtime, hooks->raw_actors->frame_clock,
                    prior_shake);
    }
    if (runtime->pending_freeze) {
        runtime->freeze_ticks = runtime->pending_freeze - 1;
        runtime->pending_freeze = 0;
    } else if (runtime->freeze_ticks) {
        --runtime->freeze_ticks;
    }
    if (simulation->freeze_actors) {
        return;
    }
    for (unsigned player = 0; player < 2; player++) {
        KiCombatState *state = &runtime->players[player];
        KiFighter *fighter = &simulation->fighters[player];
        if (state->active) {
            fighter->action_visual = true;
            fighter->action_group = state->group;
            fighter->action_frame = state->frame;
            fighter->action_glow = state->glow;
            fighter->action_timer_q8 = state->timer_q8;
        }
    }
    runtime->last_attack_slot = 0;
    for (unsigned i = 0; i < 32; ++i) {
        KiAttack *hit = &runtime->attacks[i];
        if (!hit->life) {
            continue;
        }
        if (work && work->attack) {
            work->attack(work->context, i, hit);
        }
        unsigned player = hit->credit;
        if (player >= 2) {
            continue;
        }
        KiEffect *projectile = hit->owner >= 2 && hit->owner < 32 && hooks && hooks->effects
                                   ? &hooks->effects->actors[hit->owner]
                                   : NULL;
        if (hit->owner >= 2 && (!projectile || projectile->type != 18)) {
            continue;
        }
        if (hit->owner < 2 && hit->owner != player) {
            continue;
        }
        if (hit->life != 0xf0) {
            --hit->life;
        }
        /* 09394: an older attack box can still credit the original shooter
         * after another box from the same projectile has been reflected.
         * Age that box normally, but never let it hit the projectile's owner. */
        if (projectile && projectile->owner == 1 - player) {
            continue;
        }
        if (runtime->commands[1 - player].invulnerability) {
            continue; /* 08d2c before expiry cleanup. */
        }
        if (!hit->life && !projectile) {
            runtime->guards[1 - player].source = 0;
        }
        KiFighter physical =
            projectile ? projectile_fighter(projectile) : simulation->fighters[player];
        KiActorCommands command = projectile
                                      ? (KiActorCommands){.attack_class = projectile->attack_class,
                                                          .attack_slot = projectile->attack_slot}
                                      : runtime->commands[player];
        if (projectile && (projectile->kind == 21 || projectile->kind == 22) &&
            projectile->character == KI_CHARACTER_SABREWULF) {
            /* 052DC stores the orbit target at +A8. 09234 reads
             * its third byte as priority even during bat flight. */
            command.priority = (uint8_t)((uint32_t)projectile->saved_x >> 16);
        }
        uint8_t *response =
            hooks && (!hooks->match_clock || *hooks->match_clock) ? hooks->contact_response : NULL;
        if (attack_contacts_victim(runtime, simulation, hit, &physical, &command, response, work)) {
            /* 091f4–091fc: the last clock byte has to reach zero before
             * contact is suppressed. Attack lifetime still advances above. */
            if (hooks && hooks->match_clock && !*hooks->match_clock) {
                continue;
            }
            if (projectile && runtime->commands[1 - player].defense) {
                /* 093a8–093c0: extinguish a stationary flame without changing
                 * its owner, even while the defender has an active status. */
                if (projectile->kind == 11) {
                    projectile->count = 1;
                    continue;
                }
                unsigned speed = ((unsigned)(uint16_t)projectile->speed *
                                  runtime->commands[1 - player].defense) >>
                                 6;
                projectile->speed = speed > 0x1800 ? 0x1800 : speed;
                projectile->dx = -projectile->dx;
                projectile->dz = -projectile->dz;
                projectile->facing = -projectile->facing;
                projectile->owner ^= 1;
                hit->credit ^= 1;
                continue;
            }
            /* 09428–09444: after reflection, Cinder's exact mode9 passes
             * owned projectiles through without consuming their attack. */
            if (projectile && simulation->fighters[1 - player].character == KI_CHARACTER_CINDER &&
                runtime->commands[1 - player].render_flags == 9) {
                continue;
            }
            /* 09448–09478: kind11 can damage only without a status
             * countdown or on its residue 1. */
            if (projectile && projectile->kind == 11) {
                unsigned ticks = hooks->effects->status[1 - player].ticks;
                if (ticks && (ticks & 3) != 1) {
                    continue;
                }
            }
            /* 09498/094a0 are bypassed by kind11: retain the attack through expiry. */
            if (!projectile || projectile->kind != 11) {
                runtime->last_attack_slot = i + 1;
                hit->life = 0;
            }
            KiCombatState *state = &runtime->players[player];
            state->hit_connected = 1;
            state->confirm_ticks = 12;
            ++state->hits;
            state->flags |= 192;
            if (projectile) {
                projectile->flags |= 192;
            }
            apply_hit(runtime, hooks, simulation, player, hit->type, projectile);
        }
    }
    for (unsigned player = 0; player < 2; ++player) {
        unsigned slot = runtime->commands[player].attack_slot;
        runtime->players[player].hit_life = slot && runtime->attacks[slot - 1].owner == player
                                                ? runtime->attacks[slot - 1].life
                                                : 0;
    }
}

unsigned ki_combat_debug_state(const KiCombatRuntime *runtime, const KiSimulation *simulation,
                               KiDebugPolygon *out, unsigned cap) {
    unsigned count = 0;
    for (unsigned player = 0; player < 2; player++) {
        const KiFighter *fighter = &simulation->fighters[player];
        const KiCombatState *state = &runtime->players[player];
        for (unsigned type = 0; type < 2; type++) {
            if (type && (!state->hit_life && !state->confirm_ticks)) {
                continue;
            }
            if (count >= cap) {
                return count;
            }
            const int16_t *xy =
                type ? state->hit_xy : fighter_hurt_polygon(runtime, player, fighter);
            KiDebugPolygon *polygon = &out[count++];
            *polygon = (KiDebugPolygon){.count = 4,
                                        .player = player,
                                        .kind = type ? KI_DEBUG_ATTACK : KI_DEBUG_HURT,
                                        .active = type ? state->hit_life != 0 : 1};
            for (unsigned i = 0; i < 4; i++) {
                int32_t x, y;
                if (simulation->stage == KI1_STAGE_CANYON ||
                    simulation->stage == KI1_STAGE_COLISEUM ||
                    simulation->stage == KI1_STAGE_DESERT_ROOFTOP ||
                    simulation->stage == KI1_STAGE_SKY_PLATFORM) {
                    int32_t point[3] = {0};
                    ki_simulation_project_point(
                        simulation, fighter->x_q8 + fighter->facing * xy[2 * i] * 256,
                        fighter->elevation_q8 - xy[2 * i + 1] * 256, 68608, point);
                    x = point[0];
                    y = point[1];
                } else {
                    ki_projection_q16(fighter->x_q8 + fighter->facing * xy[2 * i] * 256,
                                      fighter->elevation_q8 - xy[2 * i + 1] * 256,
                                      simulation->camera_x_q8, simulation->camera_y_q8, &x, &y);
                }
                polygon->x[i] = (x + 32768) >> 16;
                polygon->y[i] = (y + 32768) >> 16;
            }
        }
    }
    return count;
}

#include "core/combat/legacy.inc"
