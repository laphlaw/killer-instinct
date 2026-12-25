/* Global combat state and callbacks for older test tools that replay
 * recorded states or recorded RNG values.
 * Private implementation included by ../combat.c; do not compile separately. */

/* Wraps the per-match functions for those tools. The game itself never uses
 * these globals. */
KiCombatState ki_combat[2];
KiVitalState ki_vitals[2];
KiHitEvent ki_hit_event;
static KiCombatRuntime legacy;
static void (*legacy_hit)(const KiSimulation *, unsigned, unsigned, const uint8_t *, bool);
static void (*legacy_motion)(KiSimulation *);
static void (*legacy_order)(unsigned, unsigned);

void ki_combat_set_hit_callback(void (*callback)(const KiSimulation *, unsigned, unsigned,
                                                 const uint8_t *, bool)) {
    legacy_hit = callback;
}

void ki_combat_set_motion_callback(void (*callback)(KiSimulation *)) {
    legacy_motion = callback;
}

void ki_combat_set_order_callback(void (*callback)(unsigned, unsigned)) {
    legacy_order = callback;
}

static void legacy_publish(void) {
    memcpy(ki_combat, legacy.players, sizeof(ki_combat));
    memcpy(ki_vitals, legacy.vitals, sizeof(ki_vitals));
    ki_hit_event = legacy.hit_event;
}

static void legacy_collect(void) {
    memcpy(legacy.players, ki_combat, sizeof(ki_combat));
    memcpy(legacy.vitals, ki_vitals, sizeof(ki_vitals));
    legacy.hit_event = ki_hit_event;
}

static void legacy_on_hit(void *context, const KiSimulation *simulation, unsigned attacker,
                          unsigned victim, const uint8_t *response, bool blocked,
                          const KiFighter *physical) {
    (void)physical;
    (void)context;
    legacy_publish();
    if (legacy_hit) {
        legacy_hit(simulation, attacker, victim, response, blocked);
    }
    legacy_collect();
}

static void legacy_on_motion(void *context, KiSimulation *simulation) {
    (void)context;
    legacy_publish();
    if (legacy_motion) {
        legacy_motion(simulation);
    }
    legacy_collect();
}

static void legacy_on_order(void *context, unsigned actor, unsigned player) {
    (void)context;
    if (legacy_order) {
        legacy_order(actor, player);
    }
}

static const KiCombatHooks legacy_hooks = {
    .hit = legacy_on_hit, .motion = legacy_on_motion, .order = legacy_on_order};

void ki_combat_reset(void) {
    ki_combat_reset_state(&legacy);
    legacy_publish();
}

void ki_combat_prepare(KiSimulation *simulation, const KiInput input[2]) {
    legacy_collect();
    ki_combat_prepare_state(&legacy, &legacy_hooks, simulation, input);
    legacy_publish();
}

void ki_combat_advance_captured(KiSimulation *simulation, const KiInput input[2]) {
    legacy_collect();
    const KiInput empty[2] = {{0}};
    if (legacy.finish_committed) {
        input = empty;
    }
    KiInput working[2] = {input[0], input[1]};
    KiCombatActorContext actor_context = {
        .runtime = &legacy, .hooks = &legacy_hooks, .input = working};
    if (!simulation->freeze_actors) {
        for (unsigned player = 0; player < 2; ++player) {
            actor_before(&actor_context, simulation, player);
            actor_after(&actor_context, simulation, player);
        }
    }
    legacy_publish();
}

void ki_combat_simulate(KiSimulation *simulation, const KiInput input[2]) {
    legacy_collect();
    ki_combat_simulate_state(&legacy, &legacy_hooks, simulation, input);
    legacy_publish();
}

void ki_combat_tick(KiSimulation *simulation, const KiInput input[2]) {
    legacy_collect();
    ki_combat_tick_state(&legacy, &legacy_hooks, simulation, input);
    /* These tools have no KiGame, so there is no HUD step. */
    ki_combat_round_tick_state(&legacy);
    legacy_publish();
}

unsigned ki_combat_debug_polygons(const KiSimulation *simulation, KiDebugPolygon *out,
                                  unsigned cap) {
    legacy_collect();
    return ki_combat_debug_state(&legacy, simulation, out, cap);
}
