/* Conditioned original opcode41 entries; no natural-path/whole-AI claim.
 * CLI: original-word native corpus. Includes the actual combat owner. */
#include "core/game/game.h"
#include "core/ai/cpu_ai_data.h"
#include "core/combat/combat.c"
#include <stdio.h>

static const uint32_t PC = 0x880618a0u, PREFIX = 0x8806189cu;

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n && ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static void initialize(KiGame *g, unsigned p, unsigned character, uint32_t pc) {
    assert(ki_game_reset_players(g, p ? KI_CHARACTER_COMBO : character,
                                 p ? character : KI_CHARACTER_COMBO, 0));
    g->combat.round_ticks = 33;
    g->combat.announcer.music_flags = 15;
    for (unsigned i = 0; i < 2; ++i) {
        KiFighter *f = &g->simulation.fighters[i];
        f->motion_controls = false;
        f->combat_lock = true;
        f->elevation_q8 = f->shadow_height_q8 = 5000;
        f->velocity_y_q8 = f->gravity = 0;
        f->script_rate = 256;
        g->combat.players[i].active = 0;
        g->combat.players[i].timer_q8 = 65536;
    }
    g->combat.players[p] = (KiCombatState){.active = 1,
                                           .script = pc,
                                           .age = 10,
                                           .flags = 4,
                                           .frame = 17,
                                           .group = 28,
                                           .command_gate = 0x91};
    g->simulation.fighters[p].action_mask = 0x1234;
    g->simulation.fighters[p].command_mask = 0x5678;
    g->combat.commands[p].pending = 0xa9;
    g->combat.commands[p].afterimage = 22;
    ki_cpu_ai_hints_initialize(&g->cpu_ai_state.hints, 50);
}

static void source_vm(KiGame *g, unsigned p, const KiCombatHooks *hooks) {
    KiInput input = {0};
    advance_fighter_script_entry(&g->combat, hooks, &g->simulation, p, &input, true);
}

static void expected_success(KiGame *expected, unsigned p, uint32_t pc, unsigned gate, bool masks) {
    ++expected->combat.players[p].age;
    expected->combat.players[p].command_gate = gate;
    if (masks) {
        expected->simulation.fighters[p].action_mask =
            expected->simulation.fighters[p].command_mask = 63;
    }
    expected->combat.players[p].script = pc + 6;
    expected->combat.players[p].frame = script_byte(p, pc + 4);
    expected->combat.players[p].timer_q8 = (int)script_byte(p, pc + 5) * 256 - 256;
}

static uint32_t unexpected_random(void *context) {
    (void)context;
    assert(0 && "41 must not draw");
    return 0;
}

static void unexpected_order(void *context, unsigned player, unsigned front) {
    (void)context;
    (void)player;
    (void)front;
    assert(0 && "41/BF0 must not paint");
}

static KiCombatHooks raw_hooks(KiGame *g, unsigned p, KiCombatAiHintHooks *ai,
                               KiCombatRawActorHooks *raw) {
    *ai = (KiCombatAiHintHooks){.shared = &g->cpu_ai_state.hints,
                                .random = unexpected_random,
                                .action = ki_cpu_ai_hint_action_to,
                                .opcode60 = ki_cpu_ai_hint_opcode60,
                                .read_byte = ki_cpu_ai_data_read_byte};
    *raw = (KiCombatRawActorHooks){.slots = 1u << p, .frame_clock = 0xbeef};
    return (KiCombatHooks){.order = unexpected_order,
                           .ai_hints = ai,
                           .raw_actors = raw,
                           .finishing_locks = &g->cpu_ai_state.reserved[8],
                           .match_clock = &g->match_clock};
}

static void corpus(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    unsigned p, c, pc, arg, bc, lock, gate, masks, count = 0;
    while (fscanf(file, "%u %u %x %u %u %u %u %u", &p, &c, &pc, &arg, &bc, &lock, &gate, &masks) ==
           8) {
        KiGame g, expected;
        initialize(&g, p, c, pc);
        g.combat.commands[p].morph_character = (uint8_t)bc;
        /* Deliberately disagree with canonical9F12. The legacy flag is irrelevant. */
        g.combat.announcer.ultra_mode = lock ? 0 : 1;
        expected = g;
        uint8_t borrowed[4] = {0xde, 0xad, (uint8_t)lock, (uint8_t)(lock >> 8)};
        const uint8_t before[4] = {0xde, 0xad, (uint8_t)lock, (uint8_t)(lock >> 8)};
        KiCombatHooks h = {.finishing_locks = borrowed};
        assert(!script_byte(p, pc) && script_byte(p, pc + 1) == 41 &&
               script_byte(p, pc + 2) == arg && script_byte(p, pc + 4));
        source_vm(&g, p, &h);
        expected_success(&expected, p, pc, gate, masks != 0);
        same(&g, &expected);
        assert(!memcmp(borrowed, before, 4) && g.combat.commands[p].pending == 0xa9 &&
               !g.combat.players[p].error);
        ++count;
    }
    assert(feof(file) && !ferror(file) && !fclose(file) && count == 288);
    puts("PERMISSION41_CORPUS 288native_cases 24actual_immutable_entries source3072cases "
         "both_slots rawhigh_operands BC full9F12 masks_A9_opponent_PC_exact passed");
}

static void bypass_width_legacy(unsigned p) {
    KiGame g, expected, legacy_game, provided;
    KiCombatHooks missing = {0};
    for (unsigned bc = 1; bc <= 255; bc += 254) {
        initialize(&g, p, KI_CHARACTER_FULGORE, PC);
        g.combat.commands[p].morph_character = (uint8_t)bc;
        expected = g;
        source_vm(&g, p, &missing);
        expected_success(&expected, p, PC, 0, false);
        same(&g, &expected);
    }
    for (unsigned lock = 1; lock <= 65535; lock = lock == 1 ? 256 : 65535) {
        initialize(&g, p, KI_CHARACTER_FULGORE, PC);
        g.combat.players[p].active = 0;
        expected = g;
        uint8_t raw[4] = {255, 255, (uint8_t)lock, (uint8_t)(lock >> 8)};
        KiCombatHooks h = {.finishing_locks = raw};
        source_vm(&g, p, &h);
        expected_success(&expected, p, PC, 0, false);
        same(&g, &expected);
        if (lock == 65535) {
            break;
        }
    }
    for (unsigned ultra = 0; ultra < 2; ++ultra) {
        initialize(&legacy_game, p, KI_CHARACTER_FULGORE, PC);
        legacy_game.combat.announcer.ultra_mode = ultra;
        provided = legacy_game;
        uint8_t opposite[4] = {0, 0, 0, (uint8_t)!ultra};
        KiCombatHooks h = {.finishing_locks = opposite};
        KiInput input = {0};
        advance_fighter_script(&legacy_game.combat, NULL, &legacy_game.simulation, p, &input);
        advance_fighter_script(&provided.combat, &h, &provided.simulation, p, &input);
        same(&legacy_game, &provided);
        assert(provided.combat.players[p].command_gate == (ultra ? 0 : 7));
    }
    puts("PERMISSION41_BYPASS BC1_255_NULLborrow no_masks_A9change full9F12_low_high_ffff "
         "inactive_valid_entry legacy_unchanged passed");
}

static void missing_restore(unsigned p) {
    KiGame g, before, expected, restored;
    initialize(&g, p, KI_CHARACTER_FULGORE, PREFIX);
    before = g;
    assert(script_byte(p, PREFIX) == 0 && script_byte(p, PREFIX + 1) == 18 &&
           script_byte(p, PREFIX + 2) == 0xf9);
    KiCombatHooks missing = {0};
    source_vm(&g, p, &missing);
    expected = before;
    ++expected.combat.players[p].age;
    expected.combat.players[p].script = PREFIX;
    expected.combat.players[p].error = 0x88007548u;
    expected.combat.commands[p].afterimage = 0;
    same(&g, &expected);
    KiGame stopped = g;
    source_vm(&g, p, NULL);
    same(&g, &stopped);
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&g, wire, sizeof wire);
    assert(n && ki_game_load(&restored, wire, n));
    source_vm(&restored, p, NULL);
    same(&restored, &stopped);
    n = ki_game_save(&before, wire, sizeof wire);
    assert(n && ki_game_load(&restored, wire, n));
    uint8_t external[4] = {0, 0, 0, 1};
    KiCombatHooks rebound = {.finishing_locks = external};
    source_vm(&restored, p, &rebound);
    expected = before;
    expected.combat.commands[p].afterimage = 0;
    expected_success(&expected, p, PC, 0, false);
    same(&restored, &expected);
    /* External borrow is not serialized. Restore/rebind a different raw value. */
    assert(ki_game_load(&restored, wire, n));
    external[3] = 0;
    source_vm(&restored, p, &rebound);
    expected = before;
    expected.combat.commands[p].afterimage = 0;
    expected_success(&expected, p, PC, 7, true);
    same(&restored, &expected);
    assert(g.combat.players[p].error == 0x88007548u && g.combat.commands[p].pending == 0xa9);
    puts("PERMISSION41_MISSING earliest7548 prior_F9store age_PC_retained no_masks_gate "
         "retry_latched codec external_rebind passed");
}

static void phase_stop(unsigned p) {
    KiGame g;
    initialize(&g, p, KI_CHARACTER_FULGORE, PREFIX);
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    KiCombatHooks h = raw_hooks(&g, p, &ai, &raw);
    h.finishing_locks = NULL;
    KiInput input[2] = {{0}, {0}};
    KiRawActorPhaseResult r =
        ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input[p], 0xbeef);
    assert(r.status == KI_RAW_ACTOR_UNSUPPORTED && r.source_address == 0x88007548u &&
           r.vm_error == 0x88007548u && r.vm_calls == 1);
    KiGame stopped = g;
    r = ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input[p], 0xbeef);
    assert(r.source_address == 0x88007548u && !r.vm_calls);
    same(&g, &stopped);
    initialize(&g, p, KI_CHARACTER_FULGORE, PREFIX);
    h = raw_hooks(&g, p, &ai, &raw);
    h.finishing_locks = NULL;
    g.combat.floor_refresh[p] = 7;
    g.combat.jump_gate[p] = 11;
    g.combat.reaction_ticks[p] = 9;
    g.simulation.fighters[p].boundary_hold = 13;
    g.simulation.fighters[p].recovery_protection = 25;
    g.simulation.fighters[p].velocity_y_q8 = -256;
    assert(!ki_combat_simulate_state_raw_actors(&g.combat, &h, &g.simulation, input));
    assert(raw.results[p].source_address == 0x88007548u && raw.results[p].vm_error == 0x88007548u &&
           raw.results[p].vm_calls == 1);
    stopped = g;
    assert(!ki_combat_simulate_state_raw_actors(&g.combat, &h, &g.simulation, input));
    assert(raw.results[p].source_address == 0x88007548u && !raw.results[p].vm_calls);
    assert(!memcmp(&g.combat.players[p], &stopped.combat.players[p], sizeof(KiCombatState)) &&
           !memcmp(&g.simulation.fighters[p], &stopped.simulation.fighters[p], sizeof(KiFighter)));
    assert(g.combat.floor_refresh[p] == stopped.combat.floor_refresh[p] &&
           g.combat.jump_gate[p] == stopped.combat.jump_gate[p] &&
           g.combat.reaction_ticks[p] == stopped.combat.reaction_ticks[p]);
    assert(g.simulation.tick == stopped.simulation.tick);
    puts("PERMISSION41_PHASE exact7548_not0384C missing_and_retry "
         "before_selected_lifecycle_physics_finalize passed");
}

static void game_restore(unsigned p) {
    for (unsigned high = 0; high < 2; ++high) {
        KiGame g, before, restored;
        initialize(&g, p, KI_CHARACTER_FULGORE, PREFIX);
        g.cpu_ai_state.reserved[11] = (uint8_t)high;
        g.combat.announcer.ultra_mode = !high;
        before = g;
        uint8_t wire[KI_GAME_STATE_CAPACITY], input14[14] = {0};
        size_t n = ki_game_save(&before, wire, sizeof wire);
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks raw;
        KiCombatHooks h = raw_hooks(&g, p, &ai, &raw);
        (void)h;
        assert(ki_game_step_raw_actors(&g, NULL, g.simulation.tick, input14, NULL, NULL, NULL, NULL,
                                       NULL, &ai, &raw));
        assert(raw.results[p].status == KI_RAW_ACTOR_COMPLETE && raw.results[p].vm_calls == 1 &&
               !raw.results[p].vm_error);
        assert(g.combat.players[p].command_gate == (high ? 0 : 7) &&
               g.combat.commands[p].pending == 0xa9 && g.combat.commands[p].afterimage == 0 &&
               !g.combat.players[p].error);
        assert(g.simulation.fighters[p].action_mask == (high ? 0x1234 : 63) &&
               g.simulation.fighters[p].command_mask == (high ? 0x5678 : 63));
        assert(g.simulation.tick == before.simulation.tick + 1 &&
               g.hud.tick == before.hud.tick + 1);
        assert(n && ki_game_load(&restored, wire, n));
        same(&restored, &before);
        KiCombatAiHintHooks rai;
        KiCombatRawActorHooks rraw;
        h = raw_hooks(&restored, p, &rai, &rraw);
        assert(ki_game_step_raw_actors(&restored, NULL, restored.simulation.tick, input14, NULL,
                                       NULL, NULL, NULL, NULL, &rai, &rraw));
        same(&g, &restored);
        assert(!memcmp(g.cpu_ai_output, input14, 14));
    }
    puts("PERMISSION41_GAME actual_canonical9F12_high_only_vs_legacyflag both_slots "
         "checkpoint_rebind fullcodec history_verbatim passed");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    for (unsigned p = 0; p < 2; ++p) {
        bypass_width_legacy(p);
        missing_restore(p);
        phase_stop(p);
        game_restore(p);
    }
    puts("PASS opcode41 source_conditioned canonicalBC_full9F12 "
         "no_schema_or_original_AI_activation");
    return 0;
}
