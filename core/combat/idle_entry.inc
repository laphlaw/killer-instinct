/* The cleanup on returning to idle (0x880066f8) followed by idle pose
 * selection, which uses ki_animation_idle_select_checked. No script runs.
 * Private implementation included by ../combat.c. */
static KiCombatIdleResult idle_entry_stop(KiCombatState *state, KiCombatIdleStatus status,
                                          uint32_t source) {
    state->error = source;
    return (KiCombatIdleResult){.status = status,
                                .source_address = source,
                                .selection = {.status = KI_ANIMATION_IDLE_BAD_CONTEXT}};
}

KiCombatIdleResult ki_combat_idle_enter_raw_state(KiCombatRuntime *runtime,
                                                  KiSimulation *simulation, unsigned player,
                                                  const KiCombatIdleContext *context) {
    if (!runtime || !simulation || player >= 2 || !context) {
        return (KiCombatIdleResult){.status = KI_COMBAT_IDLE_BAD_CONTEXT,
                                    .selection = {.status = KI_ANIMATION_IDLE_BAD_CONTEXT}};
    }
    KiCombatState *state = &runtime->players[player];
    if (state->error) {
        return (KiCombatIdleResult){.status = KI_COMBAT_IDLE_STOPPED,
                                    .source_address = state->error,
                                    .selection = {.status = KI_ANIMATION_IDLE_BAD_CONTEXT}};
    }
    KiFighter *fighter = &simulation->fighters[player];
    /* The SB to +3C keeps the high byte that the LH at 8430 later reads, so
     * the field must hold a signed 16-bit value. */
    if (fighter->gravity < INT16_MIN || fighter->gravity > INT16_MAX) {
        return idle_entry_stop(state, KI_COMBAT_IDLE_UNSUPPORTED_OWNER, 0x880066fcu);
    }
    uint32_t gravity = ((uint16_t)fighter->gravity & 0xff00u) | 0x60u;
    fighter->gravity = gravity < 0x8000u ? (int32_t)gravity : (int32_t)gravity - 65536;
    fighter->action_mask = 255;  /* 06704 SH. */
    fighter->command_mask = 255; /* 06708 SH. */
    if (!context->base_rate_4c_available) {
        return idle_entry_stop(state, KI_COMBAT_IDLE_MISSING_BASE_RATE, 0x8800670cu);
    }
    uint32_t rate = runtime->base_rate[player]; /* 0670C, before callbacks. */
    runtime->guards[player].selection = 0;      /* 06710 SW88. */
    runtime->guards[player].guard_class = 0;
    runtime->commands[player].attack_class = 0;
    state->hurt = 0;
    state->flags = 0;                  /* 06714 SB2C; previous_reaction2D is separate. */
    fighter->reaction_landing = false; /* 06718 SH2E. */
    fighter->guard_interrupt = false;
    state->command_gate = 0; /* 0671C SHA8. */
    runtime->commands[player].pending = 0;
    runtime->commands[player].priority = 0; /* 06720 SB to +AA; +AB untouched. */
    runtime->cancels[player].mask = 0;      /* 06724 SW to +60; +64 untouched. */
    runtime->cancels[player].pressed = 0;
    state->glow = 0;                          /* 06728 SB to +94; +95/96/97 untouched. */
    runtime->commands[player].attack = 0;     /* 0672C. */
    runtime->commands[player].defense = 0;    /* 06730. */
    state->hurt = 0;                          /* 06734 repeats8B. */
    runtime->guards[player].block_script = 0; /* 06738 SW to +B0; group +16 untouched. */
    runtime->commands[player].combo = 0;      /* 0673C SH to +B8; +BA/BB untouched. */
    runtime->commands[player].links = 0;
    if (fighter->velocity_x_q8 < INT16_MIN || fighter->velocity_x_q8 > INT16_MAX) {
        return idle_entry_stop(state, KI_COMBAT_IDLE_UNSUPPORTED_OWNER, 0x88006740u);
    }
    fighter->velocity_x_q8 = 0;            /* 06740 SH28. */
    fighter->motion_rate = (uint16_t)rate; /* 06748 call delay BEFORE RNG. */
    fighter->script_rate = (uint16_t)(rate >> 16);
    KiAnimationIdleSelection selected = ki_animation_idle_select_checked(
        player, context->random, context->random_context, context->read, context->read_context);
    if (selected.status != KI_ANIMATION_IDLE_SELECTED) {
        KiCombatIdleResult result =
            idle_entry_stop(state,
                            selected.status == KI_ANIMATION_IDLE_UNSUPPORTED_RANDOM
                                ? KI_COMBAT_IDLE_UNSUPPORTED_RANDOM
                                : KI_COMBAT_IDLE_UNSUPPORTED_DATA,
                            selected.source_address);
        result.selection = selected;
        return result;
    }
    runtime->base_group[player] = 0; /* 0677C SB. */
    state->group = 0;                /* 06784 SW jump delay. Actor20 stays old until067D0. */
    return (KiCombatIdleResult){.status = KI_COMBAT_IDLE_SELECTED, .selection = selected};
}
