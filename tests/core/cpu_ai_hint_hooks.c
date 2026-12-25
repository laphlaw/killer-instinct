/* SOURCE-CONDITIONED actual action/VM producer hooks, not a natural CPU bout.
 * Existing retained hint-static words specify guards/order; opcode60 byte
 * carriers below are forced PCs and do not establish program reachability. */
#include "core/game/game.h"
#include "core/ai/cpu_ai_data.h"
#include "core/combat/combat.c"
#include <stdio.h>

typedef struct {
    KiGame *game;
    unsigned player, draws;
    uint32_t pc, value;
    bool action;
} Draw;

static uint32_t random_observer(void *context) {
    Draw *d = context;
    KiCombatState *s = &d->game->combat.players[d->player];
    assert(s->script == d->pc && s->flags == 0xa5);
    assert(d->game->combat.ai_actors[1 - d->player].hint.category == 49);
    if (d->action) {
        assert(d->game->combat.cancels[d->player].mask == 0x1234);
        assert(d->game->combat.commands[d->player].pending == 23);
        assert(d->game->combat.commands[d->player].attack_class == 0);
        assert(s->hurt == 0);
        assert(!d->game->simulation.fighters[d->player].guard_interrupt);
    }
    ++d->draws;
    return d->value;
}

static void setup(KiGame *g, unsigned p, unsigned character, uint32_t pc) {
    assert(ki_game_reset_players(g, p ? KI_CHARACTER_COMBO : character,
                                 p ? character : KI_CHARACTER_COMBO, 0));
    ki_cpu_ai_hints_initialize(&g->cpu_ai_state.hints, 50);
    g->combat.players[p] = (KiCombatState){.active = 1, .script = pc, .flags = 0xa5};
    g->combat.ai_actors[p].hint = (KiCpuAiHint){17, 19, 21};
    g->combat.ai_actors[1 - p].hint = (KiCpuAiHint){49, 51, 53};
}

static void action(unsigned p, bool enabled, uint8_t mode, uint32_t draw) {
    KiGame g;
    setup(&g, p, KI_CHARACTER_SABREWULF, 0x8806b200u);
    g.combat.cancels[p].mask = 0x1234;
    g.combat.commands[p].pending = 23;
    g.combat.commands[p].attack_class = 99;
    g.combat.players[p].hurt = 99;
    g.simulation.fighters[p].guard_interrupt = true;
    /* Retained natural action20 descriptor: category20h, chanceFF/delay9. */
    assert(action_defs[KI_CHARACTER_SABREWULF][32].hint_category == 0x20);
    Draw d = {&g, p, 0, g.combat.players[p].script, draw, true};
    KiCombatAiHintHooks ai = {.shared = &g.cpu_ai_state.hints,
                              .random = random_observer,
                              .random_context = &d,
                              .result_owner = mode,
                              .action = ki_cpu_ai_hint_action_to,
                              .opcode60 = ki_cpu_ai_hint_opcode60,
                              .read_byte = ki_cpu_ai_data_read_byte};
    KiCombatHooks hooks = {.ai_hints = enabled ? &ai : NULL};
    select_action_ordered(&g.combat, &hooks, &g.simulation, p, 32, 0, ACTION_RAW_COMMAND, 0xbeef);
    assert(!g.combat.players[p].error);
    assert(d.draws == (unsigned)(enabled && !mode));
    KiCpuAiHint h = g.combat.ai_actors[1 - p].hint;
    assert(h.category == (enabled && !mode ? 32 : 49));
    assert(h.delay == (enabled && !mode ? 9 : 51) && h.cooldown == 53);
    assert(g.cpu_ai_state.hints.delay[32] == (enabled && !mode ? 8 : 9));
    assert(g.cpu_ai_state.hints.chance[32] == 255);
    assert(g.combat.commands[p].action_tick == 0xbeef);
    assert(g.combat.ai_actors[p].hint.category == 17);
}

static void vm(unsigned p, uint32_t pc, unsigned category, bool enabled, bool stop) {
    KiGame g, restored;
    setup(&g, p, stop ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO, pc);
    assert(!script_byte(p, pc) && script_byte(p, pc + 1) == 60);
    Draw d = {&g, p, 0, pc, 0, false};
    KiCombatAiHintHooks ai = {.shared = &g.cpu_ai_state.hints,
                              .random = random_observer,
                              .random_context = &d,
                              .result_owner = 199,
                              .action = ki_cpu_ai_hint_action_to,
                              .opcode60 = ki_cpu_ai_hint_opcode60,
                              .read_byte = ki_cpu_ai_data_read_byte};
    KiCombatHooks hooks = {.ai_hints = enabled ? &ai : NULL};
    KiCpuAiHints old = g.cpu_ai_state.hints;
    KiInput input = {0};
    advance_fighter_script(&g.combat, &hooks, &g.simulation, p, &input);
    assert(d.draws == (unsigned)enabled);
    KiCpuAiHint h = g.combat.ai_actors[1 - p].hint;
    if (enabled && !stop) {
        assert(h.category == category && h.delay == 9 && h.cooldown == 53);
        assert(g.cpu_ai_state.hints.delay[category] == 8);
        assert(g.combat.players[p].script == pc + 6 && !g.combat.players[p].error);
        assert(g.combat.players[p].frame == 2);
    } else if (enabled) {
        assert(g.combat.players[p].script == pc && g.combat.players[p].active);
        assert(g.combat.players[p].error == 0x880079f8u);
        assert(h.category == 49 && h.delay == 51 && h.cooldown == 53);
        assert(!memcmp(&old, &g.cpu_ai_state.hints, sizeof old));
        KiGame stopped = g;
        advance_fighter_script(&g.combat, &hooks, &g.simulation, p, &input);
        assert(d.draws == 1 && !memcmp(&stopped, &g, sizeof g));
    } else {
        assert(h.category == 49 && !memcmp(&old, &g.cpu_ai_state.hints, sizeof old));
    }
    assert(g.combat.ai_actors[p].hint.category == 17);
    {
        uint8_t wire[KI_GAME_STATE_CAPACITY], again[KI_GAME_STATE_CAPACITY];
        size_t n = ki_game_save(&g, wire, sizeof wire);
        assert(n == 94912 && ki_game_load(&restored, wire, n));
        assert(ki_game_save(&restored, again, sizeof again) == n && !memcmp(wire, again, n));
        if (stop && enabled) {
            d.game = &restored;
            ai.shared = &restored.cpu_ai_state.hints;
            advance_fighter_script(&restored.combat, &hooks, &restored.simulation, p, &input);
            assert(d.draws == 1 && ki_game_save(&restored, again, sizeof again) == n);
            assert(!memcmp(wire, again, n));
        }
    }
}

int main(void) {
    for (unsigned p = 0; p < 2; ++p) {
        action(p, true, 0, 0x29);
        action(p, true, 1, 0x29);
        action(p, false, 0, 0x29);
        vm(p, 0x88048062u, 22, true, false); /* raw7 remaps to22, next frame2. */
        vm(p, 0x88048d2eu, 38, true, false); /* raw38 bypasses remap. */
        vm(p, 0x88048062u, 22, false, false);
        vm(p, 0x8806c2a7u, 194, true, true); /* Forced immutable carrier >=64. */
    }
    puts("PASS actual hint producers both slots/guards/old-owner draw/VM stop/codec; "
         "SOURCE-CONDITIONED");
    return 0;
}
