/* Action/reaction entry, return-to-motion cleanup and actor-local life/command preparation.
 * Private implementation included by ../combat.c; do not compile separately. */

/* Shared character-table addresses for fresh crouch and guard/reaction returns.
 * Keep these paths distinct: their permission masks and retained fields differ. */
static const uint32_t crouch_return_scripts[KI_CHARACTER_COUNT] = {
    0x88047b3e, 0x8805f3d6, 0x8806b4a6, 0x8804171c, 0x88076714, 0x880531d2,
    0x8805885c, 0x88065488, 0x88070e70, 0x8804cc3a, 0};
static const uint32_t crouch_free_scripts[KI_CHARACTER_COUNT] = {
    0x88047b30, 0x8805f3c8, 0x8806b498, 0x8804170e, 0x88076706, 0x880531c0,
    0x8805884e, 0x8806547a, 0x88070e62, 0x8804cc28, 0};

static void finish_action(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                          KiSimulation *simulation, KiFighter *fighter, KiCombatState *state,
                          unsigned player, bool down) {
    (void)hooks;
    runtime->cancels[player].mask = runtime->cancels[player].pressed = 0;
    runtime->guards[player].active = 0;
    /* Retiring the air normal follows the landing prefix. Its opcode 42
     * has already installed the next branch. Only idle enters 06738. */
    if (!(state->air && fighter->animation == KI_ANIM_LANDING)) {
        runtime->guards[player].block_script = 0;
    }
    runtime->commands[player].absorb_enabled = 0;  /* 06660; +F5 is kept until its writer runs. */
    runtime->commands[player].resource_hidden = 0; /* 0664c. */
    bool reaction = state->reaction != 0;
    state->reaction = 0;
    state->command_gate = 0;
    /* 03520 sends an airborne normal to the landing script, not idle setup
     * 066f8. Keep +AA/8A/B8 until that script ends. */
    if (!(state->air && fighter->animation == KI_ANIM_LANDING) && !(state->flags & 1)) {
        runtime->commands[player].priority = 0;
        runtime->commands[player].pending = runtime->commands[player].links =
            runtime->commands[player].combo = 0;
        runtime->commands[player].attack = runtime->commands[player].defense =
            runtime->commands[player].attack_class = 0;
    }
    state->active = 0;
    state->hit_life = 0;
    if (!(state->flags & 1)) {
        state->hurt = 0; /* The 06830 crouch return keeps +8B. */
    }
    fighter->combat_lock = false;
    fighter->action_visual = false;
    fighter->reaction_lock = false;
    /* 066f8 idle setup does not insert the fighter into painter order. */
    if (reaction) {
        runtime->vitals[player].chain_hits = 0;
        /* 85F4/8754 already measured the surface under this fighter.
         * A grounded reaction can end above the Castle floor baseline. */
        bool raised = simulation->stage == KI1_STAGE_CANYON ||
                      simulation->stage == KI1_STAGE_CASTLE_INTERIOR;
        fighter->airborne = raised ? fighter->shadow_height_q8 > 0
                                   : fighter->elevation_q8 > fighter->ground_q8;
        fighter->animation = KI_ANIM_IDLE;
        fighter->motion_controls = true;
    }
    /* An air special can clear +2E and run its own descent and landing before
     * opcode 0, without the free landing animation. Clear the airborne flag
     * once the fighter is on the ground; animation == JUMP does not mean it
     * is still in the air. */
    if (state->air && !fighter->reaction_landing && fighter->shadow_height_q8 <= 0 &&
        fighter->velocity_y_q8 < 0) {
        state->air = 0;
    }
    if (!state->air) {
        /* A special redirected through 33c40 completes its own landing VM.
         * Free-motion landing has been suspended while that VM owns recovery. */
        if (fighter->animation == KI_ANIM_LANDING) {
            fighter->animation = KI_ANIM_IDLE;
            fighter->motion_glow = 0;
        }
        if (state->flags & 1) {
            fighter->motion_group = state->group;
            fighter->motion_frame = state->frame;
            /* Fresh action11 keeps its free loop/2E bit2. Crouching attack/guard
             * returns instead run their source return prefix on later free ticks. */
            state->script = state->action == 11 ? crouch_free_scripts[fighter->character]
                                                : crouch_return_scripts[fighter->character];
        } else {
            fighter->reaction_landing = false;
            fighter->guard_interrupt = false;
        } /* 066f8 idle setup, including guard exit. */
        /* 066f8–06784 selects idle even when a standing special finishes with
         * residual height. Free-motion physics may continue after that handoff. */
        if (!(state->flags & 1) && fighter->airborne) {
            fighter->animation = KI_ANIM_IDLE;
        }
        ki_simulation_finish_action(fighter, player, (state->flags & 1) != 0, down);
    }
}

static KiCommandActor command_actor(const KiCombatRuntime *runtime, const KiSimulation *simulation,
                                    unsigned player) {
    const KiActorCommands *commands = &runtime->commands[player];
    const KiFighter *fighter = &simulation->fighters[player];
    const KiCombatState *state = &runtime->players[player];
    const KiVitalState *vitals = &runtime->vitals[player];
    return (KiCommandActor){.character = ki_character_original(fighter->character),
                            .flags = state->active        ? state->flags
                                     : fighter->crouching ? 1
                                                          : 0,
                            .hit_action = commands->hit_action,
                            .action = commands->action,
                            .hits = commands->hits,
                            .links = commands->links,
                            .charge_count = commands->charge_count,
                            .state_dc = commands->state_dc,
                            .second_bar = vitals->second_bar,
                            .danger = vitals->danger,
                            .finish = commands->finish,
                            .life_q8 = vitals->life_q8,
                            .danger_ticks = vitals->danger_ticks,
                            .shadow_height_q8 = fighter->shadow_height_q8};
}

enum { ACTION_LEGACY, ACTION_RAW_COMMAND, ACTION_RAW_DIRECT, ACTION_RAW_QUEUED };

static uint32_t read_le32(const unsigned char *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

/* 06410..06430 uses the current ID even when the strategy was selected
 * before Spinal copied the opponent. The action index can land in the
 * adjacent reaction or guard table. Only read retained eight-byte records.
 * Cinder has movement data in the four slots before the reaction table. */
static const unsigned char *copied_action_bytes(unsigned character, unsigned action,
                                                unsigned saved_id) {
    if (saved_id != ki_character_original(KI_CHARACTER_SPINAL) ||
        action >= action_counts[KI_CHARACTER_SPINAL]) {
        return NULL;
    }
    unsigned first = action_counts[character] + (character == KI_CHARACTER_CINDER ? 4 : 0);
    unsigned count = character == KI_CHARACTER_EYEDOL ? 58 : 64;
    if (action < first || action - first >= count) {
        return NULL;
    }
    return reaction_defs[character][action - first];
}

bool ki_combat_queued_action_valid(unsigned character, unsigned action, unsigned saved_id) {
    return character < KI_CHARACTER_COUNT &&
           (action < action_counts[character] || copied_action_bytes(character, action, saved_id));
}

/* A queued move and its opponent's input-selected move must use the
 * same unsigned F6 time for the collision priority comparisons. */
static uint16_t action_clock(const KiCombatHooks *hooks, const KiSimulation *simulation) {
    if (hooks && hooks->raw_actors && hooks->raw_actors->stamp_actions) {
        return hooks->raw_actors->frame_clock;
    }
    return (uint16_t)(simulation->tick + 222);
}

static bool select_action_ordered(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                  KiSimulation *simulation, unsigned player, unsigned action,
                                  unsigned stance, unsigned entry,
                                  uint16_t frame_clock /* arcade 0x726C */) {
    KiFighter *fighter = &simulation->fighters[player];
    KiCombatState *state = &runtime->players[player];
    KiActorCommands *commands = &runtime->commands[player];
    if (hooks && ki_combat_ai_hints_checked(hooks->ai_hints) &&
        !ki_combat_ai_hints_ready(hooks->ai_hints, false)) {
        return false;
    }
    KiActionDef copied;
    const KiActionDef *definition;
    if (action < action_counts[fighter->character]) {
        definition = &action_defs[fighter->character][action];
    } else {
        const unsigned char *bytes =
            entry == ACTION_RAW_QUEUED
                ? copied_action_bytes(fighter->character, action, commands->morph_character)
                : NULL;
        if (!bytes) {
            state->error = 0xc1000000u | action;
            return false;
        }
        /* Interpret bytes 4..7 as an action, even on a reaction record. */
        copied = (KiActionDef){.script = read_le32(bytes),
                               .group = bytes[4],
                               .hint_category = bytes[5],
                               .flags = bytes[6],
                               .combo = bytes[7]};
        definition = &copied;
    }
    if ((entry == ACTION_RAW_COMMAND || entry == ACTION_RAW_QUEUED) && hooks && hooks->order) {
        hooks->order(hooks->context, player, 1); /* 063ec->06314 precedes063fc. */
    }
    unsigned hits = state->hits;
    if (action != 11) {
        commands->action = action;
    }
    fighter->guard_interrupt = false; /* 0643c–06444 clears actor2E bit2 on action setup. */
    if (entry == ACTION_LEGACY) {
        commands->action_tick = action_clock(hooks, simulation);
    }
    if (hooks && hooks->ai_hints) {
        const KiCombatAiHintHooks *ai = hooks->ai_hints;
        assert(ki_combat_ai_hints_ready(ai, false));
        /* 06428..06444 precede the draw; script20/flags2C and cancel60
         * still belong to the old action until the later setup stores. */
        commands->attack_class = 0;
        state->hurt = 0; /* 06434 SB8B, before the eligible RNG draw. */
        runtime->guards[player].selection = runtime->guards[player].guard_class =
            0; /* 06428 SW88. */
        commands->combo = definition->combo;
        if (ki_combat_ai_hints_checked(ai)) {
            KiCpuAiHintResult result = ai->action_checked(
                ai->shared, &runtime->ai_actors[1u - player].hint,
                (uint8_t)ki_character_original(fighter->character), definition->hint_category,
                ai->result_owner, ai->random_checked, ai->random_context);
            if (result.status == KI_CPU_AI_HINT_UNSUPPORTED_RANDOM) {
                state->error = 0x88006484u;
                return false; /* No later action stores or new script/flags. */
            }
        } else {
            const KiCombatWorkHooks *work = combat_work(hooks);
            unsigned hint = definition->hint_category;
            unsigned prior_chance =
                work && work->action && hint < 40 ? ai->shared->chance[hint] : 0;
            bool notified = ai->action(ai->shared, &runtime->ai_actors[1u - player].hint,
                                       (uint8_t)ki_character_original(fighter->character),
                                       definition->hint_category, ai->result_owner, ai->random,
                                       ai->random_context);
            if (work && work->action) {
                KiActionWork event = {player, action, hint, prior_chance, notified, false};
                work->action(work->context, &event);
            }
        }
    }
    commands->priority = 0;
    commands->previous_reaction = commands->defense = commands->attack_class = 0;
    commands->pending = commands->links = 0;
    commands->combo = definition->combo;
    runtime->cancels[player].mask = runtime->cancels[player].pressed = 0;
    runtime->guards[player].active = runtime->guards[player].selection =
        runtime->guards[player].guard_class = 0;
    runtime->guards[player].block_script = 0;
    if (entry == ACTION_LEGACY && hooks && hooks->order) {
        hooks->order(hooks->context, player, 1);
    }
    if (entry != ACTION_LEGACY ||
        (hooks && hooks->raw_actors && hooks->raw_actors->stamp_actions)) {
        /* 06510 loads descriptor byte 4; the SB to +1C at 06514 comes before
         * +34 and +20. Later writes to the current group leave +1C alone. */
        runtime->base_group[player] = (uint8_t)definition->group;
    }
    *state = (KiCombatState){.script = definition->script,
                             .action = action,
                             .group = definition->group,
                             .flags = definition->flags,
                             .active = 1,
                             .air = stance == 2,
                             .hits = hits};
    /* Original action setup 0x88006540 clears the entire +0x38 word. */
    if (entry == ACTION_RAW_DIRECT || entry == ACTION_RAW_QUEUED) {
        fighter->push_notice &= ~UINT32_C(0xff); /* Represented3A;3B unowned. */
    } else {
        fighter->push_notice = 0;
    }
    fighter->walk_phase_q8 = 0;
    fighter->action_mask = fighter->command_mask = 0;
    if (entry != ACTION_RAW_DIRECT && entry != ACTION_RAW_QUEUED && stance == 2 &&
        fighter->animation == KI_ANIM_LANDING) {
        /* A positive-height landing can select an air action after its prefix.
         * The new VM replaces that landing pose/clock, just as on other air entry. */
        fighter->animation = KI_ANIM_JUMP;
        fighter->motion_controls = false;
    }
    if (entry != ACTION_RAW_QUEUED && !stance && fighter->animation == KI_ANIM_LANDING) {
        fighter->animation = KI_ANIM_IDLE;
        fighter->motion_controls = true;
        fighter->airborne = false;
    }
    fighter->reaction_lock = false; /* New action flags replace the reacting handler. */
    fighter->combat_lock = true;
    fighter->action_visual = true;
    fighter->crouching = (definition->flags & 1) != 0;
    if (entry == ACTION_RAW_COMMAND || entry == ACTION_RAW_QUEUED) {
        commands->action_tick = frame_clock; /* Caller03840..03848. */
    }
    return true;
}

static bool select_action(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                          KiSimulation *simulation, unsigned player, unsigned action,
                          unsigned stance) {
    return select_action_ordered(runtime, hooks, simulation, player, action, stance, ACTION_LEGACY,
                                 0);
}

static bool fulgore_eye_laser_buffer_open(const KiCombatRuntime *runtime,
                                          const KiSimulation *simulation, unsigned player) {
    const KiCombatState *state = &runtime->players[player];
    const KiFighter *fighter = &simulation->fighters[player];

    enum { FULGORE_HK_AUTO = 42, HK_AUTO_LINKER_GATE = 1 };

    return (runtime->bug_fixes & KI_BUG_FIX_FULGORE_EYE_LASER) &&
           fighter->character == KI_CHARACTER_FULGORE && state->active && !state->reaction &&
           !state->air && state->action == FULGORE_HK_AUTO &&
           state->command_gate == HK_AUTO_LINKER_GATE && (fighter->action_mask & 32) &&
           (runtime->players[1 - player].flags & 16) &&
           simulation->fighters[1 - player].shadow_height_q8 <= 0;
}

static KiCommandResult select_command(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                      KiSimulation *simulation, unsigned player, unsigned mask,
                                      unsigned stance, uint16_t ultra_mode /* arcade 0x9F12 */,
                                      uint8_t finish_625e /* meaning unknown */,
                                      bool raw_actor_flags,
                                      uint16_t frame_clock /* arcade 0x726C */) {
    KiFighter *fighter = &simulation->fighters[player];
    KiCombatState *state = &runtime->players[player];
    KiActorCommands *commands = &runtime->commands[player];
    KiCommandContext view = {.history = runtime->input.samples[player],
                             .cursor = runtime->input.cursor,
                             .player = player,
                             .stance = stance,
                             .facing = fighter->facing,
                             .distance_q8 = simulation->separation_distance_q8,
                             .self = command_actor(runtime, simulation, player),
                             .opponent = command_actor(runtime, simulation, 1 - player),
                             .permission_mask = fighter->action_mask,
                             .command_mask = fighter->command_mask,
                             .gate = state->command_gate,
                             .pending = commands->pending,
                             .pending_metadata = commands->pending_metadata,
                             .ultra_mode = ultra_mode,
                             .global_finish_625e = finish_625e,
                             .selection_ff = commands->selection_ff,
                             .pressed = mask,
                             .released = runtime->input.released[player]};
    if (!raw_actor_flags && stance < 2 && runtime->input.count > 1 &&
        fulgore_eye_laser_buffer_open(runtime, simulation, player)) {
        enum { BUFFER_FRAMES = 6 };

        const unsigned previous_samples = runtime->input.count - 1;
        view.fulgore_eye_laser_buffer =
            previous_samples < BUFFER_FRAMES ? previous_samples : BUFFER_FRAMES;
    }
    if (raw_actor_flags) {
        /* The arcade matcher reads +2C as it is, including bits 2/4 and the
         * high bits. The free-motion animation does not stand in for it. */
        view.self.flags = (uint8_t)runtime->players[player].flags;
        view.opponent.flags = (uint8_t)runtime->players[1 - player].flags;
    }
    if (hooks && hooks->effects) {
        for (unsigned i = 2; i < 32; ++i) {
            const KiEffect *e = &hooks->effects->actors[i];
            if (e->type == 18 && e->eligibility && e->owner == player) {
                view.owned_projectile = true;
            }
        }
    }
    const KiCombatWorkHooks *work = combat_work(hooks);
    unsigned search = 0;
    bool observed = work && work->command && (mask & view.permission_mask & 63);
    bool qualified = observed && ki_commands_press_cycles(&view, &search);
    KiCommandResult result = ki_commands_select(&view);
    if (observed) {
        work->command(work->context, player, qualified ? search : 0, &result);
    }
    fighter->action_mask = view.permission_mask;
    fighter->command_mask = view.command_mask;
    state->command_gate = view.gate;
    commands->pending = view.pending;
    commands->pending_metadata = view.pending_metadata;
    commands->selection_ff = view.selection_ff;
    if (result.error) {
        state->error = 0xc0000000u | result.error;
        return result;
    }
    if (result.action < 0) {
        return result;
    }
    runtime->commands[1 - player].received_metadata = result.metadata;
    if (select_action_ordered(runtime, hooks, simulation, player, (unsigned)result.action, stance,
                              raw_actor_flags ? ACTION_RAW_COMMAND : ACTION_LEGACY, frame_clock)) {
        if (result.candidate == KI_COMMAND_EYEDOL_ULTRA) {
            state->script = EYEDOL_ULTRA_BASE;
        }
    } else if (hooks && ki_combat_ai_hints_checked(hooks->ai_hints)) {
        result.error = state->error ? state->error : KI_COMMAND_BAD_CONTEXT;
    }
    return result;
}

KiCommandResult ki_combat_select_command_raw_state(KiCombatRuntime *runtime,
                                                   const KiCombatHooks *hooks,
                                                   KiSimulation *simulation, unsigned player,
                                                   unsigned stance, uint16_t ultra_mode,
                                                   uint8_t finish_625e, uint16_t frame_clock) {
    if (!runtime || !simulation || !hooks || !hooks->effects ||
        (ki_combat_ai_hints_checked(hooks->ai_hints) &&
         !ki_combat_ai_hints_ready(hooks->ai_hints, false)) ||
        player >= 2 || stance >= 3 ||
        simulation->fighters[player].character >= KI_CHARACTER_COUNT ||
        simulation->fighters[1 - player].character >= KI_CHARACTER_COUNT ||
        (simulation->fighters[player].facing != 1 && simulation->fighters[player].facing != -1) ||
        runtime->input.cursor >= 256 || runtime->input.count > 256) {
        return (KiCommandResult){.action = -1, .error = KI_COMMAND_BAD_CONTEXT};
    }
    return select_command(runtime, hooks, simulation, player, runtime->input.pressed[player],
                          stance, ultra_mode, finish_625e, true, frame_clock);
}

KiRawDirectResult ki_combat_consume_direct_raw_state(KiCombatRuntime *runtime,
                                                     const KiCombatHooks *hooks,
                                                     KiSimulation *simulation, unsigned player,
                                                     uint16_t frame_clock) {
    if (!runtime || !simulation || !hooks || !hooks->order || !hooks->ai_hints ||
        !ki_combat_ai_hints_ready(hooks->ai_hints, false) || player >= 2 ||
        simulation->fighters[player].character >= KI_CHARACTER_COUNT ||
        (simulation->fighters[player].facing != -1 && simulation->fighters[player].facing != 1)) {
        return (KiRawDirectResult){KI_RAW_DIRECT_BAD_CONTEXT, 0, 0};
    }
    if (ki_combat_ai_hints_checked(hooks->ai_hints) && runtime->players[player].error) {
        return (KiRawDirectResult){KI_RAW_DIRECT_STOPPED, 0, runtime->players[player].error};
    }
    KiActorCommands *commands = &runtime->commands[player];
    uint8_t action = commands->queued_action; /* 03554, not the matcher pending A9. */
    if (!action) {
        return (KiRawDirectResult){KI_RAW_DIRECT_EMPTY, 0, 0x88003568u};
    }
    commands->queued_action = 0; /* 03564 delay slot before03838/063EC. */
    unsigned character = simulation->fighters[player].character;
    if (!ki_combat_queued_action_valid(character, action, commands->morph_character)) {
        /* The port's limit, not an arcade bounds check. Keep the +BF, draw
         * order, +1E and +88 writes made before the descriptor load at 6430;
         * do not start or retry another action. */
        hooks->order(hooks->context, player, 1);
        if (action != 11) {
            commands->action = action;
        }
        commands->attack_class = 0;
        runtime->players[player].hurt = 0;
        runtime->players[player].error = 0x88006430u;
        return (KiRawDirectResult){KI_RAW_DIRECT_UNSUPPORTED_ACTION, action, 0x88006430u};
    }
    if (!select_action_ordered(runtime, hooks, simulation, player, action, 0, ACTION_RAW_QUEUED,
                               frame_clock)) {
        return (KiRawDirectResult){KI_RAW_DIRECT_UNSUPPORTED_RANDOM, action,
                                   runtime->players[player].error};
    }
    return (KiRawDirectResult){KI_RAW_DIRECT_DISPATCHED, action, 0x8800384cu};
}

/* Raw motion uses the source low32 arithmetic, including signed halfword
 * loads and arithmetic shifts. Avoid host signed overflow and fallback rates. */
static int32_t raw_motion_word(uint32_t value) {
    return value <= INT32_MAX ? (int32_t)value : -1 - (int32_t)(UINT32_MAX - value);
}

static int32_t raw_motion_half(uint16_t value) {
    return value < 0x8000u ? (int32_t)value : (int32_t)value - 65536;
}

static int32_t raw_motion_shift(uint32_t value, unsigned shift) {
    uint32_t shifted = value >> shift;
    if (value & UINT32_C(0x80000000)) {
        shifted |= UINT32_MAX << (32 - shift);
    }
    return raw_motion_word(shifted);
}

static bool raw_motion_context(const KiCombatRuntime *runtime, const KiSimulation *simulation,
                               unsigned player) {
    return runtime && simulation && player < 2 &&
           simulation->fighters[player].character == KI_CHARACTER_SABREWULF &&
           (simulation->fighters[player].facing == 1 || simulation->fighters[player].facing == -1);
}

static KiRawMotionResult jump_raw_ordered(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                          KiSimulation *simulation, unsigned player,
                                          uint8_t round_ticks /* arcade 0x6228 */,
                                          uint8_t jump_gate /* arcade +0x46 */, bool hooked) {
    /* Mountain Temple here includes every KI2 stage. */
    if (!raw_motion_context(runtime, simulation, player) ||
        (simulation->stage != KI1_STAGE_BOXING_GYM &&
         !(hooked && simulation->stage == KI1_STAGE_MOUNTAIN_TEMPLE)) ||
        (hooked &&
         (!hooks || !hooks->ai_hints || !ki_combat_ai_hints_ready(hooks->ai_hints, false)))) {
        return (KiRawMotionResult){KI_RAW_MOTION_BAD_CONTEXT, 0};
    }
    if (hooked && ki_combat_ai_hints_checked(hooks->ai_hints) && runtime->players[player].error) {
        return (KiRawMotionResult){KI_RAW_MOTION_STOPPED, runtime->players[player].error};
    }
    KiFighter *fighter = &simulation->fighters[player];
    uint16_t held = runtime->input.held[player];
    if (round_ticks >= 33 || !(held & fighter->action_mask & 0x40) || jump_gate ||
        !(uint16_t)runtime->vitals[player].life_q8) {
        return (KiRawMotionResult){KI_RAW_MOTION_NO_JUMP, 0};
    }
    /* For player 1, 0335C loads 0x8808BE68 before 03360 overwrites it with
     * player 0's coordinate. The game has no value for that address, so the
     * jump stops. The version without hooks keeps its earlier stage 0 limit. */
    if (hooked && player) {
        return (KiRawMotionResult){KI_RAW_MOTION_BAD_CONTEXT, 0};
    }
    uint32_t delta =
        (uint32_t)simulation->fighters[1 - player].screen_x_q16 - (uint32_t)fighter->screen_x_q16;
    unsigned toward = raw_motion_word(delta) < 0 ? 0x100u : 0x200u;
    unsigned away = toward ^ 0x300u;
    unsigned variant = (held & toward) ? 1u : (held & away) ? 2u : 0u;
    /* Sabre8806F11C+08/+10/+18: signed vy/gravity/vx before direct action12. */
    fighter->velocity_y_q8 = variant ? 2688 : 2816;
    fighter->gravity = variant == 2 ? 168 : 152;
    fighter->velocity_x_q8 = variant == 2 ? -960 : variant == 1 ? 1024 : 0;
    if (!select_action_ordered(runtime, hooks, simulation, player, 12, 2, ACTION_RAW_DIRECT, 0)) {
        return (KiRawMotionResult){KI_RAW_MOTION_UNSUPPORTED_RANDOM,
                                   runtime->players[player].error};
    }
    fighter->action_mask = fighter->command_mask = 0x3f;
    fighter->motion_axis_x = simulation->axis_x;
    fighter->motion_axis_z = simulation->axis_z;
    return (KiRawMotionResult){KI_RAW_MOTION_JUMP_STARTED, 0};
}

KiRawMotionResult ki_combat_jump_raw_state(KiCombatRuntime *runtime, KiSimulation *simulation,
                                           unsigned player, uint8_t round_ticks,
                                           uint8_t jump_gate) {
    return jump_raw_ordered(runtime, NULL, simulation, player, round_ticks, jump_gate, false);
}

KiRawMotionResult ki_combat_jump_raw_hooks_state(KiCombatRuntime *runtime,
                                                 const KiCombatHooks *hooks,
                                                 KiSimulation *simulation, unsigned player,
                                                 uint8_t round_ticks, uint8_t jump_gate) {
    return jump_raw_ordered(runtime, hooks, simulation, player, round_ticks, jump_gate, true);
}

KiRawMotionResult ki_combat_walk_raw_state(KiCombatRuntime *runtime, KiSimulation *simulation,
                                           unsigned player) {
    /* Mountain Temple here includes every KI2 stage. */
    if (!raw_motion_context(runtime, simulation, player) ||
        (simulation->stage != KI1_STAGE_BOXING_GYM &&
         simulation->stage != KI1_STAGE_MOUNTAIN_TEMPLE) ||
        (runtime->players[player].flags & 6)) {
        return (KiRawMotionResult){KI_RAW_MOTION_BAD_CONTEXT, 0};
    }
    KiFighter *fighter = &simulation->fighters[player];
    KiCombatState *state = &runtime->players[player];
    fighter->motion_axis_z = simulation->axis_z; /* 039C4 precedes039DC. */
    fighter->motion_axis_x = simulation->axis_x;
    uint32_t phase = (uint32_t)raw_motion_half(fighter->walk_phase_q8);
    const uint32_t period = 45 * 256; /* Byte at8806B230. */
    unsigned held = runtime->input.held[player];
    bool crouch = (state->flags & 1) != 0;
    if (!(held & 0x300)) {
        fighter->walk_phase_q8 = 0;
        unsigned notice = fighter->push_notice & 0xffu;
        if (!notice) {
            return (KiRawMotionResult){KI_RAW_MOTION_WALK_DONE, 0};
        }
        --notice;
        fighter->push_notice = (fighter->push_notice & ~UINT32_C(0xff)) | notice;
        if (notice < 5 || crouch) {
            return (KiRawMotionResult){KI_RAW_MOTION_WALK_DONE, 0};
        }
        phase -= 192;
        if (raw_motion_word(phase) < 0) {
            phase += period;
        }
        fighter->walk_phase_q8 = (uint16_t)phase;
    } else {
        int32_t rate = raw_motion_half(fighter->motion_rate);
        uint32_t step = (uint32_t)raw_motion_shift((uint32_t)rate * 320u, 8);
        int32_t speed = 0;
        /* The arcade stores a halfword 0 at +3A; the game holds only byte +3A. */
        fighter->push_notice &= ~UINT32_C(0xff);
        if (held & 0x200) {
            phase += fighter->facing > 0 ? step : 0u - step;
            speed = crouch ? 0 : fighter->facing > 0 ? 576 : -384;
        }
        if (held & 0x100) {
            phase += fighter->facing > 0 ? 0u - step : step;
            speed = crouch ? 0 : fighter->facing > 0 ? -384 : 576;
        }
        if (raw_motion_word(phase) <= 0) {
            phase += period;
        }
        if (raw_motion_word(phase - period) >= 0) {
            phase -= period;
        }
        fighter->walk_phase_q8 = (uint16_t)phase;
        uint32_t product = (uint32_t)rate * (uint32_t)speed;
        uint32_t axis_x = (uint32_t)fighter->motion_axis_x;
        uint32_t axis_z = (uint32_t)fighter->motion_axis_z;
        if (player) {
            axis_x = 0u - axis_x;
            axis_z = 0u - axis_z;
        }
        int32_t dx = raw_motion_shift(product * axis_x, 16);
        int32_t dz = raw_motion_shift(product * axis_z, 16);
        fighter->x_q8 = raw_motion_word((uint32_t)fighter->x_q8 + (uint32_t)dx);
        fighter->depth_q8 = raw_motion_word((uint32_t)fighter->depth_q8 + (uint32_t)dz);
        if (crouch) {
            return (KiRawMotionResult){KI_RAW_MOTION_CROUCH_CONTINUE, 0};
        }
    }
    /* Source uses full A2>>8 afterSH38, without reloading or reducing it.
     * The exact Sabre45-byte bank is three copies each of frames1..15. */
    uint32_t index = phase >> 8;
    if (index >= 45) {
        return (KiRawMotionResult){KI_RAW_MOTION_MISSING_FRAME, UINT32_C(0x8806b232) + index};
    }
    unsigned frame = index / 3 + 1;
    state->frame = (state->frame & ~0xffu) | frame; /* SB to +14; upper bits kept. */
    runtime->base_group[player] = 1;                /* 03BB8 SB before 03BBC SW. */
    state->group = 1;
    state->script = 0;
    fighter->walk_frame = (uint16_t)((fighter->walk_frame & 0xff00u) | frame);
    return (KiRawMotionResult){KI_RAW_MOTION_WALK_DONE, 0};
}

static void select_input_action(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                KiSimulation *simulation, unsigned player, unsigned mask,
                                unsigned stance, const KiInput *input) {
    (void)select_command(runtime, hooks, simulation, player, mask, stance,
                         runtime->announcer.ultra_mode, 0, false, 0);
    (void)input;
}

unsigned ki_combat_action_count(unsigned character) {
    return character < KI_CHARACTER_COUNT ? action_counts[character] : 0;
}

unsigned ki_combat_default_palette(unsigned character) {
    /* Original first body palettes, same defaults as build_fighter_stream.py. */
    static const uint8_t palettes[] = {7, 32, 44, 1, 49, 19, 25, 37, 55, 13, 61};
    return character < KI_CHARACTER_COUNT ? palettes[character] : 0;
}

static void restore_morph(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                          KiSimulation *simulation, unsigned player, unsigned action) {
    KiActorCommands *commands = &runtime->commands[player];
    if (!commands->morph_character) {
        return;
    }
    simulation->fighters[player].character = ki_character_native(commands->morph_character);
    commands->body_palette = commands->morph_palette;
    commands->morph_character = commands->morph_palette = commands->queued_action = 0;
    select_action(runtime, hooks, simulation, player, action,
                  0); /* 0794c→03838 includes order/F6 and then executes the new VM. */
}

/* 036c8–03778, result poses with cinematics enabled.
 * Ordinary wins also enter this branch with type0. 063ec inserts the painter;
 * finishing wins use063fc. Both bypass03848's F6 store. */
static void finishing_result_pose_begin(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                        KiSimulation *simulation, unsigned player) {
    KiFinishingState *finishing = &runtime->finishing;
    KiCombatState *state = &runtime->players[player];
    bool loser = player == (finishing->result_owner & 1);
    if (!finishing->result_owner || finishing->result_ticks != 190 || runtime->boss_death_ticks ||
        (state->flags & 16) || (loser && runtime->result_mode == KI_RESULT_ORDINARY)) {
        return;
    }
    static const uint8_t winners[] = {68, 86, 60, 93, 60, 95,
                                      60, 72, 91, 93, 37}; /* Original E147 indexed by character. */
    static const uint8_t alternate[] = {75, 22, 68, 97, 79, 98,
                                        80, 78, 84, 31, 36}; /* Original E153. */
    KiFighter *fighter = &simulation->fighters[player];
    KiActorCommands *commands = &runtime->commands[player];
    unsigned action =
        (loser || runtime->result_mode == KI_RESULT_TIMEOUT_DRAW ? alternate
                                                                 : winners)[fighter->character];
    if (!finishing->type && hooks && hooks->order) {
        hooks->order(hooks->context, player, 1); /* 03708→063ec→06314. */
    }
    const KiActionDef *definition = &action_defs[fighter->character][action];
    if (hooks && hooks->raw_actors && hooks->raw_actors->stamp_actions) {
        runtime->base_group[player] = (uint8_t)definition->group; /* 0376C returns after 06514. */
    }
    commands->action = action;
    commands->combo = definition->combo;
    commands->pending = commands->links = commands->priority = commands->defense =
        commands->attack_class = 0;
    runtime->cancels[player].mask = runtime->cancels[player].pressed = 0;
    runtime->guards[player].active = runtime->guards[player].selection =
        runtime->guards[player].guard_class = 0;
    runtime->guards[player].block_script = 0;
    unsigned hits = state->hits;
    *state = (KiCombatState){.script = definition->script,
                             .action = action,
                             .group = definition->group,
                             .flags = definition->flags,
                             .active = 1,
                             .hits = hits};
    fighter->guard_interrupt = false;
    fighter->push_notice = fighter->walk_phase_q8 = 0;
    fighter->action_mask = fighter->command_mask = 0;
    fighter->reaction_lock = false;
    fighter->combat_lock = true;
    fighter->action_visual = true;
    fighter->crouching = (definition->flags & 1) != 0;
}

static void begin_reaction(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                           KiSimulation *simulation, unsigned player, unsigned id) {
    runtime->cancels[player].mask = runtime->cancels[player].pressed = 0;
    KiFighter *fighter = &simulation->fighters[player];
    KiCombatState *state = &runtime->players[player];
    const unsigned char *definition = reaction_defs[fighter->character][id & 63];
    runtime->guards[player].active = runtime->guards[player].selection =
        runtime->guards[player].guard_class = 0;
    runtime->guards[player].block_script = 0;
    /* 065DC stores descriptor byte 4 as a halfword. Its high byte
     * clears hit_action below. 065E4 uses byte 5 for the current group. */
    if (hooks && hooks->raw_actors && hooks->raw_actors->stamp_actions) {
        runtime->base_group[player] = definition[4];
    }
    runtime->commands[player].previous_reaction = runtime->commands[player].hit_action =
        runtime->commands[player].links = runtime->commands[player].combo = 0;
    runtime->commands[player].attack = runtime->commands[player].defense = 0;
    runtime->commands[player].absorb_enabled = 0; /* 06598–0666c reaction cleanup. */
    runtime->commands[player].resource_hidden = 0;
    /* 06638–06650: reaction setup clears the entire94 halfword and starts
     * the fade-out. The hit caller's0990c cleanup runs afterwards; guards
     * and absorbed responses can bypass this setup entirely. */
    runtime->commands[player].render_flags = 0;
    runtime->commands[player].glow_phase |= 0xc0;
    if (definition[7]) {
        runtime->commands[1 - player].hit_action = runtime->commands[1 - player].action = 0;
    }
    unsigned hits = state->hits, hurt_selector = state->hurt,
             gate = state->command_gate & 64 ? state->command_gate : 0;
    *state = (KiCombatState){.command_gate = gate,
                             .script = read_le32(definition),
                             .flags = definition[6],
                             .group = definition[5],
                             .active = 1,
                             .reaction = id + 1,
                             .hits = hits,
                             .hurt = hurt_selector};
    uint32_t address = state->script;
    for (unsigned n = 0; n < 64 && !script_byte(player, address); ++n) {
        address += 4;
    }
    state->frame = script_byte(player, address);
    fighter->reaction_landing = false;
    fighter->guard_interrupt = false; /* 06658 clears actor2E for every new reaction. */
    fighter->combat_lock = true;
    fighter->reaction_lock = true;
    fighter->crouching = (state->flags & 1) != 0;
    fighter->animation = KI_ANIM_IDLE;
    fighter->motion_controls = false;
    /* 06598–0666c preserves velocity28 and hurt8B until the reaction script. */
    /* Reaction setup 0x880065dc preserves the +38 word, unlike actions. */
    if (!gate) {
        fighter->action_mask = fighter->command_mask = 0;
        runtime->commands[player].pending = 0;
    }
    fighter->action_visual = true;
    fighter->action_group = state->group;
    fighter->action_frame = state->frame;
    fighter->action_glow = 0;
    fighter->action_timer_q8 = 0;
}

/* 03134: danger may begin inside opcode25's extended get-up branch;
 * entering it is not a new reaction/action selection. */
/* 07284 publishes to the other slot before the source starts its reaction. */
static bool publish_reaction_hint(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                  const KiSimulation *simulation, unsigned player) {
    const KiCombatAiHintHooks *ai = hooks ? hooks->ai_hints : NULL;
    if (!ai || !ai->reaction || !ai->random || ki_combat_ai_hints_checked(ai)) {
        return false;
    }
    KiCpuAiHintActor actors[2];
    for (unsigned p = 0; p < 2; p++) {
        actors[p] = (KiCpuAiHintActor){.hint = runtime->ai_actors[p].hint,
                                       .character =
                                           ki_character_original(simulation->fighters[p].character),
                                       .flags = (uint8_t)runtime->players[p].flags,
                                       .danger = runtime->vitals[p].danger,
                                       .finish = runtime->commands[p].finish,
                                       .reaction = runtime->vitals[p].half_damage,
                                       .stun_cooldown = runtime->commands[p].stun_cooldown};
    }
    ai->reaction(actors, player, ai->effective_level, ai->mode_625e, ai->random,
                 ai->random_context);
    runtime->ai_actors[1 - player].hint = actors[1 - player].hint;
    KiCombatState *state = &runtime->players[player];
    state->flags = (state->flags & ~255u) | actors[player].flags;
    runtime->commands[player].finish = actors[player].finish;
    runtime->commands[player].stun_cooldown = actors[player].stun_cooldown;
    runtime->vitals[player].half_damage = actors[player].reaction;
    return true;
}

static void enter_danger(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                         const KiSimulation *simulation, unsigned player) {
    KiVitalState *vitals = &runtime->vitals[player];
    KiCombatState *state = &runtime->players[player];
    state->flags &= ~16u;                 /* 03140..03148 precedes F4 and distance read. */
    runtime->reaction_ticks[player] = 10; /* 03150, before danger/5518 publication. */
    unsigned distance = (uint32_t)simulation->separation_distance_q8 >> 8; /* SRL 0315C. */
    if (distance < 192) {
        distance = 192;
    }
    if (distance > 320) {
        distance = 320;
    }
    vitals->danger = 81 - distance / 5;
    vitals->half_damage = 1;
    vitals->danger_ticks = 500;
    runtime->commands[player].finish = 1;
    runtime->announcer.suppression = 180;
    runtime->commands[player].stun_cooldown = 180; /* 031c4. */
    runtime->announcer.danger_dialog = 192;        /* 031d8–031e4. */
    if (hooks && hooks->sound) {                   /* 031cc calls03e24, bypassing newly set622b. */
        KiSoundEvent event = {simulation->tick + 1,
                              0x880031cc,
                              5518,
                              simulation->fighters[player].character,
                              player,
                              1,
                              0};
        hooks->sound(hooks->sound_context, &event);
    }
}

/* 02884..02988: 02dcc/02e3c need only the high halfword of the working
 * controller word, and every replacement word has a zero high halfword.
 * Read it before observers run; the sampled history is not changed.
 * KiGame supplies the finishing locks and match clock; without them, the
 * fighter's finishing type stands in and the clock check is skipped. */
static uint16_t timer_working_pressed(const KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                      unsigned player) {
    unsigned lock =
        hooks && hooks->finishing_locks ? hooks->finishing_locks[0] : runtime->finishing.type;
    if (lock == 90) {
        return (uint16_t)runtime->input.pressed[player];
    }
    if (lock || (hooks && hooks->match_clock && !*hooks->match_clock) ||
        (!(uint16_t)runtime->vitals[player].life_q8 && !(uint8_t)runtime->vitals[player].danger) ||
        runtime->boss_death_ticks || (uint8_t)runtime->finish_committed ||
        runtime->finishing.result_ticks || (uint8_t)runtime->round_ticks >= 32) {
        return 0;
    }
    return (uint16_t)runtime->input.pressed[player];
}

/* The arcade's subtraction from +18 wraps at 32 bits. Do it unsigned to avoid
 * signed overflow, then store the same bits in the signed field. */
static void timer_mash_clock(KiCombatState *state) {
    uint32_t word = (uint32_t)state->timer_q8 - 0x300u;
    int32_t value;
    memcpy(&value, &word, sizeof(value));
    state->timer_q8 = value;
}

/* 027c4–0286c: previous projected anchors define the source split, before
 * this actor's input, motion and VM. CE=-1 clears on the following update. */
KI_ALWAYS_INLINE void prepare_body_clip(const KiSimulation *simulation, unsigned player,
                                        const KiFighter *fighter, KiActorCommands *commands) {
    if ((int8_t)commands->body_clip_mode < 0) {
        commands->body_clip_mode = 0;
        commands->body_clip = 0;
    } else if (commands->body_clip_mode == 1) {
        static const int8_t offsets[KI_CHARACTER_COUNT] = {
            6, 8, 0, 6, 3, 6, 6, 18, 16, 0, 0}; /* 33ee2 + original ID */
        const KiFighter *o = &simulation->fighters[1 - player];
        int delta = (fighter->screen_x_q16 >> 16) - (o->screen_x_q16 >> 16);
        int offset = offsets[o->character];
        if (delta < 0) {
            offset = -offset;
        }
        int cut = (o->screen_x_q16 >> 16) + ((int)o->projection_scale * offset >> 12);
        if (cut < 0) {
            cut = 0;
        }
        if (cut > 320) {
            cut = 320;
        }
        commands->body_clip = (uint32_t)cut << (delta < 0 ? 16 : 0);
    }
}

/* 02994 precedes score/reaction preparation. ActorDB latches even when
 * the >=4000 voice is suppressed; shared Glacius8509 is consumed once. */
KI_ALWAYS_INLINE void prepare_low_life_notice(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                              const KiSimulation *simulation, unsigned player,
                                              const KiFighter *fighter,
                                              const KiVitalState *vitals) {
    unsigned notice = 1u << player;
    if (vitals->life_q8 <= 0x2000 && !(runtime->announcer.music_flags & notice)) {
        runtime->announcer.music_flags |= notice;
        emit_sound(runtime, hooks, simulation->tick + 1, fighter->character, player,
                   vitals->second_bar ? 5323 : 5326, true, 0x880029cc);
        if (vitals->second_bar && !(runtime->announcer.music_flags & 4)) {
            runtime->announcer.music_flags |= 4;
            emit_sound(runtime, hooks, simulation->tick + 1, fighter->character, player, 2, true,
                       0x880029f0);
        }
    }
}

/* 02C58 runs after the 029CC/029F0 notices and before score, +DD and the life
 * checks. A later store at 03260 must keep its new value of 224. Returns false
 * when the protection byte cannot be represented. */
KI_ALWAYS_INLINE bool prepare_raw_counters(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                           unsigned player, KiFighter *fighter,
                                           KiActorCommands *commands) {
    int32_t a5 = fighter->recovery_protection;
    if (a5 < 0 || a5 > UINT8_MAX) {
        hooks->raw_actors->results[player] = (KiRawActorPhaseResult){
            .status = KI_RAW_ACTOR_UNSUPPORTED, .source_address = 0x88002c58u};
        return false; /* Preserve earlier prefix effects; no invented byte truncation. */
    }
    fighter->recovery_protection = a5 >= 2 ? a5 - 2 : 0; /* LBU/subtract/clamp/SB. */
    if (!commands->finish && commands->stun_cooldown) {
        --commands->stun_cooldown; /* 02C70..02C8C, before DE/46/F4/score. */
    }
    if (fighter->boundary_hold) {
        --fighter->boundary_hold;
    }
    if (runtime->jump_gate[player]) {
        --runtime->jump_gate[player];
    }
    if (runtime->reaction_ticks[player]) {
        --runtime->reaction_ticks[player]; /* 02CB8. */
    }
    return true;
}

/* 02d64–02eb4: the danger timer outside a reaction, its button mash and the
 * finishing response at its end. True when the source skips to 03294. */
KI_ALWAYS_INLINE bool prepare_danger_timer(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                           KiSimulation *simulation, unsigned player,
                                           KiFighter *fighter, KiCombatState *state,
                                           KiActorCommands *commands, KiVitalState *vitals,
                                           uint16_t working_pressed, bool *revived) {
    int remaining = (uint16_t)vitals->danger_ticks; /* 02d64 LHU. */
    if (remaining) {
        int threshold = (uint8_t)commands->finish ? 70 : 0;
        unsigned lock =
            hooks && hooks->finishing_locks ? hooks->finishing_locks[0] : runtime->finishing.type;
        if (!threshold) {
            --remaining;
        } else if (hooks && hooks->match_clock && !*hooks->match_clock) {
            remaining = 10; /* 02d90: bypass mash and locks on fullword0. */
        } else if (!(uint8_t)vitals->danger) {
            for (unsigned bits = working_pressed & 0x3ffu; bits; bits >>= 1) {
                if (bits & 1) {
                    remaining -= 3;
                    timer_mash_clock(state);
                }
            }
            --remaining;
        } else if (!(uint8_t)runtime->finish_committed && !lock) {
            if (working_pressed & 0x3ffu) {
                unsigned next = (unsigned)(uint8_t)vitals->danger + 1;
                vitals->danger = (uint8_t)next; /* Compare untruncated next. */
                timer_mash_clock(state);
                if (next >= 86) {
                    commands->stun = commands->finish = 0;
                    vitals->danger_ticks = 0; /* 02df8 SW90 before sound observers. */
                    vitals->life_q8 = 256;
                    fighter->zero_life = false;
                    emit_sound(runtime, hooks, simulation->tick + 1, fighter->character, player,
                               3156, true, 0x88002e04);
                    emit_sound(runtime, hooks, simulation->tick + 1, fighter->character, player,
                               1156, true, 0x88002e0c);
                    state->script = 0; /* 02e20 after both sounds. */
                    /* Stop the action only. The arcade does not run idle
                     * cleanup or clear +2C, cancels, guards or metadata. It
                     * also sets 0x9F1C to 127, which the game does not keep. */
                    state->active = state->reaction = 0;
                    fighter->action_visual = fighter->reaction_lock = false;
                    fighter->animation = KI_ANIM_IDLE;
                    fighter->motion_controls = true;
                    *revived = true;
                    return true; /* 03100→03294, bypass combo/morph. */
                }
            }
            remaining -= 2;
        } /* Existing8520/byte9f10 holds old timer but still compares it. */
        vitals->danger_ticks = (uint16_t)remaining; /* SH before signed compare exit. */
        if (remaining <= threshold) {
            commands->stun = commands->finish = 0;
            vitals->danger_ticks = 0; /* 02e80 SW90, also ordinary threshold0. */
            if (threshold) {
                if ((uint8_t)vitals->danger) {
                    runtime->finish_committed = (uint8_t)vitals->danger; /* 031f4. */
                    bool response = true;
                    if (!(uint16_t)vitals->life_q8 && (uint8_t)vitals->second_bar) {
                        if (lock) {
                            response = false; /* 03218→03294, no A5/A4/reaction. */
                        } else {
                            unsigned mode = hooks && hooks->finishing_locks
                                                ? (unsigned)hooks->finishing_locks[2] |
                                                      (unsigned)hooks->finishing_locks[3] << 8
                                                : runtime->announcer.ultra_mode;
                            if (!mode) {
                                runtime->danger_lock = (uint8_t)vitals->danger; /* 03258. */
                            }
                        }
                    }
                    if (response) {
                        commands->invulnerability = 128;
                        fighter->recovery_protection = 224;
                        runtime->downed_priority = 128 + player; /* 03274 */
                        begin_reaction(runtime, hooks, simulation, player, 36);
                    }
                    return true; /* 031f0 skips combo/morph/generic zero-life. */
                }
                static const uint32_t recovery[KI_CHARACTER_COUNT] = {
                    0x88048f10, 0x880601c4, 0x8806c4b4, 0x880427b0, 0x88078e74, 0x88054dcc,
                    0x88059724, 0x88066494, 0x88072000, 0x8804ea9c, 0x8807cbb4};
                state->script = recovery[fighter->character]; /* 02eb0→02eb4. */
            }
        }
    }
    return false;
}

static void consume_reaction_entry(KiCombatRuntime *runtime, KiCombatState *state,
                                   KiFighter *fighter, unsigned player) {
    /* 0x88002d14: deferred reaction entry clears the old attack pool and
     * horizontal action velocity, then consumes its one-tick flag. */
    if (state->flags & 32) {
        for (unsigned i = 0; i < 32; ++i) {
            if (runtime->attacks[i].owner == player) {
                runtime->attacks[i].life = 0;
            }
        }
        runtime->commands[player].attack_class = runtime->commands[player].priority = 0;
        state->flags &= ~32u;
        state->hit_life = 0;
        state->hurt = 0;
        fighter->velocity_x_q8 = 0;
    }
}

/* Reaction exit and script combo end both clear the attacker's DC/DD
 * halfword (02f30, 071f4). Only reaction exit also clears hit_action. */
static void finish_actor_combo(KiCombatRuntime *runtime, unsigned victim) {
    KiActorCommands *attacker = &runtime->commands[1 - victim];
    announce_combo(runtime, 1 - victim);
    if (attacker->hits >= 3) {
        recover_combo_stun(&runtime->vitals[victim]);
    }
    attacker->hits = attacker->state_dc = attacker->stun_cooldown = 0;
}

/* Actor-local lifecycle and command setup must follow original player order. */
static bool prepare_actor(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                          KiSimulation *simulation, const KiInput input[2], unsigned player,
                          uint16_t working_pressed, bool arcade_clock) {
    KiFighter *fighter = &simulation->fighters[player];
    KiCombatState *state = &runtime->players[player];
    KiActorCommands *commands = &runtime->commands[player];
    prepare_body_clip(simulation, player, fighter, commands);
    KiVitalState *vitals = &runtime->vitals[player];
    prepare_low_life_notice(runtime, hooks, simulation, player, fighter, vitals);
    bool raw_actor = hooks && hooks->raw_actors && (hooks->raw_actors->slots & (1u << player));
    if (raw_actor) {
        if (!prepare_raw_counters(runtime, hooks, player, fighter, commands)) {
            return false;
        }
    }
    if (commands->ultra_score_ticks) {
        --commands->ultra_score_ticks;
        runtime->vitals[player].score += 500;
    } /* 02ccc */
    if (!raw_actor && !commands->finish && commands->stun_cooldown) {
        --commands->stun_cooldown; /* 02c70–02c8c. */
    }
    if (!raw_actor && runtime->reaction_ticks[player]) {
        --runtime->reaction_ticks[player]; /* New byte lifetime still precedes lifecycle writers. */
    }
    unsigned reaction_flag = state->flags & 16; /* 02d40 tests raw2C, not native active. */
    if (runtime->cpu_breaker_delay[player]) {
        if (!reaction_flag) {
            runtime->cpu_breaker_delay[player] = 0;
        } else if (runtime->cpu_breaker_delay[player] > 1) {
            --runtime->cpu_breaker_delay[player];
        }
    }
    unsigned previous_reaction = commands->previous_reaction;
    commands->previous_reaction = reaction_flag;
    fighter->zero_life = vitals->life_q8 == 0;
    unsigned mask = (input[player].attacks << 4) | (input[player].up ? 1 : 0) |
                    (input[player].down ? 2 : 0) |
                    (input[player].direction < 0   ? 4
                     : input[player].direction > 0 ? 8
                                                   : 0);
    unsigned edges =
        finishing_input_locked(runtime)
            ? 0
            : ((runtime->input.pressed[player] & 63) << 4) | (runtime->input.pressed[player] >> 6);
    vitals->last_input_mask = mask;
    /* 0x88002cec: accumulated rising edges in the arcade's button layout. */
    runtime->cancels[player].pressed |= (edges >> 4) | ((edges & 15) << 6);
    /* 02D14 precedes the life checks. A new reaction from 0328C must
     * retain bit 5 through the next CPU decision. */
    if (arcade_clock) {
        consume_reaction_entry(runtime, state, fighter, player);
    }
    bool revived = false;
    if (reaction_flag) {
        if (commands->received_metadata) {
            --commands->received_metadata; /* 02d4c..02d60 uses raw2C, before response. */
        }
    } else {
        commands->stun = 0;
        commands->received_metadata = 0;
        vitals->half_damage = 0; /* 02d74 delay slot, including oldtimer0. */
        if (prepare_danger_timer(runtime, hooks, simulation, player, fighter, state, commands,
                                 vitals, working_pressed, &revived)) {
            goto prepared;
        }
    }
    if (previous_reaction && !reaction_flag) {
        finish_actor_combo(runtime, player);
        runtime->commands[1 - player].hit_action = 0;
        if (vitals->life_q8 && (uint16_t)vitals->danger_ticks >= 340 && !commands->finish &&
            publish_reaction_hint(runtime, hooks, simulation, player)) {
            begin_reaction(runtime, hooks, simulation, player, 46);
            goto prepared;
        }
        if (commands->morph_character) {
            restore_morph(runtime, hooks, simulation, player, 74);
            if (hooks && ki_combat_ai_hints_checked(hooks->ai_hints) && state->error) {
                return false;
            }
            revived = true;
        } /* 030ec. */
    }
    if (!vitals->life_q8 && !vitals->defeated && !state->active && !runtime->finishing.type) {
        if (vitals->second_bar && !vitals->danger && !runtime->announcer.ultra_mode &&
            !runtime->finishing.type) {
            enter_danger(runtime, hooks, simulation, player);
            publish_reaction_hint(runtime, hooks, simulation, player);
            begin_reaction(runtime, hooks, simulation, player, 46);
        } else {
            commands->invulnerability = 128;
            fighter->recovery_protection = 224;
            runtime->downed_priority = 128 + player; /* 03274 */
            begin_reaction(runtime, hooks, simulation, player, 36);
        } /* 0325c–0328c. */
    }
    if (state->active && !state->reaction && state->air &&
        (!fighter->airborne || fighter->animation == KI_ANIM_LANDING)) {
        for (unsigned i = 0; i < 32; ++i) {
            if (runtime->attacks[i].owner == player) {
                runtime->attacks[i].life = 0;
            }
        }
        finish_action(runtime, hooks, simulation, fighter, state, player, input[player].down);
    }
prepared:
    if (state->confirm_ticks) {
        --state->confirm_ticks;
    }
    fighter->combat_lock = state->active != 0;
    return revived;
}
