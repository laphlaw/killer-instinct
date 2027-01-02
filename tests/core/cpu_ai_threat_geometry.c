/* Original fighter opcode8 words, shared radius cases for both actor kinds.
 * CLI: original-word corpus. Valid original IDs1..11, flat storedstage0/3 only. */
#include "core/game/game.h"
#include "core/ai/cpu_ai_data.h"
#include "core/combat/combat.c"
#include <stdio.h>

static const uint32_t PC = 0x880479e4u, STOP_PC = 0x88061312u;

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
        g->combat.players[i] = (KiCombatState){.script = PC + 4, .timer_q8 = 65536, .flags = 4};
        g->combat.guards[i] = (KiGuardState){.source = 29,
                                             .kind = 231,
                                             .ticks = 511,
                                             .held_source = 31,
                                             .selection = 13,
                                             .guard_class = 7,
                                             .active = 3,
                                             .block_script = 0x12345678,
                                             .block_group = 19,
                                             .source_air = 181};
    }
    g->combat.players[p] = (KiCombatState){
        .active = 1, .script = pc, .age = 10, .flags = 4, .frame = 17, .group = 28, .hurt = 17};
    ki_cpu_ai_hints_initialize(&g->cpu_ai_state.hints, 50);
}

static void source_vm(KiGame *g, unsigned p) {
    KiInput input = {0};
    advance_fighter_script_entry(&g->combat, NULL, &g->simulation, p, &input, true);
}

static void expected_frame(KiGame *g, unsigned p, uint32_t pc) {
    ++g->combat.players[p].age;
    g->combat.players[p].script = pc + 6;
    g->combat.players[p].frame = script_byte(p, pc + 4);
    g->combat.players[p].timer_q8 = (int)script_byte(p, pc + 5) * 256 - 256;
}

static uint32_t unexpected_random(void *context) {
    (void)context;
    assert(0 && "opcode8 must not draw");
    return 0;
}

static void unexpected_order(void *context, unsigned player, unsigned front) {
    (void)context;
    (void)player;
    (void)front;
    assert(0 && "opcode8/BF0 must not paint");
}

static KiCombatHooks hooks_for(KiGame *g, unsigned slots, KiCombatAiHintHooks *ai,
                               KiCombatRawActorHooks *raw) {
    *ai = (KiCombatAiHintHooks){.shared = &g->cpu_ai_state.hints,
                                .random = unexpected_random,
                                .action = ki_cpu_ai_hint_action_to,
                                .opcode60 = ki_cpu_ai_hint_opcode60,
                                .read_byte = ki_cpu_ai_data_read_byte};
    *raw = (KiCombatRawActorHooks){.slots = slots, .frame_clock = 0xbeef};
    return (KiCombatHooks){.order = unexpected_order,
                           .ai_hints = ai,
                           .raw_actors = raw,
                           .finishing_locks = &g->cpu_ai_state.reserved[8],
                           .match_clock = &g->match_clock};
}

static void corpus(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    unsigned p, c, pc, stage, sx, sz, tx, tz, height, published, air, id, held, kind, ticks,
        count = 0;
    while (fscanf(file, "%x %x %x %x %x %x %x %x %x %x %x %x %x %x %x", &p, &c, &pc, &stage, &sx,
                  &sz, &tx, &tz, &height, &published, &air, &id, &held, &kind, &ticks) == 15) {
        KiGame g, expected;
        initialize(&g, p, c, pc);
        g.simulation.stage = stage;
        g.simulation.fighters[p].x_q8 = raw_motion_word(sx);
        g.simulation.fighters[p].depth_q8 = raw_motion_word(sz - 68608u);
        g.simulation.fighters[1 - p].x_q8 = raw_motion_word(tx);
        g.simulation.fighters[1 - p].depth_q8 = raw_motion_word(tz - 68608u);
        g.simulation.fighters[p].shadow_height_q8 = raw_motion_word(height);
        g.simulation.fighters[p].airborne = !height;
        expected = g;
        assert(!script_byte(p, pc) && script_byte(p, pc + 1) == 8 && script_byte(p, pc + 4));
        if (published) {
            KiGuardState *guard = &expected.combat.guards[1 - p];
            guard->source_air = (uint8_t)air;
            guard->source = id;
            guard->held_source = held;
            guard->kind = kind;
            guard->ticks = ticks;
        }
        KiGame ordinary = g;
        KiGuardState guard = g.combat.guards[1 - p];
        source_vm(&g, p);
        expected_frame(&expected, p, pc);
        same(&g, &expected);
        assert(!g.combat.players[p].error);
        KiInput input = {0};
        advance_fighter_script(&ordinary.combat, NULL, &ordinary.simulation, p, &input);
        same(&ordinary, &expected);
        /* Use the same positions and operands with a type 18 source.
         * The original corpus is for fighters, so adjust the source ID. */
        KiEffect shot = {.owner = p,
                         .x = raw_motion_word(sx),
                         .z = raw_motion_word(sz),
                         .shadow_height = raw_motion_word(height)};
        ordinary.combat.guards[1 - p] = guard;
        projectile_threat(&ordinary.combat, &ordinary.simulation, &shot, 2,
                          script_byte(p, pc + 2), script_byte(p, pc + 3));
        if (published) {
            expected.combat.guards[1 - p].source = 3;
            expected.combat.guards[1 - p].held_source = 3;
        }
        same(&ordinary, &expected);
        ++count;
    }
    assert(feof(file) && !ferror(file) && !fclose(file) && count == 1000);
    puts("THREAT_GEOMETRY_CORPUS 1000native_cases 78immutable_entries all11IDs both_slots flat0_3 "
         "depth_fraction_wrap_signedsum raw98 guard_canaries fullcodec passed");
}

static void legacy_and_morph(unsigned p) {
    KiGame raw, legacy_game, expected;
    initialize(&raw, p, KI_CHARACTER_COMBO, PC);
    raw.simulation.fighters[0].x_q8 = raw.simulation.fighters[1].x_q8 = 0;
    raw.simulation.fighters[1 - p].depth_q8 = 151 * 256;
    legacy_game = raw;
    expected = raw;
    source_vm(&raw, p);
    expected_frame(&expected, p, PC);
    same(&raw, &expected);
    KiInput input = {0};
    advance_fighter_script(&legacy_game.combat, NULL, &legacy_game.simulation, p, &input);
    same(&legacy_game, &expected);
    legacy_game = expected;
    legacy_game.simulation.fighters[1 - p].depth_q8 = 150 * 256;
    legacy_game.combat.players[p].script = PC;
    legacy_game.combat.players[p].timer_q8 = 0;
    advance_fighter_script(&legacy_game.combat, NULL, &legacy_game.simulation, p, &input);
    assert(legacy_game.combat.guards[1 - p].source == p + 1 &&
           legacy_game.combat.guards[1 - p].kind == 6 &&
           legacy_game.combat.guards[1 - p].ticks == 18);
    /* Existing BC admission permits the old Spinal bank after identity changed.
     * Opcode8's source00 is the current valid fighter ID, never type18. */
    initialize(&raw, p, KI_CHARACTER_SPINAL, 0x8804cad0u);
    raw.simulation.fighters[0].x_q8 = raw.simulation.fighters[1].x_q8 = 0;
    assert(script_byte(p, raw.combat.players[p].script + 1) == 8);
    raw.simulation.fighters[p].character = KI_CHARACTER_FULGORE;
    raw.combat.commands[p].morph_character = 3;
    raw.combat.commands[p].morph_palette = raw.combat.commands[p].body_palette;
    raw.combat.commands[p].body_palette |= 128;
    expected = raw;
    uint32_t pc = raw.combat.players[p].script;
    expected.combat.guards[1 - p].source_air = 1;
    expected.combat.guards[1 - p].source = p + 1;
    expected.combat.guards[1 - p].held_source = p + 1;
    expected.combat.guards[1 - p].kind = 6;
    expected.combat.guards[1 - p].ticks = 18;
    source_vm(&raw, p);
    expected_frame(&expected, p, pc);
    same(&raw, &expected);
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&raw, wire, sizeof wire);
    KiGame restored;
    assert(n && ki_game_load(&restored, wire, n));
    same(&raw, &restored);
    puts("THREAT_GEOMETRY_LEGACY depth_reject_boundary_publish "
         "current_valid_morphID_oldSpinal_bank GP_not_character passed");
}

static void unsupported(unsigned p) {
    KiGame g, before, expected, restored;
    initialize(&g, p, KI_CHARACTER_FULGORE, STOP_PC - 4);
    g.simulation.fighters[0].x_q8 = g.simulation.fighters[1].x_q8 = 0;
    g.simulation.stage = 1;
    before = g;
    assert(script_byte(p, STOP_PC - 3) == 18 && script_byte(p, STOP_PC - 2) == 0x8b &&
           script_byte(p, STOP_PC - 1) == 5);
    source_vm(&g, p);
    expected = before;
    ++expected.combat.players[p].age;
    expected.combat.players[p].script = STOP_PC - 4;
    expected.combat.players[p].hurt = 5;
    expected.combat.players[p].error = 0x88006a74u;
    same(&g, &expected);
    KiGame stopped = g;
    source_vm(&g, p);
    same(&g, &stopped);
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&g, wire, sizeof wire);
    assert(n && ki_game_load(&restored, wire, n));
    source_vm(&restored, p);
    same(&restored, &stopped);
    n = ki_game_save(&before, wire, sizeof wire);
    assert(n && ki_game_load(&restored, wire, n));
    restored.simulation.stage = 0;
    source_vm(&restored, p);
    assert(!restored.combat.players[p].error && restored.combat.players[p].hurt == 5 &&
           restored.combat.guards[1 - p].source == p + 1);
    initialize(&g, p, KI_CHARACTER_COMBO, PC);
    g.simulation.stage = 2;
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    KiCombatHooks hooks = hooks_for(&g, 1u << p, &ai, &raw);
    KiInput in[2] = {{0}, {0}};
    KiRawActorPhaseResult result =
        ki_combat_actor_phase_raw_state(&g.combat, &hooks, &g.simulation, p, &in[p], 0xbeef);
    assert(result.source_address == 0x88006a74u && result.vm_error == 0x88006a74u &&
           result.vm_calls == 1);
    g.simulation.stage = 0;
    g.simulation.fighters[p].recovery_protection = 25;
    g.simulation.fighters[p].boundary_hold = 13;
    g.simulation.fighters[p].velocity_y_q8 = -256;
    g.combat.floor_refresh[p] = 7;
    g.combat.jump_gate[p] = 11;
    g.combat.reaction_ticks[p] = 9;
    stopped = g;
    assert(!ki_combat_simulate_state_raw_actors(&g.combat, &hooks, &g.simulation, in));
    assert(raw.results[p].source_address == 0x88006a74u && !raw.results[p].vm_calls);
    assert(!memcmp(&g.simulation.fighters[p], &stopped.simulation.fighters[p], sizeof(KiFighter)) &&
           !memcmp(&g.combat.players[p], &stopped.combat.players[p], sizeof(KiCombatState)));
    assert(g.combat.floor_refresh[p] == 7 && g.combat.jump_gate[p] == 11 &&
           g.combat.reaction_ticks[p] == 9);
    /* Invalid selected native identity is rejected by the public phase before VM.
     * Direct private VM tests never pass an out-of-contract bank index. */
    initialize(&g, p, KI_CHARACTER_COMBO, PC);
    g.simulation.fighters[p].character = KI_CHARACTER_COUNT;
    before = g;
    hooks = hooks_for(&g, 1u << p, &ai, &raw);
    result = ki_combat_actor_phase_raw_state(&g.combat, &hooks, &g.simulation, p, &in[p], 0xbeef);
    assert(result.status == KI_RAW_ACTOR_UNSUPPORTED && !result.source_address && !result.vm_calls);
    same(&g, &before);
    puts("THREAT_GEOMETRY_STOP reached06A74 prior_hurtstore guards_PC_retained codec "
         "retry_before_lifecycle_physics invalid_public_identity passed");
}

static void game_restore_freeze(unsigned p) {
    for (unsigned stage = 0; stage <= 3; stage += 3) {
        for (unsigned far = 0; far < 2; ++far) {
            KiGame g, before, restored;
            initialize(&g, p, KI_CHARACTER_COMBO, PC);
            g.simulation.stage = stage;
            /* Both actors use the source phase: legacy target countdown would be
             * a different, explicitly retained body. Round33 skips source5F here. */
            g.combat.guards[0].active = g.combat.guards[1].active = 0;
            g.simulation.fighters[0].x_q8 = g.simulation.fighters[1].x_q8 = 0;
            g.simulation.fighters[1 - p].depth_q8 = far ? 151 * 256 : 0;
            before = g;
            uint8_t wire[KI_GAME_STATE_CAPACITY], input14[14] = {0};
            size_t n = ki_game_save(&before, wire, sizeof wire);
            KiCombatAiHintHooks ai;
            KiCombatRawActorHooks raw;
            KiCombatHooks hooks = hooks_for(&g, 3, &ai, &raw);
            (void)hooks;
            assert(ki_game_step_raw_actors(&g, NULL, g.simulation.tick, input14, NULL, NULL, NULL,
                                           NULL, NULL, &ai, &raw));
            assert(raw.results[0].status == KI_RAW_ACTOR_COMPLETE &&
                   raw.results[1].status == KI_RAW_ACTOR_COMPLETE);
            KiGuardState expected = before.combat.guards[1 - p];
            if (!far) {
                expected.source_air = 1;
                expected.source = expected.held_source = p + 1;
                expected.kind = 6;
                expected.ticks = 18;
            }
            assert(!memcmp(&g.combat.guards[1 - p], &expected, sizeof expected));
            assert(g.simulation.tick == before.simulation.tick + 1 &&
                   g.hud.tick == before.hud.tick + 1);
            assert(n && ki_game_load(&restored, wire, n));
            KiCombatAiHintHooks rai;
            KiCombatRawActorHooks rraw;
            hooks = hooks_for(&restored, 3, &rai, &rraw);
            assert(ki_game_step_raw_actors(&restored, NULL, restored.simulation.tick, input14, NULL,
                                           NULL, NULL, NULL, NULL, &rai, &rraw));
            same(&g, &restored);
            assert(!memcmp(g.cpu_ai_output, input14, 14));
            assert(ki_game_load(&restored, wire, n));
            restored.combat.freeze_ticks = 3;
            KiGame frozen = restored;
            hooks = hooks_for(&restored, 3, &rai, &rraw);
            assert(!ki_game_step_raw_actors(&restored, NULL, restored.simulation.tick, input14,
                                            NULL, NULL, NULL, NULL, NULL, &rai, &rraw));
            assert(rraw.results[0].source_address == 0x88002a70u && !rraw.results[0].vm_calls);
            assert(!memcmp(restored.combat.guards, frozen.combat.guards,
                           sizeof frozen.combat.guards) &&
                   !memcmp(restored.combat.players, frozen.combat.players,
                           sizeof frozen.combat.players));
            assert(restored.simulation.tick == frozen.simulation.tick &&
                   restored.hud.tick == frozen.hud.tick);
        }
    }
    puts("THREAT_GEOMETRY_GAME both_raw_slots flat0_3 depth_rejection "
         "guards_fullsave_restore_rebind input_history freeze_no_publication passed");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    for (unsigned p = 0; p < 2; ++p) {
        legacy_and_morph(p);
        unsupported(p);
        game_restore_freeze(p);
    }
    puts("PASS sourcequalified fighter_opcode8 no_projected_stage_or_full_guard_AI_acceptance");
    return 0;
}
