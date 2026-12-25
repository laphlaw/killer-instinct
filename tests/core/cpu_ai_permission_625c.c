/* Source-conditioned opcode57/625C reads. CLI: original-word corpus.
 * No persistent625C owner, natural caller or original-AI acceptance. */
#include "core/game/game.h"
#include "core/ai/cpu_ai_data.h"
#include "core/combat/combat.c"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    KiGame *game;
    unsigned player, calls, external, expected_age;
    uint32_t pc;
    uint8_t value;
    bool fail, prior_store;
} Reader;

static bool read_control(void *context, uint8_t *value) {
    Reader *r = context;
    KiGame *g = r->game;
    unsigned p = r->player;
    assert(g->combat.players[p].script == r->pc && g->combat.players[p].age == r->expected_age);
    assert(g->simulation.fighters[1 - p].action_mask == 0x1234 &&
           g->simulation.fighters[1 - p].command_mask == 0x5678 &&
           g->combat.players[1 - p].command_gate == 0x91);
    if (r->prior_store) {
        assert(g->combat.commands[p].state_dc == 1);
    }
    ++r->calls;
    ++r->external;
    *value = r->fail ? 0xff : r->value;
    return !r->fail;
}

static uint32_t unexpected_random(void *context) {
    (void)context;
    assert(0 && "57 must not draw");
    return 0;
}

static void unexpected_order(void *context, unsigned player, unsigned front) {
    (void)context;
    (void)player;
    (void)front;
    assert(0 && "57/BF0 must not paint");
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n && ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static size_t save(const KiGame *g, uint8_t *wire) {
    size_t n = ki_game_save(g, wire, KI_GAME_STATE_CAPACITY);
    assert(n);
    return n;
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
    g->combat.players[p] =
        (KiCombatState){.active = 1, .script = pc, .age = 10, .flags = 4, .frame = 17, .group = 28};
    g->simulation.fighters[1 - p].action_mask = 0x1234;
    g->simulation.fighters[1 - p].command_mask = 0x5678;
    g->combat.players[1 - p].command_gate = 0x91;
    g->combat.commands[p].state_dc = 22;
    ki_cpu_ai_hints_initialize(&g->cpu_ai_state.hints, 50);
}

static void source_vm(KiGame *g, unsigned p, const KiCombatHooks *h) {
    KiInput input = {0};
    advance_fighter_script_entry(&g->combat, h, &g->simulation, p, &input, true);
}

static KiCombatHooks raw_hooks(KiGame *g, unsigned p, Reader *reader, KiCombatAiHintHooks *ai,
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
                           .match_clock = &g->match_clock,
                           .read_625c = reader ? read_control : NULL,
                           .read_625c_context = reader};
}

static void expected_success(KiGame *expected, unsigned p, uint32_t pc, unsigned gate,
                             unsigned mask) {
    ++expected->combat.players[p].age;
    expected->simulation.fighters[1 - p].action_mask = mask;
    expected->simulation.fighters[1 - p].command_mask = mask;
    expected->combat.players[1 - p].command_gate = gate;
    expected->combat.players[p].script = pc + 6;
    expected->combat.players[p].frame = script_byte(p, pc + 4);
    expected->combat.players[p].timer_q8 = (int)script_byte(p, pc + 5) * 256 - 256;
}

static void corpus(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    unsigned p, c, pc, mode, arg, gate, mask, count = 0;
    while (fscanf(file, "%u %u %x %u %u %u %u", &p, &c, &pc, &mode, &arg, &gate, &mask) == 7) {
        KiGame g, expected;
        initialize(&g, p, c, pc);
        expected = g;
        assert(!script_byte(p, pc) && script_byte(p, pc + 1) == 57 &&
               script_byte(p, pc + 2) == arg && script_byte(p, pc + 4));
        Reader r = {.game = &g, .player = p, .pc = pc, .value = (uint8_t)mode, .expected_age = 11};
        unsigned unrelated = 0xabcdef;
        KiCombatHooks h = {
            .context = &unrelated, .read_625c = read_control, .read_625c_context = &r};
        source_vm(&g, p, &h);
        expected_success(&expected, p, pc, gate, mask);
        same(&g, &expected);
        assert(r.calls == (arg ? 1u : 0u) && r.external == r.calls && !g.combat.players[p].error &&
               unrelated == 0xabcdef);
        ++count;
    }
    assert(feof(file) && !ferror(file) && !fclose(file) && count == 2560);
    puts("PERMISSION625C_CORPUS 2560original_word_cases both_slots rawbyte0_to255 "
         "exact_masks_gate_PC_age no_RNG passed");
}

static void zero_and_legacy(unsigned p) {
    const uint32_t zero = 0x88049314u, nonzero = 0x88049b78u;
    KiGame g, expected, legacy_game, with_reader;
    initialize(&g, p, KI_CHARACTER_COMBO, zero);
    expected = g;
    source_vm(&g, p, NULL);
    expected_success(&expected, p, zero, 0, 0);
    same(&g, &expected);
    initialize(&g, p, KI_CHARACTER_COMBO, zero);
    expected = g;
    Reader r = {
        .game = &g, .player = p, .pc = zero, .value = 255, .fail = true, .expected_age = 11};
    KiCombatHooks h = {.read_625c = read_control, .read_625c_context = &r};
    source_vm(&g, p, &h);
    expected_success(&expected, p, zero, 0, 0);
    same(&g, &expected);
    assert(!r.calls);
    initialize(&legacy_game, p, KI_CHARACTER_COMBO, nonzero);
    with_reader = legacy_game;
    r = (Reader){.game = &with_reader,
                 .player = p,
                 .pc = nonzero,
                 .value = 1,
                 .fail = true,
                 .expected_age = 11};
    h = (KiCombatHooks){.read_625c = read_control, .read_625c_context = &r};
    KiInput input = {0};
    advance_fighter_script(&legacy_game.combat, NULL, &legacy_game.simulation, p, &input);
    advance_fighter_script(&with_reader.combat, &h, &with_reader.simulation, p, &input);
    same(&legacy_game, &with_reader);
    assert(!r.calls && with_reader.combat.players[1 - p].command_gate == 72);
    /* Raw source entry retains inactive bookkeeping rather than inventing admission. */
    initialize(&g, p, KI_CHARACTER_COMBO, zero);
    g.combat.players[p].active = 0;
    expected = g;
    source_vm(&g, p, NULL);
    expected_success(&expected, p, zero, 0, 0);
    same(&g, &expected);
    puts("PERMISSION625C_ZERO_LEGACY no_reader_for_zero provided_reader_ignored_by_legacy "
         "inactive_source_entry passed");
}

static void missing_and_restore(unsigned p) {
    const uint32_t prefix = 0x88049b74u, pc = prefix + 4;
    KiGame g, before, expected, restored, fresh;
    initialize(&g, p, KI_CHARACTER_COMBO, prefix);
    before = g;
    assert(!script_byte(p, prefix) && script_byte(p, prefix + 1) == 18 &&
           script_byte(p, prefix + 2) == 0xdc && script_byte(p, prefix + 3) == 1);
    Reader r = {.game = &g,
                .player = p,
                .pc = prefix,
                .value = 1,
                .fail = true,
                .prior_store = true,
                .expected_age = 11};
    KiCombatHooks h = {.read_625c = read_control, .read_625c_context = &r};
    source_vm(&g, p, &h);
    expected = before;
    ++expected.combat.players[p].age;
    expected.combat.players[p].script = prefix;
    expected.combat.commands[p].state_dc = 1;
    expected.combat.players[p].error = 0x880075a8u;
    same(&g, &expected);
    assert(r.calls == 1 && r.external == 1);
    KiGame stopped = g;
    source_vm(&g, p, &h);
    same(&g, &stopped);
    assert(r.calls == 1 && r.external == 1);
    /* Latch also works without ai_hints, callbacks or any hooks on retry. */
    source_vm(&g, p, NULL);
    same(&g, &stopped);
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    size_t n = save(&g, wire);
    assert(ki_game_load(&restored, wire, n));
    same(&g, &restored);
    Reader rr = r;
    rr.game = &restored;
    KiCombatHooks rh = {.read_625c = read_control, .read_625c_context = &rr};
    source_vm(&restored, p, &rh);
    same(&restored, &stopped);
    assert(rr.calls == 1 && rr.external == 1);
    /* Retry requires the pre-call checkpoint and caller-owned callback state. */
    n = save(&before, wire);
    assert(ki_game_load(&restored, wire, n));
    fresh = before;
    rr = (Reader){.game = &restored,
                  .player = p,
                  .pc = prefix,
                  .value = 1,
                  .prior_store = true,
                  .expected_age = 11};
    Reader fr = rr;
    fr.game = &fresh;
    rh = (KiCombatHooks){.read_625c = read_control, .read_625c_context = &rr};
    KiCombatHooks fh = {.read_625c = read_control, .read_625c_context = &fr};
    source_vm(&restored, p, &rh);
    source_vm(&fresh, p, &fh);
    same(&restored, &fresh);
    assert(rr.calls == 1 && rr.external == 1 && fr.calls == 1 && fr.external == 1 &&
           restored.combat.players[1 - p].command_gate == 78);
    initialize(&g, p, KI_CHARACTER_COMBO, pc);
    before = g;
    source_vm(&g, p, NULL);
    ++before.combat.players[p].age;
    before.combat.players[p].error = 0x880075a8u;
    same(&g, &before);
    puts("PERMISSION625C_STOP false_poison_ignored earlier_DC_store_retained no_masks_PCadvance "
         "retry_latched codec_external_restore passed");
}

static void raw_phase(unsigned p) {
    const uint32_t pc = 0x88049b78u;
    KiGame g;
    initialize(&g, p, KI_CHARACTER_COMBO, pc);
    Reader r = {.game = &g, .player = p, .pc = pc, .value = 128, .expected_age = 11};
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    KiCombatHooks h = raw_hooks(&g, p, &r, &ai, &raw);
    KiInput input = {0};
    KiRawActorPhaseResult result =
        ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input, 0xbeef);
    assert(result.status == KI_RAW_ACTOR_COMPLETE && result.vm_calls == 1 && !result.vm_error &&
           r.calls == 1);
    assert(g.combat.players[1 - p].command_gate == 78);
    initialize(&g, p, KI_CHARACTER_COMBO, pc);
    h = raw_hooks(&g, p, NULL, &ai, &raw);
    result = ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input, 0xbeef);
    assert(result.status == KI_RAW_ACTOR_UNSUPPORTED && result.source_address == 0x880075a8u &&
           result.vm_error == 0x880075a8u && result.vm_calls == 1);
    KiGame stopped = g;
    result = ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input, 0xbeef);
    assert(result.status == KI_RAW_ACTOR_UNSUPPORTED && result.source_address == 0x880075a8u &&
           result.vm_error == 0x880075a8u && !result.vm_calls);
    same(&g, &stopped);
    /* Existing unrelated VM diagnostics retain their prior call-site behavior. */
    g.combat.players[p].error = 0x1234;
    result = ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input, 0xbeef);
    assert(result.source_address == 0x88006670u && result.vm_error == 0x1234);
    puts("PERMISSION625C_PHASE borrowed_rawbyte_success missing_and_latched075A8 not_RNG_or0384C "
         "unrelated_error_unchanged passed");
}

static void whole_game_stop(unsigned p) {
    const uint32_t prefix = 0x88049b74u;
    KiGame g, before;
    initialize(&g, p, KI_CHARACTER_COMBO, prefix);
    before = g;
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    KiCombatHooks h = raw_hooks(&g, p, NULL, &ai, &raw);
    (void)h;
    uint8_t input14[14] = {0};
    assert(!ki_game_step_raw_actors(&g, NULL, g.simulation.tick, input14, NULL, NULL, NULL, NULL,
                                    NULL, &ai, &raw));
    assert(raw.results[p].status == KI_RAW_ACTOR_UNSUPPORTED &&
           raw.results[p].source_address == 0x880075a8u && raw.results[p].vm_error == 0x880075a8u &&
           raw.results[p].vm_calls == 1);
    assert(g.combat.commands[p].state_dc == 1 && g.combat.players[p].script == prefix &&
           g.combat.players[p].error == 0x880075a8u);
    assert(g.simulation.fighters[1 - p].action_mask == 0x1234 &&
           g.simulation.fighters[1 - p].command_mask == 0x5678 &&
           g.combat.players[1 - p].command_gate == 0x91);
    assert(g.simulation.tick == before.simulation.tick &&
           !memcmp(&g.hud, &before.hud, sizeof g.hud));
    assert(g.match_clock == before.match_clock && g.clock_counter == before.clock_counter &&
           g.clock_half == before.clock_half);
    if (!p) {
        assert(!memcmp(&g.combat.players[1], &before.combat.players[1], sizeof(KiCombatState)));
    }
    KiGame stopped = g;
    unsigned age = g.combat.players[p].age;
    assert(!ki_game_step_raw_actors(&g, NULL, g.simulation.tick, input14, NULL, NULL, NULL, NULL,
                                    NULL, &ai, &raw));
    assert(raw.results[p].source_address == 0x880075a8u && raw.results[p].vm_error == 0x880075a8u &&
           !raw.results[p].vm_calls);
    assert(g.combat.players[p].age == age &&
           !memcmp(&g.combat.players[p], &stopped.combat.players[p], sizeof(KiCombatState)));
    assert(!memcmp(&g.simulation.fighters[p], &stopped.simulation.fighters[p], sizeof(KiFighter)));
    assert(g.simulation.tick == stopped.simulation.tick &&
           !memcmp(&g.hud, &stopped.hud, sizeof g.hud));
    /* Public game wrapper may already publish next history before admission;
     * whole partial ticks must restore their pre-tick checkpoint before retry. */
    assert(g.combat.input.cursor == ((stopped.combat.input.cursor + 1) & 255));
    puts("PERMISSION625C_GAME partial_stop no_later_actor_finalize_HUD_clock "
         "retry_no_selected_lifecycle_physics history_contract_explicit passed");
}

static void whole_game_success(unsigned p) {
    const uint32_t prefix = 0x88049b74u;
    KiGame g, before, restored;
    initialize(&g, p, KI_CHARACTER_COMBO, prefix);
    before = g;
    uint8_t wire[KI_GAME_STATE_CAPACITY], input14[14] = {0};
    size_t n = save(&before, wire);
    Reader reader = {.game = &g,
                     .player = p,
                     .pc = prefix,
                     .value = 255,
                     .prior_store = true,
                     .expected_age = 11};
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    KiCombatHooks h = raw_hooks(&g, p, &reader, &ai, &raw);
    (void)h;
    raw.read_625c = read_control;
    raw.read_625c_context = &reader;
    assert(ki_game_step_raw_actors(&g, NULL, g.simulation.tick, input14, NULL, NULL, NULL, NULL,
                                   NULL, &ai, &raw));
    assert(raw.results[p].status == KI_RAW_ACTOR_COMPLETE && raw.results[p].vm_calls == 1 &&
           !raw.results[p].vm_error);
    assert(reader.calls == 1 && reader.external == 1 && g.combat.commands[p].state_dc == 1 &&
           g.combat.players[1 - p].command_gate == 78 && !g.combat.players[p].error);
    assert(g.simulation.tick == before.simulation.tick + 1 && g.hud.tick == before.hud.tick + 1);
    assert(ki_game_load(&restored, wire, n));
    same(&restored, &before);
    Reader rebound = {.game = &restored,
                      .player = p,
                      .pc = prefix,
                      .value = 255,
                      .prior_store = true,
                      .expected_age = 11};
    KiCombatAiHintHooks rai;
    KiCombatRawActorHooks rraw;
    h = raw_hooks(&restored, p, &rebound, &rai, &rraw);
    rraw.read_625c = read_control;
    rraw.read_625c_context = &rebound;
    assert(ki_game_step_raw_actors(&restored, NULL, restored.simulation.tick, input14, NULL, NULL,
                                   NULL, NULL, NULL, &rai, &rraw));
    same(&g, &restored);
    assert(rebound.calls == 1 && rebound.external == 1);
    /* A codec contains neither transient pointers nor reader-owned state. */
    n = save(&g, wire);
    assert(ki_game_load(&restored, wire, n));
    same(&g, &restored);
    puts("PERMISSION625C_GAME_SUCCESS supplied255_fixed4E actual_adapter both_slots "
         "checkpoint_rebind external_state codec passed");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    for (unsigned p = 0; p < 2; ++p) {
        zero_and_legacy(p);
        missing_and_restore(p);
        raw_phase(p);
        whole_game_stop(p);
        whole_game_success(p);
    }
    puts("PASS source_conditioned opcode57 borrowed625C no_owner_or_schema "
         "no_original_AI_activation");
    return 0;
}
