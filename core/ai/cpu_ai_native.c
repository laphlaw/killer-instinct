/* The bridge between the arcade AI routines and the game's state, declared in
 * cpu_ai_native.h: actor views, readers for data, actor bytes and pool
 * objects on each kind of stage, write-back of decisions, and the raw tick. */

#include "core/ai/cpu_ai_native.h"
#include <limits.h>
#include "core/ai/cpu_ai_data.h"
#include "core/stages.h"
#include <assert.h>
#include <string.h>

static void setup_fighters(KiGame *game, const int32_t (*actors)[6]) {
    KiSimulation *s = &game->simulation;
    for (unsigned i = 0; i < 2; i++) {
        s->fighters[i].x_q8 = actors[i][1];
        s->fighters[i].depth_q8 = actors[i][2] - 68608;
        s->fighters[i].elevation_q8 = actors[i][3];
    }
    ki_simulation_snap_camera(s);
    memcpy(s->prior_fighters, s->fighters, sizeof s->prior_fighters);
}

bool ki_cpu_ai_native_flat_setup(KiGame *game) {
    if (!game || game->simulation.tick) {
        return false;
    }
    const int32_t (*actors)[6] = ki_cpu_ai_flat_actors(game->simulation.stage);
    if (!actors) {
        return false;
    }
    setup_fighters(game, actors);
    return true;
}

bool ki_cpu_ai_native_castle_setup(KiGame *game) {
    if (!game || game->simulation.stage != KI1_STAGE_CASTLE_INTERIOR || game->simulation.tick) {
        return false;
    }
    const int32_t (*actors)[6] = ki_cpu_ai_castle_actors();
    for (unsigned i = 2; i < 6; i++) {
        if (game->effects.actors[i].type) {
            return false;
        }
    }
    /* E7A8..E840 installs the two player starts and four scenery
     * objects before the pool's first free-slot search. Background
     * rendering owns the scenery artwork. */
    setup_fighters(game, actors);
    for (unsigned i = 2; i < 6; i++) {
        game->effects.actors[i] = (KiEffect){.type = actors[i][0],
                                             .x = actors[i][1],
                                             .z = actors[i][2],
                                             .y = actors[i][3],
                                             .variant = (uint8_t)actors[i][4],
                                             .style = (uint8_t)actors[i][5],
                                             .rate = 0x01000100u};
    }
    return true;
}

static uint32_t read_cancel(void *context) {
    const KiCancelState *cancel = context;
    return (uint32_t)(cancel->mask & 0xffffu) | ((uint32_t)(cancel->pressed & 0xffffu) << 16);
}

static void write_cancel(void *context, uint32_t value) {
    KiCancelState *cancel = context;
    cancel->mask = value & 0xffffu;
    cancel->pressed = value >> 16;
}

static bool unavailable_group(void *context, unsigned slot, uint8_t *value) {
    (void)context;
    (void)slot;
    (void)value;
    return false; /* No game field is known to hold +0x34 for Eyedol's check. */
}

KiCpuAiNativeResult ki_cpu_ai_native_begin(KiCpuAiNativeContext *ctx) {
    assert(ctx && ctx->combat && ctx->simulation && ctx->state && ctx->output14 &&
           ctx->entry_globals && ctx->self_slot < 2);
    KiCombatRuntime *combat = ctx->combat;
    const KiSimulation *simulation = ctx->simulation;
    /* Only the fields entry and interruption read are filled. The view stays
     * local, so the partly filled actors never reach later steps. */
    KiCpuAiVmActor actors[2] = {{0}, {0}};
    KiCpuAiEntryContext entry = {.state = ctx->state,
                                 .output = ctx->output14,
                                 .actors = actors,
                                 .globals = ctx->entry_globals,
                                 .self_slot = ctx->self_slot};
    KiCpuAiVmGlobals globals = {.distance = simulation->separation_distance_q8};
    KiCpuAiInterruptContext interrupt = {.state = ctx->state,
                                         .output = ctx->output14,
                                         .actors = actors,
                                         .self_slot = ctx->self_slot,
                                         .self_hint = &combat->ai_actors[ctx->self_slot].hint,
                                         .self_script = &combat->players[ctx->self_slot].script,
                                         .globals = &globals,
                                         .interrupt_globals = ctx->interrupt_globals,
                                         .read_byte = ki_cpu_ai_data_read_byte,
                                         .random = ctx->random,
                                         .random_context = ctx->random_context,
                                         .random_checked = ctx->random_checked,
                                         .read_field_60 = read_cancel,
                                         .write_field_60 = write_cancel,
                                         .field_60_context = &combat->cancels[ctx->self_slot],
                                         .read_group_34 = ctx->read_group_34 ? ctx->read_group_34
                                                                             : unavailable_group,
                                         .group_read_context = ctx->group_read_context};
    for (unsigned slot = 0; slot < 2; ++slot) {
        const KiFighter *fighter = &simulation->fighters[slot];
        const KiCombatState *state = &combat->players[slot];
        const KiVitalState *vitals = &combat->vitals[slot];
        const KiGuardState *guard = &combat->guards[slot];
        assert(fighter->character < KI_CHARACTER_COUNT);
        actors[slot] =
            (KiCpuAiVmActor){.character = (uint8_t)ki_character_original(fighter->character),
                             .flags = (uint8_t)state->flags,
                             .action_mask = (uint8_t)fighter->action_mask,
                             .life = (uint16_t)vitals->life_q8,
                             .second_bar = (uint8_t)vitals->second_bar,
                             .height = fighter->shadow_height_q8,
                             .command_gate = (uint8_t)state->command_gate,
                             .danger = (uint8_t)vitals->danger};
        entry.history[slot] =
            (KiCpuAiEntryHistoryView){.source = (uint8_t)guard->source,
                                      .kind = (uint8_t)guard->kind,
                                      .ticks = (uint8_t)guard->ticks,
                                      .source_air = guard->source_air,
                                      .history_cursor = &combat->ai_actors[slot].history_cursor};
        interrupt.views[slot] =
            (KiCpuAiInterruptActor){.guard_interrupt = fighter->guard_interrupt ? 2 : 0,
                                    .finish = combat->commands[slot].finish,
                                    .threat_ticks = (uint8_t)guard->ticks};
    }
    KiCpuAiNativeResult result = {.entry = ki_cpu_ai_entry_begin(&entry)};
    if (result.entry.status != KI_CPU_AI_ENTRY_READY) {
        return result;
    }
    interrupt.views[ctx->self_slot].history_cursor =
        combat->ai_actors[ctx->self_slot].history_cursor;
    result.interruption_ran = true;
    result.interruption = ki_cpu_ai_interrupt_evaluate(&interrupt);
    return result;
}

KiCpuAiNativeResult ki_cpu_ai_native_begin_game(KiCpuAiNativeGameContext *ctx) {
    assert(ctx && ctx->game && ctx->self_slot < 2);
    KiGame *game = ctx->game;
    KiCpuAiNativeSharedGlobals *shared = &game->cpu_ai_globals;
    uint8_t raw_adjustment = shared->difficulty.adjustment;
    int32_t adjustment =
        raw_adjustment < 128u ? (int32_t)raw_adjustment : (int32_t)raw_adjustment - 256;
    KiCpuAiEntryGlobals entry = {.round_ticks = ctx->round_ticks,
                                 .result_owner = ctx->result_owner,
                                 .cpu_p1 = game->combat.cpu_mask & 1u ? 16 : 0,
                                 .cpu_p2 = game->combat.cpu_mask & 2u ? 16 : 0,
                                 .global_danger = &shared->global_danger,
                                 .selection_latch = &shared->selection_latch[0]};
    KiCpuAiInterruptGlobals interrupt = {.effective_level = shared->difficulty.effective_level,
                                         .adjustment = (int8_t)adjustment,
                                         .breaker_frequency = game->combat.cpu_breaker_frequency,
                                         .breaker_delay =
                                             &game->combat.cpu_breaker_delay[ctx->self_slot],
                                         .special_actor = shared->difficulty.special_actor,
                                         .opponent_size = &shared->opponent_size};
    KiCpuAiNativeContext native = {.combat = &game->combat,
                                   .simulation = &game->simulation,
                                   .state = &game->cpu_ai_state,
                                   .output14 = game->cpu_ai_output,
                                   .entry_globals = &entry,
                                   .interrupt_globals = &interrupt,
                                   .random = ctx->random,
                                   .random_context = ctx->random_context,
                                   .self_slot = ctx->self_slot,
                                   .random_checked = ctx->random_checked,
                                   .read_group_34 = ctx->read_group_34,
                                   .group_read_context = ctx->group_read_context};
    return ki_cpu_ai_native_begin(&native);
}

/* The arcade maps logical page 0 to RAM at 0x88090000 through the TLB (MAME
 * kinst `map 1`). On the first call after the global reset T9 is 0, so the
 * reads at f29c/f368 of a zero script pointer +1 load 0x88090001. That byte
 * is palette scratch, not stage data. On stages 0 and 3 during a fight it is
 * 0, so this reader returns 0 there. That holds only for those stages; the
 * game does not yet model when the palette code writes the byte. Every
 * other address reads the compiled banks. */
static bool engine_read_byte(void *context, uint32_t address, uint8_t *value) {
    const KiSimulation *simulation = context;
    /* Mountain Temple here includes every KI2 stage. */
    if (address == 1u && (simulation->stage == KI1_STAGE_BOXING_GYM ||
                          simulation->stage == KI1_STAGE_MOUNTAIN_TEMPLE)) {
        *value = 0;
        return true;
    }
    return ki_cpu_ai_data_read_byte(NULL, address, value);
}

static int32_t native_signed_word(uint32_t word) {
    return word <= INT32_MAX ? (int32_t)word : -1 - (int32_t)(UINT32_MAX - word);
}

/* The LBU at FB30 comes after the three operand reads. Five offsets are
 * known to match a game field: +2C, +55, +5F, +95 and +BB. Any other offset
 * returns false. */
static bool engine_read_actor_byte(void *context, unsigned slot, uint8_t offset, uint8_t *value) {
    const KiCombatRuntime *combat = context;
    if (slot >= 2 || !value) {
        return false;
    }
    switch (offset) {
    case 0x2c:
        *value = (uint8_t)combat->players[slot].flags;
        return true;
    case 0x55:
        if (combat->vitals[slot].life_q8 > UINT16_MAX) {
            return false;
        }
        *value = (uint8_t)(combat->vitals[slot].life_q8 >> 8);
        return true;
    case 0x5f:
        if (combat->guards[slot].ticks > UINT8_MAX) {
            return false;
        }
        *value = (uint8_t)combat->guards[slot].ticks;
        return true;
    case 0x95:
        *value = combat->commands[slot].render_flags;
        return true;
    case 0xbb:
        *value = combat->commands[slot].charge_count;
        return true;
    default:
        return false;
    }
}

/* Answers the scan's loads (FE68) from the game's fighters and effects, at
 * the moment of each load. Type, kind and owner are answered for any type
 * 18 effect. Positions are answered only for Sabrewulf's kind 22, the case
 * checked against the arcade; other objects stop the scan at FED4. Blood
 * effects use a facing of 2/-2 and are not converted here. */
static bool engine_read_object_field(void *context, unsigned index, uint8_t offset, unsigned width,
                                     uint32_t *value) {
    const KiGame *game = context;
    if (index >= 32 || !value) {
        return false;
    }
    if (index < 2) {
        if (width != 4) {
            return false;
        }
        const KiFighter *fighter = &game->simulation.fighters[index];
        switch (offset) {
        case 0x68:
            *value = (uint32_t)fighter->screen_x_q16;
            return true;
        case 4:
            *value = (uint32_t)fighter->x_q8;
            return true;
        case 8:
            *value = (uint32_t)fighter->depth_q8 + UINT32_C(68608);
            return true;
        default:
            return false;
        }
    }
    const KiEffect *effect = &game->effects.actors[index];
    if (width == 1 && offset == 0) {
        if (effect->type > UINT8_MAX) {
            return false;
        }
        *value = effect->type;
        return true;
    }
    if (effect->type != 18) {
        return false;
    }
    if (width == 1 && offset == 0x61) {
        *value = effect->kind;
        return true;
    }
    if (width == 1 && offset == 0x54) {
        *value = effect->owner;
        return true;
    }
    /* The port's limit, not the arcade's: the scan reads +68 first, after the
     * kind and owner checks, so other geometry stops at FED4. */
    if (effect->kind != 22 || effect->character != KI_CHARACTER_SABREWULF) {
        return false;
    }
    if (width == 4) {
        switch (offset) {
        case 0x68:
            *value = (uint32_t)effect->sx;
            return true;
        case 4:
            *value = (uint32_t)effect->x;
            return true;
        case 8:
            *value = (uint32_t)effect->z;
            return true;
        default:
            return false;
        }
    }
    if (width != 1) {
        return false;
    }
    if (offset == 0x24) {
        if (effect->facing != -1 && effect->facing != 1) {
            return false;
        }
        *value = effect->facing < 0 ? 0xfeu : 2u;
        return true;
    }
    if (offset == 0x8a) {
        *value = effect->attack_class;
        return true;
    }
    return false;
}

typedef struct {
    KiCpuAiVmReadByte read;
    void *context;
} ProjectedLogicalRead;

static bool engine_projected_read_byte(void *context, uint32_t address, uint8_t *value) {
    ProjectedLogicalRead *read = context;
    if (address == 1u) {
        return read->read && read->read(read->context, address, value);
    }
    return ki_cpu_ai_data_read_byte(NULL, address, value);
}

static bool engine_arcade_read_byte(void *context, uint32_t address, uint8_t *value) {
    ProjectedLogicalRead *read = context;
    /* Logical bytes 0..7 come from the caller, for example the first
     * doubleword stored by the SD at 0x88002020. A failed read stops. */
    if (address < 8u) {
        return read->read && read->read(read->context, address, value);
    }
    return ki_cpu_ai_data_read_byte(NULL, address, value);
}

static bool engine_projected_object_field(void *context, unsigned index, uint8_t offset,
                                          unsigned width, uint32_t *value) {
    const KiGame *game = context;
    if (index < 2 && width == 4 && value) {
        if (offset == 4) {
            *value = 0u - (uint32_t)game->simulation.fighters[index].x_q8;
            return true;
        }
        if (offset == 8) {
            *value = 0u - (uint32_t)game->simulation.fighters[index].depth_q8;
            return true;
        }
    }
    /* Pool type, kind and owner still work, but projectile positions are not
     * given on projected stages: the Sabrewulf mapping was checked only on
     * flat stages. */
    if (index >= 2 && width == 4) {
        return false;
    }
    return engine_read_object_field(context, index, offset, width, value);
}

/* The arcade AI mode reads the game's real projectile positions. The scan
 * still applies the arcade's type, kind and owner checks in arcade order;
 * the readers above stay limited to the cases checked against the arcade.
 * Type 18 effects keep facing as +/-1 and x, z, sx and attack_class in their
 * own fields, read as they are, not updated first. Whether the game creates
 * and moves projectiles at the same point in the tick as the arcade has not
 * been checked. */
static bool engine_arcade_object_field(void *context, unsigned index, uint8_t offset,
                                       unsigned width, uint32_t *value) {
    const KiGame *game = context;
    if (!game || index >= 32 || !value) {
        return false;
    }
    unsigned stage = game->simulation.stage;
    bool mirrored = stage == KI1_STAGE_CASTLE_ROOFTOP || stage == KI1_STAGE_CHICAGO_ROOFTOP ||
                    stage == KI1_STAGE_DESERT_ROOFTOP;
    if (index < 2) {
        return mirrored ? engine_projected_object_field(context, index, offset, width, value)
                        : engine_read_object_field(context, index, offset, width, value);
    }
    if (width == 1 && (offset == 0 || offset == 0x61 || offset == 0x54)) {
        return engine_read_object_field(context, index, offset, width, value);
    }
    const KiEffect *effect = &game->effects.actors[index];
    if (effect->type != 18 || effect->character >= KI_CHARACTER_COUNT) {
        return false;
    }
    if (width == 4) {
        switch (offset) {
        case 0x68:
            *value = (uint32_t)effect->sx;
            return true;
        case 4:
            *value = mirrored ? 0u - (uint32_t)effect->x : (uint32_t)effect->x;
            return true;
        /* Effect z already includes the 68608 origin, unlike depth_q8. */
        case 8:
            *value = mirrored ? 68608u - (uint32_t)effect->z : (uint32_t)effect->z;
            return true;
        default:
            return false;
        }
    }
    if (width != 1) {
        return false;
    }
    if (offset == 0x24) {
        if (effect->facing != -1 && effect->facing != 1) {
            return false;
        }
        *value = effect->facing < 0 ? 0xfeu : 2u;
        return true;
    }
    if (offset == 0x8a) {
        *value = effect->attack_class;
        return true;
    }
    return false;
}

static KiCpuAiEngineResult native_engine_game(KiCpuAiNativeEngineContext *ctx,
                                              unsigned projected_stage, KiCpuAiVmReadByte reader,
                                              void *reader_context,
                                              KiCpuAiPolicyReadByte policy_read,
                                              void *policy_context, bool arcade_pool,
                                              const KiCpuAiMask50Borrow *mask50) {
    assert(ctx && ctx->boundary.game && ctx->boundary.self_slot < 2);
    KiCpuAiNativeGameContext *boundary = &ctx->boundary;
    KiGame *game = boundary->game;
    KiCombatRuntime *combat = &game->combat;
    KiSimulation *simulation = &game->simulation;
    /* Flat and layered stages use X and Z-68608; stages 6, 7 and 8 mirror the
     * world axes. The AI code (eb00..11000) reads only those words, never the
     * stage number. */
    bool mirrored = projected_stage == KI1_STAGE_CASTLE_ROOFTOP ||
                    projected_stage == KI1_STAGE_CHICAGO_ROOFTOP ||
                    projected_stage == KI1_STAGE_DESERT_ROOFTOP;
    /* Mountain Temple here includes every KI2 stage. */
    const bool admitted = projected_stage ? simulation->stage == projected_stage
                                          : simulation->stage == KI1_STAGE_BOXING_GYM ||
                                                simulation->stage == KI1_STAGE_MOUNTAIN_TEMPLE;
    assert(admitted);
    unsigned self_slot = boundary->self_slot;
    unsigned other_slot = 1u - self_slot;
    KiCpuAiNativeSharedGlobals *shared = &game->cpu_ai_globals;
    uint8_t raw_adjustment = shared->difficulty.adjustment;
    int32_t adjustment =
        raw_adjustment < 128u ? (int32_t)raw_adjustment : (int32_t)raw_adjustment - 256;
    KiCpuAiEntryGlobals entry_globals = {.round_ticks = boundary->round_ticks,
                                         .result_owner = boundary->result_owner,
                                         .cpu_p1 = game->combat.cpu_mask & 1u ? 16 : 0,
                                         .cpu_p2 = game->combat.cpu_mask & 2u ? 16 : 0,
                                         .global_danger = &shared->global_danger,
                                         .selection_latch = &shared->selection_latch[0]};
    KiCpuAiInterruptGlobals interrupt_globals = {
        .effective_level = shared->difficulty.effective_level,
        .adjustment = (int8_t)adjustment,
        .breaker_frequency = game->combat.cpu_breaker_frequency,
        .breaker_delay = &combat->cpu_breaker_delay[self_slot],
        .special_actor = shared->difficulty.special_actor,
        .opponent_size = &shared->opponent_size};
    const uint8_t *reserved = game->cpu_ai_state.reserved;
    KiCpuAiVmActor actors[2];
    KiCpuAiVmDirectContext vm = {
        .record = &game->cpu_ai_state.records[self_slot],
        .actors = actors,
        .self_slot = self_slot,
        .globals = {.distance = simulation->separation_distance_q8,
                    .world_axis_x = ctx->world_axis_x,
                    .world_axis_z = ctx->world_axis_z,
                    .finishing_type =
                        (uint16_t)((uint32_t)reserved[8] | ((uint32_t)reserved[9] << 8)),
                    .ultra_mode =
                        (uint16_t)((uint32_t)reserved[10] | ((uint32_t)reserved[11] << 8)),
                    .danger_lock = ctx->danger_lock,
                    .result_ticks = ctx->result_ticks},
        .read_byte = reader,
        .read_context = reader_context,
        .random = boundary->random,
        .random_context = boundary->random_context,
        .random_checked = boundary->random_checked};
    KiCpuAiEntryContext entry = {.state = &game->cpu_ai_state,
                                 .output = game->cpu_ai_output,
                                 .actors = actors,
                                 .globals = &entry_globals,
                                 .self_slot = self_slot};
    KiCpuAiInterruptContext interrupt = {
        .state = &game->cpu_ai_state,
        .output = game->cpu_ai_output,
        .actors = actors,
        .self_slot = self_slot,
        .self_hint = &combat->ai_actors[self_slot].hint,
        .self_script = &combat->players[self_slot].script,
        .globals = &vm.globals,
        .interrupt_globals = &interrupt_globals,
        .read_byte = reader,
        .read_context = reader_context,
        .random = boundary->random,
        .random_context = boundary->random_context,
        .random_checked = boundary->random_checked,
        .read_field_60 = read_cancel,
        .write_field_60 = write_cancel,
        .field_60_context = &combat->cancels[self_slot],
        .read_group_34 = boundary->read_group_34 ? boundary->read_group_34 : unavailable_group,
        .group_read_context = boundary->group_read_context};
    for (unsigned slot = 0; slot < 2; ++slot) {
        const KiFighter *fighter = &simulation->fighters[slot];
        const KiCombatState *state = &combat->players[slot];
        const KiVitalState *vitals = &combat->vitals[slot];
        const KiActorCommands *commands = &combat->commands[slot];
        const KiGuardState *guard = &combat->guards[slot];
        assert(fighter->character < KI_CHARACTER_COUNT &&
               (fighter->facing == -1 || fighter->facing == 1));
        actors[slot] =
            (KiCpuAiVmActor){.screen_x = (uint32_t)fighter->screen_x_q16,
                             .motion_axis_x = mirrored ? 0u - (uint32_t)fighter->motion_axis_x
                                                       : (uint32_t)fighter->motion_axis_x,
                             .motion_axis_z = mirrored ? 0u - (uint32_t)fighter->motion_axis_z
                                                       : (uint32_t)fighter->motion_axis_z,
                             .velocity_y = fighter->velocity_y_q8,
                             .height = fighter->shadow_height_q8,
                             .life = (uint16_t)vitals->life_q8,
                             .character = (uint8_t)ki_character_original(fighter->character),
                             .facing = fighter->facing < 0 ? 0xfeu : 2u,
                             .flags = (uint8_t)state->flags,
                             .received_metadata = commands->received_metadata,
                             .action_mask = (uint8_t)fighter->action_mask,
                             .hits = commands->hits,
                             .second_bar = (uint8_t)vitals->second_bar,
                             .command_gate = (uint8_t)state->command_gate,
                             .queued_action = commands->queued_action,
                             .danger = (uint8_t)vitals->danger,
                             .cooldown = combat->ai_actors[slot].hint.cooldown};
        entry.history[slot] =
            (KiCpuAiEntryHistoryView){.source = (uint8_t)guard->source,
                                      .kind = (uint8_t)guard->kind,
                                      .ticks = (uint8_t)guard->ticks,
                                      .source_air = guard->source_air,
                                      .history_cursor = &combat->ai_actors[slot].history_cursor};
        interrupt.views[slot] =
            (KiCpuAiInterruptActor){.source_air = guard->source_air,
                                    .guard_interrupt = fighter->guard_interrupt ? 2 : 0,
                                    .finish = commands->finish,
                                    .threat_ticks = (uint8_t)guard->ticks};
    }
    const KiFighter *opponent_fighter = &simulation->fighters[other_slot];
    /* The legacy snapshot adapter already supplies raw +28. Live
     * arcade actors use world motion on flat stages as well. */
    uint16_t opponent28 = mirrored || arcade_pool ? ki_cpu_ai_actor_velocity(opponent_fighter)
                                                  : (uint16_t)opponent_fighter->velocity_x_q8;
    uint16_t opponent92 = (uint16_t)combat->vitals[other_slot].danger_ticks;
    KiCpuAiObjectsContext objects = {.record = &game->cpu_ai_state.records[self_slot],
                                     .opponent_size = &shared->opponent_size,
                                     .self_slot = self_slot,
                                     .read_field = arcade_pool ? engine_arcade_object_field
                                                   : mirrored  ? engine_projected_object_field
                                                               : engine_read_object_field,
                                     .read_context = game};
    KiCpuAiEngineContext engine = {.entry = &entry,
                                   .interrupt = &interrupt,
                                   .vm = &vm,
                                   .objects = &objects,
                                   .read_actor_byte = engine_read_actor_byte,
                                   .actor_read_context = combat,
                                   .opponent_field_28 = &opponent28,
                                   .opponent_danger_ticks = &opponent92,
                                   .self_boundary_hold =
                                       &simulation->fighters[self_slot].boundary_hold,
                                   .cycles = ctx->cycles};
    KiCpuAiEngineResult result =
        mask50 ? ki_cpu_ai_engine_call_with_mask50_cycles(&engine, mask50)
               : ki_cpu_ai_engine_call_with_policy_read(&engine, policy_read, policy_context);
    /* Write the actor copies back, also after a stop, since nothing else saw
     * them during the call. D8 is already in the hint. */
    for (unsigned slot = 0; slot < 2; ++slot) {
        KiFighter *fighter = &simulation->fighters[slot];
        const KiCpuAiVmActor *actor = &actors[slot];
        assert(actor->facing == 2u || actor->facing == 0xfeu);
        combat->commands[slot].queued_action = actor->queued_action;
        combat->commands[slot].received_metadata = actor->received_metadata;
        int facing = actor->facing == 2u ? 1 : -1;
        if ((mirrored || arcade_pool) && facing != fighter->facing) {
            fighter->velocity_x_q8 = native_signed_word(0u - (uint32_t)fighter->velocity_x_q8);
        }
        fighter->facing = facing;
        fighter->motion_axis_x =
            native_signed_word(mirrored ? 0u - actor->motion_axis_x : actor->motion_axis_x);
        fighter->motion_axis_z =
            native_signed_word(mirrored ? 0u - actor->motion_axis_z : actor->motion_axis_z);
    }
    return result;
}

KiCpuAiEngineResult ki_cpu_ai_native_engine_game(KiCpuAiNativeEngineContext *ctx) {
    assert(ctx && ctx->boundary.game);
    return native_engine_game(ctx, 0, engine_read_byte, &ctx->boundary.game->simulation, NULL, NULL,
                              false, NULL);
}

typedef struct {
    KiCpuAiClock *clock;
    KiCpuAiCycles path;
    uint32_t resume;
} ClockedCall;

static void remember_return(void *context, KiCpuAiCyclesBlock block) {
    ClockedCall *call = context;
    /* The final span through the JAL delay slot ends at its return PC. */
    call->resume = block.end_pc;
}

static bool clocked_draw(void *context, uint32_t *value) {
    ClockedCall *call = context;
    KiCpuAiClock *clock = call->clock;
    KiCpuAiCycles *path = &call->path;
    ki_cpu_ai_cycles_finish(path, 0x88005bdcu);
    if (path->status != KI_CPU_AI_CYCLES_COMPLETE || !path->blocks) {
        clock->failure_pc = path->failure_pc ? path->failure_pc : path->next_pc;
        return false;
    }
    /* MAME R4600 DRC. From 5BDC through the MFC0 sample costs seven
     * cycles. A previous sample additionally owes six through the return.
     * Keep full cycles until the shift, including the odd half of Count. */
    uint64_t from = clock->draws ? clock->last_sample_cycles : clock->entry_cycles;
    uint64_t helper = clock->draws ? 13 : 7;
    if (from < clock->count_epoch || UINT64_MAX - from < helper ||
        UINT64_MAX - from - helper < path->elapsed_cycles) {
        clock->failure_pc = 0x88005bf0u;
        return false;
    }
    clock->last_sample_cycles = from + helper + path->elapsed_cycles;
    uint32_t count = (uint32_t)((clock->last_sample_cycles - clock->count_epoch) >> 1);
    *value = ki_cpu_ai_random_advance(&clock->rng_state, count);
    ++clock->draws;
    *path = (KiCpuAiCycles){.observe = remember_return, .context = call, .extended_history = 1};
    ki_cpu_ai_cycles_begin(path, call->resume);
    return true;
}

static KiCpuAiEngineResult clocked_engine(const KiCpuAiNativeEngineContext *context,
                                          KiCpuAiClock *clock, ProjectedLogicalRead *logical) {
    assert(context && context->boundary.game && context->boundary.self_slot < 2 && clock);
    clock->draws = clock->failure_pc = 0;
    clock->last_sample_cycles = clock->return_cycles = 0;
    ClockedCall call = {.clock = clock};
    call.path =
        (KiCpuAiCycles){.observe = remember_return, .context = &call, .extended_history = 1};
    ki_cpu_ai_cycles_begin(&call.path, 0x8800ebacu);
    KiCpuAiNativeEngineContext ctx = *context;
    ctx.cycles = &call.path;
    ctx.boundary.random = NULL;
    ctx.boundary.random_checked = clocked_draw;
    ctx.boundary.random_context = &call;
    unsigned slot = ctx.boundary.self_slot;
    KiSimulation *sim = &ctx.boundary.game->simulation;
    KiCpuAiMask50Borrow mask = {slot, &sim->fighters[slot].action_mask};
    KiCpuAiEngineResult result =
        logical ? native_engine_game(&ctx, sim->stage, engine_arcade_read_byte, logical, NULL, NULL,
                                     true, &mask)
                : native_engine_game(&ctx, 0, engine_read_byte, sim, NULL, NULL, false, &mask);
    KiCpuAiCycles *path = &call.path;
    /* Both epilogues restore RA, V1 and SP, then JR with its delay slot. */
    uint32_t pc = path->next_pc;
    if (result.event != KI_CPU_AI_ENGINE_UNSUPPORTED && (pc == 0x8800eb98u || pc == 0x8800f3ecu)) {
        uint32_t caller = slot ? 0x88000918u : 0x88000900u;
        ki_cpu_ai_cycles_span(path, pc, pc + 20u, caller);
        ki_cpu_ai_cycles_finish(path, caller);
        uint64_t from = clock->draws ? clock->last_sample_cycles : clock->entry_cycles;
        uint64_t tail = clock->draws ? 6 : 0;
        if (path->status == KI_CPU_AI_CYCLES_COMPLETE && from >= clock->count_epoch &&
            UINT64_MAX - from >= tail && UINT64_MAX - from - tail >= path->elapsed_cycles) {
            clock->return_cycles = from + tail + path->elapsed_cycles;
        }
    }
    return result;
}

KiCpuAiEngineResult ki_cpu_ai_native_engine_clocked(const KiCpuAiNativeEngineContext *context,
                                                    KiCpuAiClock *clock) {
    return clocked_engine(context, clock, NULL);
}

static KiCpuAiEngineResult native_engine_explicit_stage(
    KiCpuAiNativeEngineContext *ctx, unsigned stage, KiCpuAiVmReadByte read_logical1,
    void *read_context, KiCpuAiPolicyReadByte policy_read, void *policy_context, bool arcade_pool) {
    assert(ctx && ctx->boundary.game && ctx->boundary.self_slot < 2);
    const KiSimulation *s = &ctx->boundary.game->simulation;
    if (s->stage != stage) {
        return (KiCpuAiEngineResult){.event = KI_CPU_AI_ENGINE_UNSUPPORTED,
                                     .stage = KI_CPU_AI_ENGINE_ENTRY,
                                     .source_address = 0x88000854u,
                                     .read_address = 0x88086238u};
    }
    ProjectedLogicalRead read = {read_logical1, read_context};
    return native_engine_game(ctx, stage,
                              arcade_pool ? engine_arcade_read_byte : engine_projected_read_byte,
                              &read, policy_read, policy_context, arcade_pool, NULL);
}

KiCpuAiEngineResult ki_cpu_ai_native_engine_castle_rooftop(KiCpuAiNativeEngineContext *ctx,
                                                           KiCpuAiVmReadByte read_logical1,
                                                           void *read_context) {
    return native_engine_explicit_stage(ctx, 6, read_logical1, read_context, NULL, NULL, false);
}

KiCpuAiEngineResult ki_cpu_ai_native_engine_desert_rooftop(KiCpuAiNativeEngineContext *ctx,
                                                           KiCpuAiVmReadByte read_logical1,
                                                           void *read_context) {
    return native_engine_explicit_stage(ctx, 8, read_logical1, read_context, NULL, NULL, false);
}

KiCpuAiEngineResult ki_cpu_ai_native_engine_desert_rooftop_with_policy_read(
    KiCpuAiNativeEngineContext *ctx, KiCpuAiVmReadByte reader, void *context,
    KiCpuAiPolicyReadByte policy_read, void *policy_context) {
    return native_engine_explicit_stage(ctx, 8, reader, context, policy_read, policy_context,
                                        false);
}

KiCpuAiEngineResult ki_cpu_ai_native_engine_lava_bridge(KiCpuAiNativeEngineContext *ctx,
                                                        KiCpuAiVmReadByte reader, void *context) {
    return native_engine_explicit_stage(ctx, 14, reader, context, NULL, NULL, false);
}

KiCpuAiEngineResult ki_cpu_ai_native_engine_lava_bridge_with_policy_read(
    KiCpuAiNativeEngineContext *ctx, KiCpuAiVmReadByte reader, void *context,
    KiCpuAiPolicyReadByte policy_read, void *policy_context) {
    return native_engine_explicit_stage(ctx, 14, reader, context, policy_read, policy_context,
                                        false);
}

static bool arcade_stage(unsigned stage) {
    /* Stages whose actor positions map onto the arcade's X/Z. The arcade's
     * axis code (1A1E8) reads X/Z only, never the stage number. The game's
     * stage is not changed. */
    switch (stage) {
    case KI1_STAGE_BOXING_GYM:
    case KI1_STAGE_CASTLE_INTERIOR:
    case KI1_STAGE_CHICAGO_ALLEY:
    case KI1_STAGE_MOUNTAIN_TEMPLE: /* Also every KI2 stage. */
    case KI1_STAGE_CASTLE_ENTRANCE:
    case KI1_STAGE_CANYON:
    case KI1_STAGE_TIGER_SHRINE:
    case KI1_STAGE_MOUNTAIN_SHRINE:
    case KI1_STAGE_ALTAR:
    case KI1_STAGE_SKULL_CHAMBER:
    case KI1_STAGE_LAVA_BRIDGE:
    case KI1_STAGE_INDUSTRIAL_WAREHOUSE:
    case KI1_STAGE_COLISEUM:
    case KI1_STAGE_CASTLE_ROOFTOP:
    case KI1_STAGE_CHICAGO_ROOFTOP:
    case KI1_STAGE_DESERT_ROOFTOP:
        return true;
    default:
        return false;
    }
}

KiCpuAiEngineResult ki_cpu_ai_native_engine_arcade_clocked(const KiCpuAiNativeEngineContext *ctx,
                                                           KiCpuAiClock *clock,
                                                           KiCpuAiVmReadByte reader,
                                                           void *context) {
    assert(ctx && ctx->boundary.game && ctx->boundary.self_slot < 2 && clock);
    if (!arcade_stage(ctx->boundary.game->simulation.stage)) {
        clock->draws = clock->failure_pc = 0;
        clock->last_sample_cycles = clock->return_cycles = 0;
        return (KiCpuAiEngineResult){.event = KI_CPU_AI_ENGINE_UNSUPPORTED,
                                     .stage = KI_CPU_AI_ENGINE_ENTRY,
                                     .source_address = 0x88000854u,
                                     .read_address = 0x88086238u};
    }
    ProjectedLogicalRead logical = {reader, context};
    return clocked_engine(ctx, clock, &logical);
}

KiCpuAiEngineResult ki_cpu_ai_native_engine_arcade(KiCpuAiNativeEngineContext *ctx,
                                                   KiCpuAiVmReadByte reader, void *context,
                                                   KiCpuAiPolicyReadByte policy_read,
                                                   void *policy_context) {
    assert(ctx && ctx->boundary.game && ctx->boundary.self_slot < 2);
    unsigned stage = ctx->boundary.game->simulation.stage;
    if (!arcade_stage(stage)) {
        return (KiCpuAiEngineResult){.event = KI_CPU_AI_ENGINE_UNSUPPORTED,
                                     .stage = KI_CPU_AI_ENGINE_ENTRY,
                                     .source_address = 0x88000854u,
                                     .read_address = 0x88086238u};
    }
    return native_engine_explicit_stage(ctx, stage, reader, context, policy_read, policy_context,
                                        true);
}

KiCpuAiNativeDecisionResult ki_cpu_ai_native_decide_game(KiCpuAiNativeEngineContext *ctx) {
    KiCpuAiNativeDecisionResult result = {.engine = ki_cpu_ai_native_engine_game(ctx),
                                          .self_slot = ctx->boundary.self_slot};
    const KiGame *game = ctx->boundary.game;
    memcpy(result.output14, game->cpu_ai_output, sizeof(result.output14));
    for (unsigned slot = 0; slot < 2; ++slot) {
        result.queued_action[slot] = game->combat.commands[slot].queued_action;
    }
    return result;
}

uint32_t ki_cpu_ai_native_decision_controls(const KiCpuAiNativeDecisionResult *result,
                                            unsigned slot) {
    assert(result && slot < 2);
    const uint8_t *b = result->output14 + slot * 4u;
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

uint16_t ki_cpu_ai_native_decision_releases(const KiCpuAiNativeDecisionResult *result,
                                            unsigned slot) {
    assert(result && slot < 2);
    const uint8_t *b = result->output14 + 8u + slot * 4u;
    return (uint16_t)((uint32_t)b[0] | ((uint32_t)b[1] << 8));
}

bool ki_cpu_ai_native_engine_bind(const KiGame *game, KiCpuAiNativeEngineContext *ctx) {
    assert(game && ctx);
    const KiSimulation *simulation = &game->simulation;
    const KiFighter *fighters = simulation->fighters;
    int64_t dx = (int64_t)fighters[1].x_q8 - fighters[0].x_q8;
    if ((simulation->stage >= KI1_STAGE_CASTLE_ROOFTOP &&
         simulation->stage <= KI1_STAGE_SKY_PLATFORM) ||
        fighters[0].depth_q8 != fighters[1].depth_q8 || (dx < 3000 && dx > -3000)) {
        return false;
    }
    const KiCombatRuntime *combat = &game->combat;
    ctx->boundary.round_ticks = (uint8_t)combat->round_ticks;
    ctx->boundary.result_owner = combat->finishing.result_owner;
    ctx->danger_lock = combat->danger_lock;
    ctx->result_ticks = combat->finishing.result_ticks;
    ctx->world_axis_x = dx > 0 ? 256u : 0u - 256u;
    ctx->world_axis_z = 0;
    return true;
}

/* 0x880008b8: the tick's sampling, AI and game step, in arcade order. */
static KiCpuAiNativeRawStepResult
native_step_raw(const KiCpuAiNativeEngineContext *engine_template, const uint8_t *effect_bank,
                uint32_t tick, const uint8_t physical14[14], unsigned enabled_slots,
                const int choices[2], KiParticleRandom particle_random, void *particle_context,
                KiSoundSink sound, void *sound_context, const KiCombatAiHintHooks *ai,
                KiCombatRawActorHooks *raw) {
    KiCpuAiNativeRawStepResult r = {.status = KI_CPU_AI_RAW_STEP_BAD_CONTEXT,
                                    .failed_slot = UINT_MAX};
    if (!engine_template || !engine_template->boundary.game || !effect_bank || !physical14 ||
        (enabled_slots & ~3u)) {
        return r;
    }
    KiGame *game = engine_template->boundary.game;
    if (tick != game->simulation.tick || game->combat.input.cursor >= 256u ||
        game->combat.input.count > 256u) {
        return r;
    }
    for (unsigned p = 0; p < 2; ++p) {
        unsigned character = game->simulation.fighters[p].character;
        if (character >= KI_CHARACTER_COUNT ||
            ((enabled_slots || raw) && game->simulation.fighters[p].facing != -1 &&
             game->simulation.fighters[p].facing != 1)) {
            return r;
        }
        unsigned limit = character == KI_CHARACTER_CINDER      ? 3u
                         : character == KI_CHARACTER_SABREWULF ? 2u
                                                               : 4u;
        if (choices && (choices[p] < -1 || choices[p] >= (int)limit)) {
            return r;
        }
    }
    /* Mountain Temple here includes every KI2 stage. */
    if ((enabled_slots || raw) && game->simulation.stage != KI1_STAGE_BOXING_GYM &&
        game->simulation.stage != KI1_STAGE_MOUNTAIN_TEMPLE) {
        return r;
    }
    KiCombatRawActorHooks local;
    const KiCombatSoundCalls unavailable_sound = {0};
    if (raw) {
        if (raw->slots != 3u ||
            (raw->geometry != KI_RAW_GEOMETRY_LEGACY &&
             raw->geometry != KI_RAW_GEOMETRY_PREPARED) ||
            !ki_combat_ai_hints_checked(ai) || !ki_combat_ai_hints_ready(ai, true) ||
            ai->shared != &game->cpu_ai_state.hints ||
            ai->random_checked != engine_template->boundary.random_checked ||
            ai->random_context != engine_template->boundary.random_context) {
            return r;
        }
        local = *raw;
        if (!local.sound_calls) {
            local.sound_calls = &unavailable_sound;
        }
        memset(local.results, 0, sizeof local.results);
        unsigned bad = 2;
        for (unsigned slot = 0; slot < 2; ++slot) {
            if (game->combat.players[slot].error) {
                bad = slot;
                break;
            }
        }
        if (game->combat.freeze_ticks || bad < 2) {
            unsigned slot = bad < 2 ? bad : 0;
            uint32_t source = bad < 2 ? game->combat.players[slot].error : 0x88002a70u;
            local.results[slot] = (KiRawActorPhaseResult){
                .status = KI_RAW_ACTOR_UNSUPPORTED,
                .source_address = source,
                .vm_error = bad < 2 ? source : 0,
                .vm = {.status = bad < 2 ? KI_COMBAT_VM_LATCHED : KI_COMBAT_VM_UNRUN,
                       .source_address = bad < 2 ? source : 0,
                       .stored_script = game->combat.players[slot].script}};
            memcpy(raw->results, local.results, sizeof raw->results);
            r.status = KI_CPU_AI_RAW_STEP_GAME_STOPPED;
            r.source_address = source;
            return r; /* An actor stopped or froze earlier; refuse the tick. */
        }
    }
    KiCpuAiNativeEngineContext common = *engine_template;
    if ((enabled_slots || raw) && !ki_cpu_ai_native_engine_bind(game, &common)) {
        r.status = KI_CPU_AI_RAW_STEP_UNBOUND;
        r.source_address = 0x88000854u;
        return r; /* The arcade would not store axes; a port limit, not an arcade trap. */
    }
    /* 1A1E8 reads X/Z, not the stage. Stages 0 and 3 map identically, so
     * compute on a copy set to stage 0 and leave the game's stage alone. */
    KiSimulation axes = game->simulation;
    axes.stage = KI1_STAGE_BOXING_GYM;
    bool axis_published = false;
    if ((enabled_slots || raw) &&
        (!ki_simulation_axis_original_flat_published(&axes, &axis_published) || !axis_published)) {
        r.status = KI_CPU_AI_RAW_STEP_UNBOUND;
        r.source_address = 0x88000854u;
        return r; /* The arcade keeps older axes here, which the game does not know. */
    }
    common.boundary.random = NULL; /* Only the checked RNG is used. */
    uint8_t sampled[14];
    memcpy(sampled, physical14, sizeof sampled);
    memcpy(game->cpu_ai_output, sampled, sizeof sampled);
    if (enabled_slots || raw) {
        /* The stores at 00894/0089C/008A4 come after pad sampling and before
         * either AI call; the engine uses these same values. */
        game->simulation.separation_distance_q8 = axes.separation_distance_q8;
        game->simulation.axis_x = axes.axis_x;
        game->simulation.axis_z = axes.axis_z;
        common.world_axis_x = (uint32_t)axes.axis_x;
        common.world_axis_z = (uint32_t)axes.axis_z;
    }
    for (unsigned slot = 0; slot < 2; ++slot) {
        if (!(enabled_slots & (1u << slot))) {
            continue;
        }
        KiCpuAiNativeEngineContext call = common;
        call.boundary.self_slot = slot;
        r.called_slots |= 1u << slot;
        r.engine[slot] = ki_cpu_ai_native_engine_game(&call);
        if (r.engine[slot].event == KI_CPU_AI_ENGINE_UNSUPPORTED) {
            r.status = KI_CPU_AI_RAW_STEP_ENGINE_STOPPED;
            r.failed_slot = slot;
            r.source_address = r.engine[slot].source_address;
            r.read_address = r.engine[slot].read_address;
            if (raw) {
                memcpy(raw->results, local.results, sizeof raw->results);
            }
            return r; /* A failed AI call skips history and the actors. */
        }
    }
    if (raw) {
        local.geometry = KI_RAW_GEOMETRY_PREPARED;
        bool completed = ki_game_step_raw_actors(game, effect_bank, tick, game->cpu_ai_output,
                                                 choices, particle_random, particle_context, sound,
                                                 sound_context, ai, &local);
        memcpy(raw->results, local.results, sizeof raw->results); /* For diagnostics. */
        if (!completed) {
            r.status = KI_CPU_AI_RAW_STEP_GAME_STOPPED;
            for (unsigned slot = 0; slot < 2; ++slot) {
                if (local.results[slot].status == KI_RAW_ACTOR_UNSUPPORTED) {
                    r.source_address = local.results[slot].source_address;
                    r.read_address = local.results[slot].vm.read_address;
                    break;
                }
            }
            return r;
        }
    } else {
        if (!ki_game_step_raw(game, effect_bank, tick, game->cpu_ai_output, choices,
                              particle_random, particle_context, sound, sound_context)) {
            r.status = KI_CPU_AI_RAW_STEP_GAME_STOPPED;
            return r;
        }
    }
    r.status = KI_CPU_AI_RAW_STEP_COMPLETE;
    return r;
}

KiCpuAiNativeRawStepResult ki_cpu_ai_native_step_raw(const KiCpuAiNativeEngineContext *e,
                                                     const uint8_t *bank, uint32_t tick,
                                                     const uint8_t physical[14], unsigned slots,
                                                     const int choices[2], KiParticleRandom random,
                                                     void *context, KiSoundSink sound,
                                                     void *sound_context) {
    return native_step_raw(e, bank, tick, physical, slots, choices, random, context, sound,
                           sound_context, NULL, NULL);
}

KiCpuAiNativeRawStepResult
ki_cpu_ai_native_step_raw_actors(const KiCpuAiNativeEngineContext *e, const uint8_t *bank,
                                 uint32_t tick, const uint8_t physical[14], unsigned slots,
                                 const int choices[2], KiParticleRandom random, void *context,
                                 KiSoundSink sound, void *sound_context,
                                 const KiCombatAiHintHooks *ai, KiCombatRawActorHooks *raw) {
    if (!raw) {
        return (KiCpuAiNativeRawStepResult){.status = KI_CPU_AI_RAW_STEP_BAD_CONTEXT,
                                            .failed_slot = UINT_MAX};
    }
    return native_step_raw(e, bank, tick, physical, slots, choices, random, context, sound,
                           sound_context, ai, raw);
}
