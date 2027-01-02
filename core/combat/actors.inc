/* Interleaved actor callbacks: command windows, motion handoffs and boss lifecycle.
 * Private implementation included by ../combat.c; do not compile separately. */

#include "core/render/layered_ground.h"

typedef struct {
    KiCombatRuntime *runtime;
    const KiCombatHooks *hooks;
    KiInput *input;
    unsigned guard_advanced, guard_finished_crouch, order_notice, landing_input, landing_crouch;
    unsigned eyedol_jump, jump_before_direct, arcade_direct, deferred_jump_move;
    bool velocity_clipped[2];
    KiAnimation prior_animation[2];
    KiWorkingInputToken working[2]; /* Raw-mode02870..02088 lifetime per actor. */
    unsigned raw_prepared, raw_completed;
    uint16_t timeout_held[2], timeout_pressed[2];
    unsigned timeout_input;
} KiCombatActorContext;

/* The game's motion input from an arcade word; opposite directions cancel. */
static KiInput raw_input_view(uint32_t word) {
    unsigned held = word & 0xffffu, pressed = word >> 16;
    return (KiInput){.direction = (int8_t)(!!(held & 512) - !!(held & 256)),
                     .up = !!(held & 64),
                     .down = !!(held & 128),
                     .attacks = (uint8_t)(held & 63),
                     .pressed_attacks = (uint8_t)(pressed & 63),
                     .pressed_up = !!(pressed & 64)};
}

/* 02870..02990 at this actor's entry, after earlier actors' writes. A reached
 * absent gate (MISSING) writes nothing and keeps the published word. */
static KiWorkingInputToken working_admit(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                         unsigned player) {
    KiWorkingInputGates gates = hooks->working_gates(hooks->context, player);
    return ki_combat_input_admit_raw(&runtime->input, hooks->working_input14, player, &gates);
}

/* 02870..02990: this actor's working input, or the input the timeout clears. */
static bool actor_working_input(KiCombatActorContext *actor_context, KiCombatRuntime *runtime,
                                const KiCombatHooks *hooks, unsigned player) {
    if (hooks && hooks->working_gates && hooks->working_input14) {
        KiWorkingInputToken *token = &actor_context->working[player];
        *token = working_admit(runtime, hooks, player);
        if (hooks->raw_actors && (hooks->raw_actors->slots & (1u << player)) &&
            token->selection.disposition == KI_WORKING_MISSING) {
            hooks->raw_actors->results[player] =
                (KiRawActorPhaseResult){.status = KI_RAW_ACTOR_UNSUPPORTED,
                                        .source_address = token->selection.decision_address};
            return false;
        }
        if (token->phase == KI_WORKING_PHASE_ADMITTED) {
            /* Native freeze returns before actor callbacks; this actor's7aec is0. */
            (void)ki_combat_input_freeze_gate_raw(token, 0);
            if (token->selection.disposition == KI_WORKING_REPLACE) {
                actor_context->input[player] = raw_input_view(token->selection.replacement_word);
            }
        }
    } else if (hooks && hooks->match_clock && !*hooks->match_clock &&
               (hooks->finishing_locks ? hooks->finishing_locks[0] : runtime->finishing.type) !=
                   90) {
        /* 0289c–02990 clears this actor's working input, after history sampling.
         * A pending move remains owned by the actor and can reopen the clock. */
        actor_context->timeout_input |= 1u << player;
        actor_context->timeout_held[player] = runtime->input.held[player];
        actor_context->timeout_pressed[player] = runtime->input.pressed[player];
        runtime->input.held[player] = runtime->input.pressed[player] =
            runtime->input.released[player] = 0;
        actor_context->input[player] = (KiInput){0};
    }
    return true;
}

static void actor_tick_counters(KiCombatActorContext *actor_context, KiCombatRuntime *runtime,
                                const KiCombatHooks *hooks, KiSimulation *simulation,
                                unsigned player) {
    /* 02b88–02bec: decrement before action entry/physics; even values (including
     * zero) copy the current pose into the first free shared actor slot. */
    KiActorCommands *commands = &runtime->commands[player];
    if (commands->afterimage && !(--commands->afterimage & 1) && hooks && hooks->afterimage) {
        hooks->afterimage(hooks->context, simulation, player);
    }
    /* 02BF0..02C00: signedLH nonzero, decrement then low16 SH. Negative
     * raw values decrement too; this is distinct from saturating A5 below. */
    if (runtime->floor_refresh[player]) {
        --runtime->floor_refresh[player];
    }
    if (runtime->commands[player].invulnerability) {
        --runtime->commands[player].invulnerability; /* 02ba4 precedes lifecycle writes. */
    }
    if (finishing_input_locked(runtime)) {
        actor_context->input[player] = (KiInput){0};
        runtime->input.released[player] = 0;
        simulation->fighters[player].forced_control = true;
        simulation->fighters[player].forced_direction = 0;
    }
}

static void actor_tick_holds(KiCombatRuntime *runtime, KiFighter *fighter, unsigned player,
                             bool raw_actor) {
    /* 02d3c-02d6c: consume command metadata in actor order, after P1 may
     * have written P2's continuation hold this tick (03834). */
    if (!raw_actor && fighter->boundary_hold) {
        --fighter->boundary_hold; /* 02c90–02ca0, paused with actor updates. */
    }
    if (!raw_actor && runtime->jump_gate[player]) {
        --runtime->jump_gate[player]; /* 02CA4..02CB4: unsigned byte after DE. */
    }
    /* For raw actors, +A5/DD/DE/46/F4 already ran in prepare_actor, before
     * score and the life checks. Other actors keep the older order. */
    /* Tick this actor after earlier actors have executed opponent writes. */
    if (!raw_actor && fighter->recovery_protection > 0) {
        fighter->recovery_protection -= 2;
        if (fighter->recovery_protection < 0) {
            fighter->recovery_protection = 0;
        }
    }
}

static bool actor_cancel_redirect(KiCombatRuntime *runtime, KiSimulation *simulation,
                                  unsigned player, const KiInput *input,
                                  const KiCombatRawActorHooks *actors) {
    KiGuardState *guard = &runtime->guards[player];
    KiCombatState *state = &runtime->players[player];
    KiFighter *fighter = &simulation->fighters[player];
    /* 0x88003474: a buffered button may redirect the next actor tick, even
     * after release. Up inhibits it; down must agree with the action stance. */
    KiCancelState *cancel = &runtime->cancels[player];
    if (actors && actors->combat_work && actors->combat_work->controls) {
        actors->combat_work->controls(actors->combat_work->context, runtime, simulation, player);
    }
    bool redirect = false;
    if (state->active && (cancel->mask & 0x8000)) {
        /* 033e0–03470: signed masks test retained separation, then projected
         * facing. 03428 subtracts own standing radius from the first remainder. */
        unsigned threshold = (uint8_t)runtime->round_ticks >= 33 ? 256 : cancel->mask & 0x7fff;
        const KiFighter *other = &simulation->fighters[1 - player];
        /* 03448..03464 uses the sign of a wrapping word subtraction.
         * Adjacent Q16 positions can round to the same float. */
        uint32_t delta = (uint32_t)other->screen_x_q16 - (uint32_t)fighter->screen_x_q16;
        bool behind = ((delta ^ (uint32_t)fighter->facing) >> 31) != 0;
        if (!actors || (!actors->stamp_actions && !actors->original_cancels)) {
            behind = fighter->facing > 0 ? other->screen_x < fighter->screen_x
                                         : other->screen_x >= fighter->screen_x;
        }
        /* Eyedol's combo headbutt can push a grounded opponent ahead of
         * its short strike threshold indefinitely. Only the playable compatibility path gives the
         * rushes a bounded approach before taking their registered strike branch. */
        redirect = (simulation->separation_distance_q8 >> 8) <
                       (int)(threshold + ki_fighter_standing_radius(fighter->character)) ||
                   behind ||
                   ((!actors || !actors->original_cancels) && state->age >= 90 &&
                    (cancel->script == 0x8807ccd4u || cancel->script == 0x8807cd74u));
    } else if (state->active && (cancel->mask & cancel->pressed) && !input->up &&
               (input->down == !!(state->flags & 1))) {
        redirect = true;
    }
    if (redirect) {
        state->script = cancel->script;
        state->timer_q8 = 0;
        cancel->mask = cancel->pressed = 0;
        guard->block_script = 0;
        return true;
    }
    return false;
}

/* 0x880034c0: a registered block branch interrupts the frame timer on
 * the next actor tick, provided its originating group is still selected. */
static bool actor_block_branch(KiCombatState *state, KiGuardState *guard) {
    if (guard->block_script && (state->flags & 192) == 64 &&
        (uint8_t)state->group == (uint8_t)guard->block_group) {
        state->script = guard->block_script;
        state->timer_q8 = 0;
        guard->block_script = 0;
        return true;
    }
    return false;
}

/* 03554: BF is tested after registered branches/landing, before new controls.
 * Opcode53 wrote it during the preceding actor update, never dispatch inline. */
static bool actor_queued_action(KiCombatActorContext *actor_context, KiCombatRuntime *runtime,
                                const KiCombatHooks *hooks, KiSimulation *simulation,
                                unsigned player, const KiInput *input) {
    KiActorCommands *commands = &runtime->commands[player];
    KiFighter *fighter = &simulation->fighters[player];
    if (commands->queued_action) {
        /* Arcade queues BF before the actor phase. Consume it at 03554,
         * after vertical integration, jump startup and the landing VM. */
        bool arcade =
            hooks && hooks->order && hooks->ai_hints && (runtime->cpu_mask & (1u << player));
        if (arcade) {
            actor_context->arcade_direct |= 1u << player;
        }
        /* 0330c–033dc runs before the queued action at 03554. A jump on
         * this tick retains its impulse when the copied ender replaces it. */
        if (!fighter->shadow_height_q8 && (fighter->action_mask & 64) && input->up &&
            !fighter->forced_control && !runtime->jump_gate[player] &&
            runtime->vitals[player].life_q8 && (uint8_t)runtime->round_ticks < 33 &&
            fighter->character != KI_CHARACTER_EYEDOL) {
            actor_context->jump_before_direct |= 1u << player;
            return true;
        }
        if (arcade) {
            return true;
        }
        unsigned action = commands->queued_action;
        commands->queued_action = 0;
        select_action(runtime, hooks, simulation, player, action, 0);
        return true;
    }
    return false;
}

static void actor_landing_jump(KiCombatRuntime *runtime, KiSimulation *simulation, unsigned player,
                               const KiInput *input, bool revived) {
    KiGuardState *guard = &runtime->guards[player];
    KiCombatState *state = &runtime->players[player];
    KiFighter *fighter = &simulation->fighters[player];
    /* 03578 bypasses the threat timer while 6228 is at least 33. */
    if ((uint8_t)runtime->round_ticks >= 33) {
        return;
    }
    if (guard->ticks) {
        --guard->ticks;
    }
    if (!guard->ticks) {
        guard->source = guard->kind = guard->held_source = 0;
    }
    /* 0330c–033c4 tests held Up before guard selection or VM advance.
     * Both a guard and a landing can expose bit 6 while still active. */
    bool landing = state->flags == 4 &&
                   (fighter->animation == KI_ANIM_LANDING || fighter->guard_interrupt);
    if (state->active && !state->reaction && (landing || guard->active) && input->up &&
        (fighter->action_mask & 64) && !revived && !fighter->forced_control &&
        !runtime->vitals[player].defeated && runtime->vitals[player].life_q8 &&
        (uint8_t)runtime->round_ticks < 33 && !runtime->jump_gate[player] &&
        !fighter->ground_drop_q8 &&
        fighter->elevation_q8 == ki_simulation_ground(simulation, player)) {
        guard->active = 0;
        state->active = 0;
        state->script = 0;
        state->timer_q8 = 0;
        fighter->combat_lock = false;
        fighter->action_visual = false;
        fighter->motion_controls = true;
        /* A special can retain its old crouch pose through the landing VM.
         * Retire the pose before free crouch rewrites the open jump mask. */
        if (fighter->animation == KI_ANIM_CROUCH) {
            fighter->animation = KI_ANIM_IDLE;
        }
    }
}

static bool actor_free_jump(KiCombatActorContext *actor, KiSimulation *simulation, unsigned player,
                            const KiInput *input) {
    KiCombatRuntime *runtime = actor->runtime;
    const KiCombatHooks *hooks = actor->hooks;
    KiFighter *fighter = &simulation->fighters[player];
    bool eyedol = fighter->character == KI_CHARACTER_EYEDOL;
    /* Canyon can move the floor between the previous actor pass and this
     * one. A zero +98 still means grounded for Eyedol's scripted jump. */
    bool eyedol_grounded = eyedol && !fighter->shadow_height_q8;
    /* 03320–033b4 starts an allowed free jump before 0363c guard selection.
     * Keep simulation's pending jump eligible instead of locking it in guard. */
    /* Original08754 clamps any grounded nonpositive velocity to-1536 before03320.
     * The regular profiles never start a free jump with zero table velocity. */
    if (eyedol_grounded && fighter->velocity_y_q8 <= 0) {
        fighter->velocity_y_q8 = -1536;
    }
    bool free_jump = (input->up || input->pressed_up) && (fighter->action_mask & 64) &&
                     !fighter->combat_lock && fighter->motion_controls && !fighter->airborne &&
                     (eyedol ? eyedol_grounded
                             : fighter->elevation_q8 == ki_simulation_ground(simulation, player));
    /* Original03320/033b4: Eyedol's zero-velocity jump table dispatches
     * actions22/15/23 through063fc; it does not enter the regular free-jump VM.
     * Preserve F6 and omit painter insertion, as that entry does. */
    if (free_jump && eyedol && !fighter->forced_control && !runtime->vitals[player].defeated) {
        int toward = fighter->facing;
        if (hooks && hooks->raw_actors && hooks->raw_actors->stamp_actions) {
            /* 0335C..03378 compares the projected X positions before
             * choosing the jump. At equality the right input wins. */
            uint32_t gap = (uint32_t)simulation->fighters[player ^ 1].screen_x_q16 -
                           (uint32_t)fighter->screen_x_q16;
            toward = gap >> 31 ? -1 : 1;
        }
        unsigned variant = input->direction == 0 ? 0 : input->direction == toward ? 1 : 2;
        unsigned action = variant == 0 ? 22 : variant == 1 ? 15 : 23;
        fighter->velocity_x_q8 = fighter->velocity_y_q8 = fighter->gravity = 0;
        if (!select_action_ordered(runtime, hooks, simulation, player, action, 0, ACTION_RAW_DIRECT,
                                   0)) {
            return false;
        }
        actor->eyedol_jump |= 1u << player;
        fighter->motion_controls = false;
        fighter->action_mask = fighter->command_mask = 63; /* 033bc–033c4 follows063fc. */
    }
    return free_jump;
}

static bool actor_guard_select(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                               KiSimulation *simulation, unsigned player, const KiInput *input,
                               bool free_jump) {
    KiGuardState *guard = &runtime->guards[player];
    KiCombatState *state = &runtime->players[player];
    KiFighter *fighter = &simulation->fighters[player];
    bool orbit_source = false;
    if (hooks && hooks->effects && guard->source >= 3 && guard->source <= 32) {
        const KiEffect *source = &hooks->effects->actors[guard->source - 1];
        orbit_source = source->type == 18 && source->kind == 20;
    } /* 03620–03634 */
    if (!orbit_source && !free_jump && !fighter->forced_control &&
        !runtime->vitals[player].defeated &&
        (!state->active || guard->active || fighter->guard_interrupt) && guard->source &&
        guard->kind < 11 && input->direction == -fighter->facing && fighter->velocity_y_q8 <= 0 &&
        fighter->shadow_height_q8 < 3072) {
        unsigned id = guard_selection[fighter->character][guard->kind * 2 + input->down];
        if (id != guard->selection && id < 10) {
            const uint8_t *d = guard_defs[fighter->character][id];
            unsigned hits = state->hits;
            runtime->cancels[player].mask = runtime->cancels[player].pressed = 0;
            runtime->commands[player].previous_reaction = runtime->commands[player].hit_action =
                runtime->commands[player].action = runtime->commands[player].pending =
                    runtime->commands[player].links = 0;
            runtime->commands[player].attack = runtime->commands[player].defense =
                runtime->commands[player].attack_class = 0;
            /* 036A4 enters the common loader. 06514 writes +1C
             * before 06518 publishes the full pose group at +34. */
            runtime->base_group[player] = d[4];
            guard->selection = id;
            guard->guard_class = d[7];
            guard->active = 1;
            *state = (KiCombatState){
                .script = read_le32(d), .group = d[4], .flags = d[6], .active = 1, .hits = hits};
            fighter->walk_phase_q8 = 0;
            fighter->push_notice = 0;
            fighter->action_mask = fighter->command_mask = input->down ? 127 : 255;
            fighter->combat_lock = true;
            fighter->action_visual = true;
            fighter->crouching = (d[6] & 1) != 0;
            /* 036c0 enters the guard VM after changing guard stance, bypassing
             * 0377c attack selection for this input edge. */
            return true;
        }
    }
    return false;
}

static bool actor_select_controls(KiCombatActorContext *actor_context, KiCombatRuntime *runtime,
                                  const KiCombatHooks *hooks, KiSimulation *simulation,
                                  unsigned player, const KiInput *input, bool revived) {
    KiActorCommands *commands = &runtime->commands[player];
    KiGuardState *guard = &runtime->guards[player];
    KiCombatState *state = &runtime->players[player];
    KiFighter *fighter = &simulation->fighters[player];
    /* 03294/032dc update height before 034f0 landing and 037e4 selection.
     * Most selection can precede simulation, but a landing-boundary input must
     * observe the landing masks/2E write and the new height in that order.
     * A standing special can also cross zero without actor2E bit1. */
    bool held_crouch = fighter->character != KI_CHARACTER_EYEDOL &&
                       (state->active || fighter->animation == KI_ANIM_LANDING) &&
                       !state->reaction && !fighter->forced_control &&
                       !runtime->vitals[player].defeated && (fighter->action_mask & 128) &&
                       input->down &&
                       !((runtime->input.pressed[player] & fighter->action_mask & 63) ||
                         (runtime->input.released[player] & 63) || commands->pending);
    bool landing_edge = (runtime->input.pressed[player] & 63) ||
                        (runtime->input.released[player] & 63) || commands->pending;
    if (!fighter->forced_control && !runtime->vitals[player].defeated &&
        /* On a free, grounded recovery with an open attack mask, 03838
         * dispatches before the landing VM can finish and walk at 039E8. */
        !(fighter->animation == KI_ANIM_LANDING && !state->active && !fighter->shadow_height_q8 &&
          (runtime->input.pressed[player] & fighter->action_mask & 63)) &&
        (landing_edge || held_crouch) &&
        ((state->active && !state->reaction && state->air && fighter->reaction_landing) ||
         fighter->animation == KI_ANIM_LANDING || fighter->shadow_height_q8 > 0)) {
        int rate = fighter->motion_rate ? fighter->motion_rate : 208;
        int64_t velocity = (int64_t)fighter->velocity_y_q8 * 256 - fighter->gravity * rate;
        int64_t next = fighter->elevation_q8 + ((velocity * rate) >> 16);
        if (velocity <= 0 && next <= ki_simulation_ground(simulation, player) +
                                         (fighter->reaction_landing ? 2048 : 0)) {
            /* 0354C executes before the new input. Do not let free crouch
             * replace a live landing prefix during vertical integration. */
            if (state->active && fighter->reaction_landing) {
                fighter->motion_controls = false;
            }
            if (landing_edge) {
                actor_context->landing_input |= 1u << player;
            } else {
                actor_context->landing_crouch |= 1u << player;
            }
            return false;
        }
    }
    /* 037bc–03848: held Down selects action11 when mask80 opens,
     * including a live landing or standing guard. A newly selected guard
     * bypasses this step. Attack/release/pending selection takes priority. */
    if (held_crouch && !fighter->shadow_height_q8) {
        fighter->reaction_landing = fighter->guard_interrupt = false;
        if (!select_action(runtime, hooks, simulation, player, 11, 1)) {
            return false;
        }
        fighter->animation = KI_ANIM_CROUCH;
        fighter->motion_controls = false;
    }
    if (!revived && !fighter->forced_control && !runtime->vitals[player].defeated &&
        !state->active &&
        ((runtime->input.pressed[player] & fighter->action_mask & 63) ||
         (runtime->input.released[player] & 63) || runtime->commands[player].pending)) {
        if ((input->up || input->pressed_up) && !fighter->airborne && fighter->motion_controls) {
            /* The arcade initializes jump velocity BEFORE choosing a normal. */
            state->pending_attacks = input->pressed_attacks;
        } else {
            select_input_action(runtime, hooks, simulation, player,
                                runtime->input.pressed[player] & 63,
                                (fighter->shadow_height_q8 || fighter->velocity_y_q8 >= 385) ? 2
                                : input->down                                                ? 1
                                                                                             : 0,
                                input);
            if (hooks && ki_combat_ai_hints_checked(hooks->ai_hints) &&
                runtime->players[player].error) {
                return false;
            }
        }
    }
    /* Buffered script/blocked branches returned above; guard selection also
     * precedes fresh attacks. Do not throw away inputs allowed during recovery. */
    /* Idle selection above may already have dispatched this edge. Its new
     * normal has age0 until advance; do not reinterpret the same release against
     * its new flags and queue a duplicate pending command. Guard/reaction entry
     * is independent of selection and still admits its permitted interrupts. */
    if (state->active && (state->age || state->reaction || guard->active) &&
        !fighter->forced_control && !runtime->vitals[player].defeated &&
        ((runtime->input.pressed[player] & fighter->action_mask & 63) ||
         (runtime->input.released[player] & 63) || commands->pending ||
         fulgore_eye_laser_buffer_open(runtime, simulation, player))) {
        select_input_action(runtime, hooks, simulation, player, runtime->input.pressed[player] & 63,
                            (fighter->shadow_height_q8 || fighter->velocity_y_q8 >= 385) ? 2
                            : input->down                                                ? 1
                                                                                         : 0,
                            input);
        if (hooks && ki_combat_ai_hints_checked(hooks->ai_hints) &&
            runtime->players[player].error) {
            return false;
        }
    }
    return true;
}

static void actor_advance_guard(KiCombatActorContext *actor_context, KiCombatRuntime *runtime,
                                const KiCombatHooks *hooks, KiSimulation *simulation,
                                unsigned player, const KiInput *input) {
    KiCombatState *state = &runtime->players[player];
    KiFighter *fighter = &simulation->fighters[player];
    if (runtime->guards[player].active) {
        advance_fighter_script(runtime, hooks, simulation, player, input);
        actor_context->guard_advanced |= 1u << player;
        if (!state->active && fighter->crouching) {
            actor_context->guard_finished_crouch |= 1u << player;
            fighter->combat_lock = true;
        }
        if (state->active) {
            fighter->action_group = state->group;
            fighter->action_frame = state->frame;
            fighter->action_glow = state->glow;
            fighter->action_timer_q8 = state->timer_q8;
        }
    }
}

/* 088C4 and 088C8 replace both bytes on the first crossing. Publish
 * before the next fighter can read 8520, even within the same pass. */
static void publish_fall_locks(KiCombatRuntime *runtime) {
    runtime->finish_committed = 1;
    runtime->danger_lock = 1;
}

static void actor_before(void *context, KiSimulation *simulation, unsigned player) {
    KiCombatActorContext *actor_context = context;
    KiCombatRuntime *runtime = actor_context->runtime;
    if (player == 1 && simulation->stage_fall_ticks == 1 && simulation->stage_fall_player == 0) {
        publish_fall_locks(runtime);
    }
    const KiCombatHooks *hooks = actor_context->hooks;
    if (hooks && runtime->players[player].error &&
        (ki_combat_ai_hints_checked(hooks->ai_hints) ||
         (hooks->raw_actors && (hooks->raw_actors->slots & (1u << player)) &&
          vm_source_support_stop(runtime->players[player].error)))) {
        return;
    }
    const KiCombatWorkHooks *work = combat_work(hooks);
    if (work && work->before) {
        work->before(work->context, simulation, player);
    }
    actor_context->prior_animation[player] = simulation->fighters[player].animation;
    if (!actor_working_input(actor_context, runtime, hooks, player)) {
        return;
    }
    KiFighter *moving = &simulation->fighters[player];
    if (work && work->entry) {
        work->entry(work->context, simulation, runtime, player,
                    &actor_context->working[player].selection, hooks->raw_actors->frame_clock);
    }
    if (moving->forced_control && hooks && hooks->raw_actors &&
        hooks->raw_actors->working_distance &&
        actor_context->working[player].selection.disposition == KI_WORKING_REPLACE) {
        /* 02968 tests full separation. Do not override its answer with
         * the legacy horizontal distance when forced motion runs. */
        moving->forced_direction = actor_context->input[player].direction;
    }
    bool raw_actor = hooks && hooks->raw_actors && (hooks->raw_actors->slots & (1u << player));
    bool arcade_clock =
        raw_actor || (hooks && hooks->raw_actors && hooks->raw_actors->stamp_actions);
    unsigned frame_clock = arcade_clock ? hooks->raw_actors->frame_clock : simulation->tick;
    if (hooks && hooks->effects &&
        simulation->fighters[player].character == KI_CHARACTER_SABREWULF &&
        !runtime->commands[player].morph_character && !(frame_clock & 31) &&
        runtime->commands[player].orbit_count < 3) {
        orbit_spawn(runtime, hooks->effects, simulation, player);
    }
    cinematic_advance(runtime, simulation, player);
    uint16_t working_pressed = timer_working_pressed(runtime, hooks, player);
    actor_tick_counters(actor_context, runtime, hooks, simulation, player);
    bool copied = runtime->commands[player].morph_character != 0;
    bool revived = prepare_actor(runtime, hooks, simulation, actor_context->input, player,
                                 working_pressed, arcade_clock);
    if (hooks && ki_combat_ai_hints_checked(hooks->ai_hints) && runtime->players[player].error) {
        return;
    }
    if (raw_actor && hooks->raw_actors->results[player].status == KI_RAW_ACTOR_UNSUPPORTED) {
        return; /* Reached02C58 failure precedes DE/46/deferred reaction/physics. */
    }
    KiGuardState *guard = &runtime->guards[player];
    KiCombatState *state = &runtime->players[player];
    KiFighter *fighter = &simulation->fighters[player];
    const KiInput *input = &actor_context->input[player];
    actor_tick_holds(runtime, fighter, player, raw_actor);
    if (!arcade_clock) {
        consume_reaction_entry(runtime, state, fighter, player);
    }
    if (raw_actor) {
        /* Physical motion must precede033E0/034F0/BF. Defer registered
         * branches, guard/new controls and VM to the source phase hook. */
        actor_context->raw_prepared |= 1u << player;
        return;
    }
    if (copied && !runtime->commands[player].morph_character) {
        /* Reaction recovery jumps from 030F8 through 0794C to 03838.
         * Action 74 is selected already. Advance it in the action phase
         * without a second input selection or the 03594 guard countdown. */
        return;
    }
    if (actor_cancel_redirect(runtime, simulation, player, input,
                              hooks ? hooks->raw_actors : NULL) ||
        actor_block_branch(state, guard) ||
        actor_queued_action(actor_context, runtime, hooks, simulation, player, input)) {
        return;
    }
    actor_landing_jump(runtime, simulation, player, input, revived);
    bool free_jump = actor_free_jump(actor_context, simulation, player, input);
    if (!actor_guard_select(runtime, hooks, simulation, player, input, free_jump) &&
        !actor_select_controls(actor_context, runtime, hooks, simulation, player, input, revived)) {
        return;
    }
    actor_advance_guard(actor_context, runtime, hooks, simulation, player, input);
    finishing_result_pose_begin(runtime, hooks, simulation, player);
}

static KiRawActorPhaseResult raw_actor_stop(KiRawActorPhaseResult result, uint32_t source,
                                            uint32_t vm_error) {
    result.status = KI_RAW_ACTOR_UNSUPPORTED;
    result.source_address = vm_source_support_stop(vm_error) ? vm_error : source;
    result.vm_error = vm_error;
    return result;
}

/* The continuation at 03568 when +BF is zero. Returns 0 when it reaches the
 * ordinary script; otherwise the arcade address of the first step that is
 * not modelled. Uses the raw working input words, not KiInput. */
static uint32_t raw_actor_guard_input(KiCombatRuntime *runtime, KiSimulation *simulation,
                                      unsigned player) {
    KiFighter *fighter = &simulation->fighters[player];
    KiGuardState *guard = &runtime->guards[player];
    KiActorCommands *commands = &runtime->commands[player];
    uint8_t round = (uint8_t)runtime->round_ticks; /* 0356C LBU6228. */
    uint32_t masks = (uint16_t)fighter->action_mask |
                     ((uint32_t)(uint16_t)fighter->command_mask << 16); /* 03570 LW50. */
    if (round >= 33) {
        return 0;
    }
    uint8_t ticks = (uint8_t)guard->ticks;
    if (ticks) {
        guard->ticks = --ticks; /* 03594 SB, including the transition to0. */
    }
    if (!ticks) {
        guard->source = guard->kind = guard->held_source = guard->ticks = 0; /* 03598 SW5C. */
    }
    bool guard_path = !commands->finish && fighter->guard_interrupt;
    if (!guard_path) {
        unsigned flags = (uint16_t)runtime->players[player].flags; /* 035B8 only when reached. */
        guard_path = (flags & 8u) || !(flags & 6u);
    }
    if (guard_path && (uint8_t)guard->source) {
        return 0x880035f0u; /* Reads the threat's +68; the game cannot answer it. */
    }
    if ((uint8_t)runtime->finishing.result_ticks == 190) {
        return 0x880036e0u; /* First finishing-path dependency9F2C. */
    }
    uint32_t word = (uint16_t)runtime->input.held[player] |
                    ((uint32_t)(uint16_t)runtime->input.pressed[player] << 16);
    if (((word >> 16) & masks & 63u) || (runtime->input.released[player] & 63u)) {
        return 0x88003814u; /* Source stance reads are represented; matcher call is not composed. */
    }
    if ((uint8_t)commands->pending) {
        return 0x880037acu;
    }
    if (ki_character_original(fighter->character) == 11) {
        return 0x88003814u;
    }
    if (word & masks & 128u) {
        fighter->reaction_landing = fighter->guard_interrupt = false; /* 037E0 SB low2E. */
        return 0x88003838u; /* Crouch setup is not part of this bounded continuation. */
    }
    return 0;
}

static const uint32_t landing_scripts[KI_CHARACTER_COUNT] = {
    0x88047b94u, 0x8805f8ccu, 0x8806be54u, 0x88041778u, 0x88076df4u, 0x88053ae0u,
    0x8805895cu, 0x880654acu, 0x88071764u, 0x8804d6ccu, 0x8807ca64u};

/* 03520..0354C installs the landing prefix without changing the old air flags. */
static void actor_install_landing(KiCombatRuntime *runtime, KiFighter *fighter, unsigned player) {
    KiCombatState *state = &runtime->players[player];
    KiCancelState *cancel = &runtime->cancels[player];
    KiGuardState *guard = &runtime->guards[player];
    fighter->reaction_landing = false;
    fighter->guard_interrupt = true; /* 03524 SH2 BEFORE05430. */
    for (unsigned i = 0; i < 32; ++i) {
        if (runtime->attacks[i].owner == player) {
            runtime->attacks[i].life = 0;
        }
    }
    cancel->mask = cancel->pressed = 0;
    state->timer_q8 = 0;
    guard->block_script = 0;
    state->script = landing_scripts[fighter->character];
    state->active = 1; /* Derived native script-presence bookkeeping, not actor2C. */
}

KiRawActorPhaseResult ki_combat_actor_phase_raw_state(KiCombatRuntime *runtime,
                                                      const KiCombatHooks *hooks,
                                                      KiSimulation *simulation, unsigned player,
                                                      const KiInput *input, uint16_t frame_clock) {
    KiRawActorPhaseResult result = {0};
    if (!runtime || !simulation || !input || !hooks || !hooks->order || !hooks->ai_hints ||
        !ki_combat_ai_hints_ready(hooks->ai_hints, true) || player >= 2 ||
        simulation->fighters[player].character >= KI_CHARACTER_COUNT ||
        (simulation->fighters[player].facing != -1 && simulation->fighters[player].facing != 1)) {
        return raw_actor_stop(result, 0, 0);
    }
    KiCombatState *state = &runtime->players[player];
    KiFighter *fighter = &simulation->fighters[player];
    KiCancelState *cancel = &runtime->cancels[player];
    KiGuardState *guard = &runtime->guards[player];
    if (state->error) {
        return raw_actor_stop(
            result, ki_combat_ai_hints_checked(hooks->ai_hints) ? state->error : 0x88006670u,
            state->error);
    }
    if (!fighter->shadow_height_q8) {
        /* 032F0..03308: a zero +9E calls 40F4, which writes nothing on flat
         * stages 0 and 3. The SH of 20 comes before every jump check. */
        /* Mountain Temple here includes every KI2 stage. */
        if (simulation->stage != KI1_STAGE_BOXING_GYM &&
            simulation->stage != KI1_STAGE_MOUNTAIN_TEMPLE) {
            return raw_actor_stop(result, 0x880040f4u, 0);
        }
        runtime->floor_refresh[player] = 20;
        /* 0330C..03334: +46 is read only when Up is held and +50 allows it.
         * Up that is only pressed does not jump; the signed halfword's high
         * bits are kept. */
        if ((uint8_t)runtime->round_ticks < 33 &&
            (runtime->input.held[player] & fighter->action_mask & 0x40u) &&
            !runtime->jump_gate[player] && (uint16_t)runtime->vitals[player].life_q8) {
            if (fighter->character != KI_CHARACTER_SABREWULF) {
                return raw_actor_stop(result, 0x88003350u, 0);
            }
            if (player) {
                return raw_actor_stop(result, 0x8800335cu, 0); /* Reads 0x8808BE68; not held. */
            }
            KiRawMotionResult jump = ki_combat_jump_raw_hooks_state(
                runtime, hooks, simulation, player, (uint8_t)runtime->round_ticks,
                runtime->jump_gate[player]);
            if (jump.status == KI_RAW_MOTION_UNSUPPORTED_RANDOM ||
                jump.status == KI_RAW_MOTION_STOPPED) {
                return raw_actor_stop(result, jump.missing_frame, state->error);
            }
            if (jump.status != KI_RAW_MOTION_JUMP_STARTED) {
                return raw_actor_stop(result, 0x88003350u, 0);
            }
        }
    }
    uint16_t mask = (uint16_t)cancel->mask;
    if (mask & 0x8000u) {
        return raw_actor_stop(result, 0x880033f0u, 0);
    }
    if ((mask & (uint16_t)cancel->pressed) &&
        !((runtime->input.held[player] ^ ((state->flags & 1u) ? 0x80u : 0u)) & 0xc0u)) {
        return raw_actor_stop(result, 0x880034a8u, 0);
    }
    if (guard->block_script && (state->flags & 0xc0u) == 0x40u &&
        (uint8_t)state->group == (uint8_t)guard->block_group) {
        return raw_actor_stop(result, 0x880034b0u, 0);
    }
    if (fighter->reaction_landing && fighter->shadow_height_q8 < 2049 &&
        fighter->velocity_y_q8 <= 0) {
        actor_install_landing(runtime, fighter, player);
        result.landed = true;
        ++result.vm_calls;
        advance_fighter_script_run(runtime, hooks, simulation, player, input, true, NULL,
                                   &result.vm);
        if (state->error) {
            return raw_actor_stop(result, 0x8800354cu, state->error);
        }
    }
    result.direct =
        ki_combat_consume_direct_raw_state(runtime, hooks, simulation, player, frame_clock);
    if (result.direct.status == KI_RAW_DIRECT_EMPTY) {
        uint32_t stop = raw_actor_guard_input(runtime, simulation, player);
        if (stop) {
            return raw_actor_stop(result, stop, 0);
        }
    } else if (result.direct.status != KI_RAW_DIRECT_DISPATCHED) {
        return raw_actor_stop(result, result.direct.source_address, state->error);
    }
    ++result.vm_calls;
    advance_fighter_script_run(runtime, hooks, simulation, player, input, true, NULL, &result.vm);
    if (state->error) {
        return raw_actor_stop(result, 0x8800384cu, state->error);
    }
    result.status = KI_RAW_ACTOR_COMPLETE;
    result.source_address = 0x88003854u;
    return result;
}

static KiActorPhaseResult actor_post_vertical(void *context, KiSimulation *simulation,
                                              unsigned player, int32_t motion_ground) {
    KiCombatActorContext *actor = context;
    const KiCombatHooks *hooks = actor->hooks;
    if (!hooks || !hooks->raw_actors || !(hooks->raw_actors->slots & (1u << player))) {
        KiFighter *fighter = &simulation->fighters[player];
        const unsigned stage = simulation->stage;
        if (!fighter->ground_drop_q8 && fighter->elevation_q8 == motion_ground) {
            /* 032f0–03308: refresh actor9e after a grounded motion step.
             * On Canyon, expired contacts load the springs before mesh physics. */
            if (stage == KI1_STAGE_CANYON && !actor->runtime->floor_refresh[player]) {
                ki_canyon_ground_contact(fighter->x_q8, simulation->stage_mesh.node);
            }
            actor->runtime->floor_refresh[player] = 20;
        }
        /* 033A0 writes the jump velocity after 08754 clamps the floor.
         * Keep the zero table entry visible until the next motion pass. */
        if (actor->eyedol_jump & (1u << player)) {
            fighter->velocity_y_q8 = 0;
        }
        bool jump = actor->jump_before_direct & (1u << player);
        if (jump && fighter->elevation_q8 == motion_ground && !fighter->ground_drop_q8) {
            ki_simulation_jump_impulse(simulation, player, actor->input[player].direction);
        }
        if (actor->arcade_direct & (1u << player)) {
            KiCombatRuntime *runtime = actor->runtime;
            int64_t height = (int64_t)fighter->elevation_q8 - motion_ground;
            if (fighter->reaction_landing && height <= 2048 && fighter->velocity_y_q8 <= 0) {
                fighter->shadow_height_q8 = (int32_t)height;
                actor_install_landing(runtime, fighter, player);
                advance_fighter_script_from(runtime, hooks, simulation, player,
                                            &actor->input[player], VM_LANDING_PREFIX, NULL, NULL);
                if (runtime->players[player].error) {
                    return KI_ACTOR_PHASE_STOP;
                }
            }
            KiRawDirectResult direct = ki_combat_consume_direct_raw_state(
                runtime, hooks, simulation, player, action_clock(hooks, simulation));
            if (direct.status != KI_RAW_DIRECT_DISPATCHED && direct.status != KI_RAW_DIRECT_EMPTY) {
                return KI_ACTOR_PHASE_STOP;
            }
        } else if (jump) {
            KiActorCommands *commands = &actor->runtime->commands[player];
            unsigned action = commands->queued_action;
            commands->queued_action = 0;
            select_action(actor->runtime, hooks, simulation, player, action, 0);
        }
        /* 033B0 initializes motion, but 03840 can replace the jump script
         * before the single 03B68 movement. Defer even if selection fails. */
        if (actor->runtime->players[player].pending_attacks) {
            actor->deferred_jump_move |= 1u << player;
            return KI_ACTOR_PHASE_DEFER_JUMP_MOVE;
        }
        return KI_ACTOR_PHASE_CONTINUE;
    }
    KiRawActorPhaseResult *result = &hooks->raw_actors->results[player];
    KiFighter *fighter = &simulation->fighters[player];
    int64_t height = (int64_t)fighter->elevation_q8 - motion_ground;
    /* Mountain Temple here includes every KI2 stage. */
    if (!(actor->raw_prepared & (1u << player)) ||
        (simulation->stage != KI1_STAGE_BOXING_GYM &&
         simulation->stage != KI1_STAGE_MOUNTAIN_TEMPLE) ||
        fighter->ground_drop_q8 || height < INT32_MIN || height > INT32_MAX) {
        *result = raw_actor_stop((KiRawActorPhaseResult){0}, 0x88008754u, 0);
        return KI_ACTOR_PHASE_STOP;
    }
    fighter->shadow_height_q8 = (int32_t)height;
    /* The game's actor code normally sets airborne later; HANDLED skips that
     * code, so set it here the same way, regardless of +2C or the old value. */
    fighter->airborne = fighter->elevation_q8 > motion_ground || fighter->animation == KI_ANIM_JUMP;
    *result =
        ki_combat_actor_phase_raw_state(actor->runtime, hooks, simulation, player,
                                        &actor->input[player], hooks->raw_actors->frame_clock);
    if (result->status != KI_RAW_ACTOR_COMPLETE) {
        return KI_ACTOR_PHASE_STOP;
    }
    actor->raw_completed |= 1u << player;
    return KI_ACTOR_PHASE_HANDLED;
}

/* 03884–03900 follows the VM for ordinary, guard and guard-exit paths. */
static bool cinder_accelerate(KiFighter *fighter, const KiCombatState *state, int direction) {
    if (fighter->character != KI_CHARACTER_CINDER) {
        return false;
    }
    unsigned flags = state->active                           ? state->flags
                     : fighter->animation == KI_ANIM_JUMP    ? 2
                     : fighter->animation == KI_ANIM_LANDING ? 4
                     : fighter->crouching                    ? 1
                                                             : 0;
    if (!(flags & 4)) {
        int velocity = fighter->velocity_x_q8 + 32 * direction;
        fighter->velocity_x_q8 = int_max(-1024, int_min(1024, velocity));
        return velocity != fighter->velocity_x_q8;
    }
    return false;
}

/* Free motion runs outside the combat VM. The jump and crouch entries
 * still execute 06514/06518 before the motion script changes +34. */
static void motion_descriptor(KiCombatActorContext *ctx, unsigned player,
                              const KiActionDef *definition) {
    KiCombatRuntime *runtime = ctx->runtime;
    runtime->players[player].flags = definition->flags;
    runtime->guards[player].block_script = 0; /* 06550 clears +B0, preserving +16. */
    if (ctx->hooks && ctx->hooks->raw_actors && ctx->hooks->raw_actors->stamp_actions) {
        runtime->base_group[player] = (uint8_t)definition->group;
        runtime->players[player].group = definition->group;
    }
}

static void actor_crouch_entry(KiCombatActorContext *actor_context, KiSimulation *simulation,
                               unsigned player) {
    KiCombatRuntime *runtime = actor_context->runtime;
    KiFighter *fighter = &simulation->fighters[player];
    KiActorCommands *commands = &runtime->commands[player];
    if (fighter->animation == KI_ANIM_CROUCH &&
        actor_context->prior_animation[player] != KI_ANIM_CROUCH &&
        !(actor_context->guard_finished_crouch & (1u << player))) {
        /* Guard return preserves F6; only fresh crouch selects through03838. */
        commands->action_tick = action_clock(actor_context->hooks,
                                             simulation); /* Crouch action11 enters 03838/03848. */
        if (!runtime->players[player].active) {
            /* 03838 enters 063ec before 063fc. Put the actor in front
             * before publishing the fresh crouch descriptor. */
            if (actor_context->hooks && actor_context->hooks->order) {
                actor_context->hooks->order(actor_context->hooks->context, player, 1);
            }
            motion_descriptor(actor_context, player, &action_defs[fighter->character][11]);
            /* 06544 clears the mask and its accumulated edges on fresh entry. */
            runtime->cancels[player].mask = runtime->cancels[player].pressed = 0;
            const KiCombatWorkHooks *work = combat_work(actor_context->hooks);
            if (work && work->action) {
                KiActionWork event = {.player = player, .action = 11, .free_crouch = true};
                work->action(work->context, &event);
            }
            runtime->players[player].script = crouch_free_scripts[fighter->character];
        }
    }
    if (!runtime->players[player].active && fighter->animation == KI_ANIM_CROUCH) {
        /* Every free crouch script tick reapplies mask 127. A return from a
         * reaction or guard also replays its opcode 41(0), unlike a fresh
         * crouch. This comes after command selection and can overwrite an
         * earlier opcode 57. */
        fighter->action_mask = fighter->command_mask = 127;
        if (runtime->players[player].script == crouch_return_scripts[fighter->character]) {
            runtime->players[player].flags = 1;
            runtime->players[player].hurt = 2;
            runtime->players[player].command_gate = 0;
            fighter->reaction_landing = false;
            fighter->guard_interrupt = false;
            commands->attack = 0;
        }
    }
}

static void actor_jump_entry(KiCombatActorContext *actor_context, KiSimulation *simulation,
                             unsigned player) {
    KiCombatRuntime *runtime = actor_context->runtime;
    KiFighter *fighter = &simulation->fighters[player];
    KiActorCommands *commands = &runtime->commands[player];
    if (fighter->animation == KI_ANIM_JUMP &&
        actor_context->prior_animation[player] != KI_ANIM_JUMP) {
        /* 033b4 calls 063fc with the jump-table action, without writing F6. */
        commands->action = fighter->character == 9   ? 27 + fighter->motion_variant
                           : fighter->character == 8 ? 26
                           : (fighter->character == 6 || fighter->character == 7) ? 13
                           : fighter->character == 5      ? 22 + fighter->motion_variant
                           : fighter->character == 4      ? 6 + fighter->motion_variant
                           : fighter->character == 2      ? 12
                           : fighter->character == 1      ? 26
                           : fighter->motion_variant == 0 ? 13
                           : fighter->motion_variant == 1 ? 0
                                                          : 1;
        if (!runtime->players[player].active) {
            /* 063fc/06558 publishes the selected jump descriptor's actor2c. */
            runtime->players[player].command_gate = 0; /* 06528 SH at A8 also clears pending. */
            const KiActionDef *jump = &action_defs[fighter->character][commands->action];
            motion_descriptor(actor_context, player, jump);
            /* Jago's jump roots issue selector 105 before their first frame.
             * Directional roots enter through the eight-byte opcode 24. */
            if (fighter->character == KI_CHARACTER_JAGO) {
                emit_sound(runtime, actor_context->hooks, simulation->tick + 1, fighter->character,
                           player, 105, false, jump->script + (fighter->motion_variant ? 8 : 0));
                runtime->players[player].flags = 2; /* Opcode 18 writes 2 to +2C. */
            }
        }
        commands->priority = commands->attack_class = commands->combo = commands->pending =
            commands->links = commands->defense = 0;
        runtime->cancels[player].mask = runtime->cancels[player].pressed = 0;
    }
}

static void actor_landing_entry(KiCombatActorContext *actor_context, KiSimulation *simulation,
                                unsigned player) {
    KiCombatRuntime *runtime = actor_context->runtime;
    const KiCombatHooks *hooks = actor_context->hooks;
    const KiInput *input = actor_context->input;
    KiFighter *fighter = &simulation->fighters[player];
    KiActorCommands *commands = &runtime->commands[player];
    if (fighter->animation == KI_ANIM_LANDING &&
        actor_context->prior_animation[player] != KI_ANIM_LANDING) {
        /* Opcode 24 and 42 see the preceding air flags even after the
         * attack script has returned to free jump motion. */
        unsigned air_flags = runtime->players[player].flags;
        const KiCombatWorkHooks *work = combat_work(hooks);
        if (work && work->landing) {
            work->landing(work->context, player, air_flags);
        }
        if (!runtime->players[player].active || runtime->players[player].reaction) {
            /* 06D30 replaces reaction flags as well as free jump flags. */
            runtime->players[player].flags = 4;
        }
        /* 03520 calls05430 before either normal or special landing VM. */
        for (unsigned i = 0; i < 32; ++i) {
            if (runtime->attacks[i].owner == player) {
                runtime->attacks[i].life = 0;
            }
        }
        runtime->players[player].hit_life = 0;
        commands->attack = 0;
        bool script_landing =
            runtime->players[player].active && !runtime->players[player].reaction &&
            (!runtime->players[player].air || fighter->character == KI_CHARACTER_JAGO ||
             fighter->character == KI_CHARACTER_ORCHID ||
             fighter->character == KI_CHARACTER_THUNDER ||
             fighter->character == KI_CHARACTER_GLACIUS ||
             fighter->character == KI_CHARACTER_CINDER ||
             fighter->character == KI_CHARACTER_RIPTOR ||
             fighter->character == KI_CHARACTER_SPINAL);
        runtime->guards[player].block_script = 0; /* 03548 precedes the landing VM. */
        /* Free motion bypasses the combat VM. Retain the group and branch
         * registered by opcode 42 before the landing changes +34. */
        if (!script_landing &&
            (actor_context->prior_animation[player] == KI_ANIM_JUMP ||
             runtime->players[player].air || runtime->players[player].reaction) &&
            hooks && hooks->raw_actors && hooks->raw_actors->stamp_actions) {
            uint32_t pc = landing_scripts[fighter->character];
            if (fighter->character == KI_CHARACTER_SABREWULF) {
                pc += 8; /* Opcode 24. */
            } else if (fighter->character == KI_CHARACTER_THUNDER) {
                pc += 4; /* Opcode 18. */
            }
            if (script_byte(player, pc + 1) == 42 &&
                !(fighter->character == KI_CHARACTER_SABREWULF && (air_flags & 128))) {
                bool taken = (air_flags & 192) == 64;
                runtime->guards[player].block_group =
                    taken ? 0 : (uint8_t)runtime->players[player].group;
                runtime->guards[player].block_script = taken ? 0 : script_word(player, pc + 4);
            }
        }
        if ((!runtime->players[player].active &&
             actor_context->prior_animation[player] == KI_ANIM_JUMP &&
             !(fighter->character == KI_CHARACTER_SABREWULF && (air_flags & 192))) ||
            runtime->players[player].reaction ||
            (!script_landing && runtime->players[player].air &&
             !(runtime->players[player].flags & 192))) {
            /* A scripted landing runs its own selector. Free motion,
             * reactions and retired air normals need the sound prefix here.
             * A connected normal takes opcode24 past selector106 in the original.
             * 33c40 -> TJ47ba4/Fulgore5f8e4/Sabre6be64 emits selector106. */
            static const uint32_t landing_sound[] = {0x88047ba4, 0x8805f8e4, 0x8806be64, 0x8804178c,
                                                     0x88076e04, 0x88053af4, 0x8805896c, 0x880654ac,
                                                     0x88071774, 0x8804d6dc, 0x8807ca64};
            emit_sound(runtime, hooks, simulation->tick + 1, fighter->character, player, 106, false,
                       landing_sound[fighter->character]);
        }
        if (script_landing) {
            /* 034f0–03550 accepts actor2E bit1 for specials as well as reactions.
             * Redirect to the character landing script without action-setup cleanup. */
            /* 33c40 points to the branch prefix: blocked landings have a
             * longer recovery. Preserve flags until op42/op24 select that path. */
            runtime->players[player].script = landing_scripts[fighter->character];
            runtime->players[player].timer_q8 = 0;
            runtime->players[player].air = 0;
            runtime->cancels[player].mask = runtime->cancels[player].pressed = 0;
            fighter->combat_lock = true;
            fighter->action_visual = true;
            for (unsigned i = 0; i < 32; ++i) {
                if (runtime->attacks[i].owner == player) {
                    runtime->attacks[i].life = 0;
                }
            }
            advance_fighter_script(runtime, hooks, simulation, player,
                                   &input[player]); /* 0354c precedes ordinary0384c advance. */
        }
        /* Free-motion landing mirrors original script hurt1 (TJ47bb0,
         * Fulgore5f8f4, Sabre6be76), including same-tick reaction retention. */
        if (!runtime->players[player].active || runtime->players[player].reaction) {
            runtime->players[player].hurt = 1;
        }
    }
}

static void actor_landing_exit(KiCombatActorContext *actor_context, KiSimulation *simulation,
                               unsigned player) {
    KiCombatRuntime *runtime = actor_context->runtime;
    KiFighter *fighter = &simulation->fighters[player];
    KiActorCommands *commands = &runtime->commands[player];
    if (actor_context->prior_animation[player] == KI_ANIM_LANDING &&
        fighter->animation != KI_ANIM_LANDING && !runtime->players[player].active) {
        runtime->players[player].hurt = fighter->crouching ? 2 : 0;
    }
    if (actor_context->prior_animation[player] == KI_ANIM_LANDING &&
        fighter->animation < KI_ANIM_CROUCH && !runtime->players[player].active) {
        /* Landing opcode0 enters 066f8 and clears these retained command fields. */
        commands->priority = commands->attack_class = commands->combo = commands->pending =
            commands->links = commands->attack = commands->defense = 0;
    }
    if (!runtime->players[player].active &&
        simulation->fighters[player].animation < KI_ANIM_CROUCH) {
        runtime->guards[player].selection = runtime->guards[player].guard_class = 0;
    }
}

static bool actor_deferred_selection(KiCombatActorContext *actor_context, KiSimulation *simulation,
                                     unsigned player, bool *crouch_phase) {
    KiCombatRuntime *runtime = actor_context->runtime;
    const KiCombatHooks *hooks = actor_context->hooks;
    const KiInput *input = actor_context->input;
    KiFighter *fighter = &simulation->fighters[player];
    /* 037CC tests the new mask after the landing prefix. Only the
     * attack path at 037E4 tests residual height. */
    bool free_landing =
        fighter->animation == KI_ANIM_LANDING &&
        actor_context->prior_animation[player] == KI_ANIM_JUMP &&
        !runtime->players[player].active && !fighter->forced_control &&
        !runtime->vitals[player].defeated && !runtime->guards[player].active &&
        fighter->character != KI_CHARACTER_EYEDOL && input[player].down &&
        !(actor_context->landing_input & (1u << player)) &&
        !((runtime->input.pressed[player] | runtime->input.released[player]) & 63) &&
        !runtime->commands[player].pending;
    if ((free_landing ||
         ((actor_context->landing_crouch & (1u << player)) && !fighter->shadow_height_q8)) &&
        (fighter->action_mask & 128)) {
        /* 032dc clamps the last positive height before 037bc tests held Down.
         * Selecting against the previous height delays an open landing VM by one
         * tick (Fulgore103: 242q8 -> 0). Preserve attack/release priority above. */
        fighter->reaction_landing = fighter->guard_interrupt = false;
        if (!select_action(runtime, hooks, simulation, player, 11, 1)) {
            return false;
        }
        fighter->animation = KI_ANIM_CROUCH;
        fighter->motion_controls = false;
        *crouch_phase = free_landing || actor_context->prior_animation[player] == KI_ANIM_LANDING;
    }
    if (actor_context->landing_input & (1u << player)) {
        /* The free landing has started; stop the old air script before
         * selecting on this edge, by its connection and current height. */
        if (runtime->players[player].active && runtime->players[player].air &&
            fighter->animation == KI_ANIM_LANDING) {
            advance_fighter_script(runtime, hooks, simulation, player, &input[player]);
        }
        select_input_action(runtime, hooks, simulation, player, runtime->input.pressed[player] & 63,
                            (fighter->shadow_height_q8 || fighter->velocity_y_q8 >= 385) ? 2
                            : input[player].down                                         ? 1
                                                                                         : 0,
                            &input[player]);
        if (hooks && ki_combat_ai_hints_checked(hooks->ai_hints) &&
            runtime->players[player].error) {
            return false;
        }
    }
    if (runtime->players[player].reaction && !simulation->fighters[player].reaction_lock) {
        runtime->players[player].active = 0;
        runtime->players[player].reaction = 0;
        if (fighter->animation != KI_ANIM_LANDING) {
            runtime->players[player].hurt = 0;
        }
        runtime->vitals[player].chain_hits = 0;
    }
    if (runtime->players[player].pending_attacks) {
        select_input_action(runtime, hooks, simulation, player,
                            runtime->players[player].pending_attacks,
                            simulation->fighters[player].airborne ? 2
                            : input[player].down                  ? 1
                                                                  : 0,
                            &input[player]);
        if (hooks && ki_combat_ai_hints_checked(hooks->ai_hints) &&
            runtime->players[player].error) {
            return false;
        }
    }
    return true;
}

/* The actor's own phase, which a completed raw actor has already run. */
static bool actor_action_phase(KiCombatActorContext *actor_context, KiSimulation *simulation,
                               unsigned player, unsigned *was_active) {
    KiCombatRuntime *runtime = actor_context->runtime;
    const KiCombatHooks *hooks = actor_context->hooks;
    const KiInput *input = actor_context->input;
    KiFighter *fighter = &simulation->fighters[player];
    actor_crouch_entry(actor_context, simulation, player);
    actor_jump_entry(actor_context, simulation, player);
    bool copied = runtime->commands[player].morph_character != 0;
    actor_landing_entry(actor_context, simulation, player);
    if (copied && !runtime->commands[player].morph_character) {
        /* Landing opcode 54 jumps from 0354C to 03838. The landing
         * VM already dispatched and advanced the restored action. */
        *was_active = 1;
        return !runtime->players[player].error;
    }
    actor_landing_exit(actor_context, simulation, player);
    if (actor_context->guard_advanced & (1u << player)) {
        if (actor_context->guard_finished_crouch & (1u << player)) {
            /* 039e8–03ae0 still processes held direction on the guard exit tick;
             * skip only the second crouch pose advance, not input phase/+3A. */
            ki_simulation_crouch_input(fighter, input[player].direction);
            fighter->combat_lock = false;
        }
        /* A completed standing guard enters 066F8 and samples idle
         * before 03BB8 replaces it with a walking pose. Movement
         * already ran, so leave was_active clear. */
        if (!runtime->players[player].active && !fighter->crouching) {
            return true;
        }
        actor_context->velocity_clipped[player] =
            cinder_accelerate(fighter, &runtime->players[player], input[player].direction);
        return false;
    }
    bool crouch_phase = false;
    if (!actor_deferred_selection(actor_context, simulation, player, &crouch_phase)) {
        return false;
    }
    *was_active = runtime->players[player].active;
    advance_fighter_script(runtime, hooks, simulation, player, &input[player]);
    /* 039E8 advances the directional phase once after a landing crouch.
     * A short pose can already have exited at 067E4. actor_after_action
     * handles that case along with all other completed actions. */
    if (crouch_phase && runtime->players[player].active) {
        ki_simulation_crouch_input(fighter, input[player].direction);
    }
    if (hooks && ki_combat_ai_hints_checked(hooks->ai_hints) && runtime->players[player].error) {
        return false;
    }
    return true;
}

static void actor_idle_entry(KiCombatActorContext *actor_context, KiSimulation *simulation,
                             unsigned player) {
    KiCombatRuntime *runtime = actor_context->runtime;
    const KiCombatHooks *hooks = actor_context->hooks;
    KiFighter *fighter = &simulation->fighters[player];
    KiActorCommands *commands = &runtime->commands[player];
    /* 0x88003904 -> 0x88003ae4: flag2 precedes flag4 and moves after script. */
    unsigned idle_entry = !runtime->players[player].active && hooks && hooks->idle_entry
                              ? hooks->idle_entry(hooks->context, player, fighter)
                              : 0;
    const KiCombatWorkHooks *work = combat_work(hooks);
    if (work && work->idle) {
        work->idle(work->context, player, idle_entry);
    }
    if (idle_entry) {
        /* 06678 PC0 and idle-script end both enter066f8 before free movement.
         * Walking clears PC again, so its next VM tick replays these writes. */
        KiCombatState *state = &runtime->players[player];
        if (idle_entry & 2) {
            fighter->recovery_protection = 0; /* 066f4, skipped by PC0 entry. */
        }
        fighter->motion_controls = true;
        fighter->action_mask = fighter->command_mask = 255;
        fighter->reaction_landing = false;
        fighter->guard_interrupt = false;
        fighter->velocity_x_q8 = 0;
        fighter->gravity = 96;
        state->flags = 0;
        state->hurt = 0;
        state->glow = 0;
        runtime->guards[player].block_script = 0; /* 06738 */
        if (hooks->raw_actors && hooks->raw_actors->stamp_actions) {
            /* Before the first idle frame, these scripts write +8E.
             * Walking can restart the script after an attack changed
             * the gradient. Other fighters retain the previous byte.
             * The native field reserves zero for no override. */
            switch (fighter->character) {
            case KI_CHARACTER_GLACIUS:
            case KI_CHARACTER_CINDER:
                commands->glow_override = 1 + 1;
                break;
            case KI_CHARACTER_FULGORE:
                commands->glow_override = 7 + 1;
                break;
            case KI_CHARACTER_ORCHID:
                commands->glow_override = 6 + 1;
                break;
            }
            runtime->base_group[player] = 0; /* 0677C SB */
            state->group = 0;                /* 06784 SW */
        }
        state->command_gate = 0;
        commands->pending = commands->priority = commands->attack_class = commands->combo =
            commands->links = 0;
        commands->attack = commands->defense = 0;
        runtime->cancels[player].mask = runtime->cancels[player].pressed = 0;
    }
}

static void actor_motion_tail(KiCombatActorContext *actor_context, KiSimulation *simulation,
                              unsigned player) {
    KiCombatRuntime *runtime = actor_context->runtime;
    const KiInput *input = actor_context->input;
    KiFighter *fighter = &simulation->fighters[player];
    /* 03884–03900: Cinder alone accelerates input velocity after VM/idle
     * cleanup, except flag4. Free airborne movement must consume this new value. */
    actor_context->velocity_clipped[player] =
        cinder_accelerate(fighter, &runtime->players[player], input[player].direction);
    if ((runtime->players[player].active && (runtime->players[player].flags & 2)) ||
        ((fighter->character == KI_CHARACTER_CINDER ||
          (actor_context->deferred_jump_move & (1u << player))) &&
         fighter->animation == KI_ANIM_JUMP && !fighter->combat_lock)) {
        int32_t motion = fighter->velocity_x_q8;
        /* 03ae4–03b80 consumes relative velocity along retained actor74.
         * While an Ultra overlaps or crosses, sprite facing can lag that axis. */
        if (!ki_simulation_world_axes(simulation) && runtime->announcer.ultra_mode &&
            fighter->motion_axis_x * fighter->facing * (player ? -1 : 1) < 0) {
            motion = -motion;
        }
        if (actor_context->hooks && actor_context->hooks->raw_actors &&
            actor_context->hooks->raw_actors->opening.pass) {
            /* 03AFC..03B74 multiplies rate, relative velocity and axis
             * before the single signed shift. Floor in arcade coordinates. */
            uint32_t product = (uint32_t)raw_motion_half(fighter->motion_rate) * (uint32_t)motion *
                               (uint32_t)fighter->facing;
            if (!player) {
                product = 0u - product;
            }
            int32_t dx = raw_motion_shift(product * (uint32_t)fighter->motion_axis_x, 16);
            int32_t dz = raw_motion_shift(product * (uint32_t)fighter->motion_axis_z, 16);
            fighter->x_q8 -= dx;
            fighter->depth_q8 -= dz;
        } else {
            ki_simulation_move(simulation, player,
                               (motion * (fighter->motion_rate ? fighter->motion_rate : 208)) >> 8);
        }
    }
}

static void actor_after_action(void *context, KiSimulation *simulation, unsigned player) {
    KiCombatActorContext *actor_context = context;
    KiCombatRuntime *runtime = actor_context->runtime;
    const KiCombatHooks *hooks = actor_context->hooks;
    const KiInput *input = actor_context->input;
    if (hooks && ki_combat_ai_hints_checked(hooks->ai_hints) && runtime->players[player].error) {
        return;
    }
    unsigned speed_character = simulation->fighters[player].character;
    unsigned was_active = 0;
    if (!(actor_context->raw_completed & (1u << player)) &&
        !actor_action_phase(actor_context, simulation, player, &was_active)) {
        return;
    }
    actor_idle_entry(actor_context, simulation, player);
    actor_motion_tail(actor_context, simulation, player);
    if (!(actor_context->raw_completed & (1u << player)) && was_active &&
        !runtime->players[player].active) {
        KiFighter *fighter = &simulation->fighters[player];
        if (fighter->forced_control && fighter->forced_direction) {
            ki_simulation_round_retreat(simulation, player);
        }
        /* 039f0–03a4c selects held movement OR passive push once after recovery.
         * Guards finish before simulation and already take its normal movement path. */
        else if (fighter->animation < KI_ANIM_JUMP) {
            /* A standing VM can finish with residual height; flags now permit
             * the same input/passive-push phase as other idle/crouch returns. */
            /* 03904 falls through to039e8 after a crouching reaction finishes
             * through06830. Crouch skips the walking pose, not input phase/+3A. */
            if (fighter->crouching) {
                ki_simulation_crouch_input(fighter,
                                           fighter->forced_control ? 0 : input[player].direction);
            } else {
                ki_simulation_resume_walk(simulation, player,
                                          fighter->forced_control ? 0 : input[player].direction,
                                          speed_character);
            }
        }
    }
    /* Free walking overrides idle after movement, including passive push.
     * Keep both source fields current before the next EFC4, even if no
     * frame is rendered. Selected raw actors already ran their own tail. */
    const KiFighter *f = &simulation->fighters[player];
    if (hooks && hooks->raw_actors && hooks->raw_actors->stamp_actions &&
        !(actor_context->raw_completed & (1u << player)) && !runtime->players[player].active &&
        !f->frozen && !f->action_visual) {
        if (f->animation == KI_ANIM_FORWARD || f->animation == KI_ANIM_BACKWARD) {
            runtime->base_group[player] = 1;
            runtime->players[player].group = 1;
        } else if (f->animation >= KI_ANIM_CROUCH) {
            /* A crouch return or landing can begin on the final action
             * tick. Its script updates +34 without selecting a new base. */
            vm_group34_store(runtime, player, 1, 0x34, f->motion_group);
        }
    }
}

/* 03cf0/0ab14: destruction advances on its actor pass, never by rendering. */
static void boss_death_tick(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                            KiSimulation *simulation, unsigned player) {
    unsigned n = runtime->boss_death_ticks;
    KiFighter *fighter = &simulation->fighters[player];
    if (n <= 160 && (n & 15) == 2) {
        runtime->finishing.flash = 28;
        ki_simulation_shake(simulation, 6);
        emit_sound(runtime, hooks, simulation->tick + 1, fighter->character, player, 4139, true,
                   0x8800ab68);
    } else if (n > 160 && n <= 224 && !(n & 15)) {
        ki_simulation_shake(simulation, 3);
        emit_sound(runtime, hooks, simulation->tick + 1, fighter->character, player, 4139, true,
                   0x8800ab9c);
    }
    if (n == 240) {
        runtime->finishing.tint = 0;
        runtime->finishing.tint_target = 32;
        runtime->finishing.tint_mask = 0x7fff;
        emit_sound(runtime, hooks, simulation->tick + 1, fighter->character, player, 3, true,
                   0x8800abd0);
    }
    if (n == 272) {
        runtime->finishing.result_owner = player + 8;
        runtime->finishing.result_ticks = 120;
        runtime->vitals[player].defeated = 1;
    }
    fighter->script_rate = (uint16_t)((fighter->script_rate ? fighter->script_rate : 208) + 4);
    if (runtime->boss_death_kind) {
        fighter->ground_drop_q8 = n * 1024;
    }
}

/* 03C90..03CB8 and B080..B0B8. Sabrewulf samples the shared RNG even
 * with no trail. Only an eligible trail takes the second draw. */
static void sabrewulf_trail(KiCombatActorContext *ctx, const KiSimulation *s, unsigned player,
                            unsigned flags, uint16_t working_held) {
    const KiCombatAiHintHooks *ai = ctx->hooks->ai_hints;
    unsigned charges = ctx->runtime->commands[player].charge_count;
    if (!ai || !ai->trail_ticks || ki_combat_ai_hints_checked(ai)) {
        return;
    }
    uint8_t *ticks = &ai->trail_ticks[player];
    if (*ticks) {
        --*ticks;
    }
    uint32_t choice = ai->random(ai->random_context);
    const KiCombatWorkHooks *work = combat_work(ctx->hooks);
    if (work && work->trail) {
        work->trail(work->context, s, player, ctx->hooks->effects,
                    ctx->runtime->players[player].group, flags, working_held, *ticks, charges,
                    choice);
    }
    if (!(choice & 15) && (*ticks || charges) && !(flags & 4)) {
        uint32_t draw = ai->random(ai->random_context);
        KiEffectsState *effects = ctx->hooks->effects;
        if (!effects || !ctx->hooks->effect_bank) {
            return;
        }
        /* B0B8..B1E8. Allocation follows the draw even at capacity.
         * Type 29 uses palette 41 and either the charged or contact script. */
        const KiFighter *f = &s->fighters[player];
        KiEffect *e = &effects->actors[ki_effects_allocate(effects)];
        e->type = 29;
        e->palette = 41;
        e->facing = f->facing;
        e->x = f->x_q8;
        e->z = 68608 + f->depth_q8;
        e->y = f->elevation_q8 + 0x1000;
        unsigned offset = 47 + (draw & 3);
        if (!(flags & 1)) {
            e->y += 0x3200;
            if (f->shadow_height_q8) {
                e->y += 0x1000;
                offset -= 8;
            }
        }
        e->impulse = offset << 8;
        projectile_pair_axis(s, player, true, &e->dx, &e->dz);
        if (flags & 2) {
            e->speed = (int16_t)((uint32_t)f->velocity_x_q8 * (uint32_t)f->facing) >> 1;
        } else if (ctx->runtime->players[player].group == 1) {
            e->speed = (working_held & 512 ? 256 : -256) * f->facing;
        }
        e->vy = f->shadow_height_q8 ? -768 : -384;
        e->gravity = 48;
        e->script = *ticks ? 1 : 15;
        if (*ticks) {
            e->y -= 0xc00;
            e->stretch_x = e->stretch_y = 0xa00;
        }
    }
}

static unsigned actor_after(void *context, KiSimulation *simulation, unsigned player) {
    actor_after_action(context, simulation, player);
    KiCombatActorContext *working_context = context;
    const KiCombatWorkHooks *work = combat_work(working_context->hooks);
    unsigned order =
        fighter_front_orders[simulation->fighters[1].character][simulation->fighters[0].character];
    if (work && work->tail) {
        work->tail(work->context, player, working_context->input[player].direction,
                   working_context->order_notice, order, working_context->velocity_clipped[player]);
    }
    if (working_context->hooks && ki_combat_ai_hints_checked(working_context->hooks->ai_hints) &&
        working_context->runtime->players[player].error) {
        return 0;
    }
    /* 3854..3878, after P2's script and before ordinary grounded priority.
     * Effect actors can have taken the front since the previous update. */
    if (player && working_context->runtime->downed_priority && working_context->hooks &&
        working_context->hooks->order) {
        working_context->hooks->order(working_context->hooks->context,
                                      working_context->runtime->downed_priority & 1, 1);
    }
    /* B16C reads the walking direction before 02088 restores the saved input. */
    const uint16_t working_held = working_context->runtime->input.held[player];
    KiWorkingInputToken *token = &working_context->working[player];
    if (token->phase == KI_WORKING_PHASE_BODY) { /* 02088 ordinary exit restores the word. */
        ki_combat_input_exit_normal_raw(&working_context->runtime->input,
                                        working_context->hooks->working_input14, token);
    }
    if (working_context->timeout_input & (1u << player)) {
        working_context->runtime->input.held[player] = working_context->timeout_held[player];
        working_context->runtime->input.pressed[player] = working_context->timeout_pressed[player];
    }
    KiCombatActorContext *actor_context = context;
    /* 03904–039b0: ordinary grounded actors reassert character draw priority
     * every actor pass. Status sprites may have entered the front since the
     * last action transition, so begin/finish ordering alone is insufficient. */
    unsigned flags = actor_context->runtime->players[player].active
                         ? actor_context->runtime->players[player].flags
                         : 0;
    if (!(flags & 6) && !simulation->fighters[player].airborne) {
        if (!player) {
            actor_context->order_notice = 1;
        } else {
            if (actor_context->order_notice && order != 2 && actor_context->hooks &&
                actor_context->hooks->order) {
                actor_context->hooks->order(actor_context->hooks->context, player ^ order, 1);
            }
        }
    }
    bool boss = actor_context->runtime->boss_death_ticks &&
                actor_context->runtime->boss_death_player == player;
    if (boss && actor_context->runtime->boss_death_ticks < UINT16_MAX) {
        ++actor_context->runtime->boss_death_ticks;
    }
    if (actor_context->hooks && simulation->fighters[player].character == KI_CHARACTER_SABREWULF) {
        sabrewulf_trail(actor_context, simulation, player,
                        actor_context->runtime->players[player].flags, working_held);
    }
    if (actor_context->hooks && actor_context->hooks->ambient) {
        actor_context->hooks->ambient(actor_context->hooks->context, simulation,
                                      player); /* 03c28/03ce8 before status03d30. */
    }
    if (boss) {
        boss_death_tick(actor_context->runtime, actor_context->hooks, simulation, player);
    }
    if (actor_context->hooks && actor_context->hooks->effects &&
        actor_context->hooks->effect_bank &&
        !(simulation->fighters[player].character == KI_CHARACTER_CINDER &&
          !((simulation->tick + 222) & 1))) {
        /* 03c7c skips03d30 on Cinder's even-clock ember path, including
         * when the small-particle pool is full. */
        ki_effects_status_tick(actor_context->hooks->effects, actor_context->hooks->effect_bank,
                               simulation, player);
    }
    return flags;
}
