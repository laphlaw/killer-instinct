/* Actual fighter73/74 producers; source-boundary contexts are conditioned.
 * This does not accept complete finishing handlers, expiry or AI scheduling. */
#include "core/game/game.h"
#include "core/stages.h"
#include "core/combat/combat.c"
#include <stdio.h>

static void setup(KiGame *g, unsigned player, uint32_t pc) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_COMBO, 0));
    for (unsigned i = 0; i < sizeof g->cpu_ai_state.reserved; ++i) {
        g->cpu_ai_state.reserved[i] = (uint8_t)(160u + i);
    }
    g->combat.players[player].active = 1;
    g->combat.players[player].script = pc;
    g->combat.players[player].timer_q8 = 0;
    g->combat.commands[player].ultra_score_ticks = 111;
    g->combat.danger_lock = 43;
    g->cpu_ai_output[12] = 237;
}

static uint16_t half(const uint8_t *p) {
    return (uint16_t)((uint32_t)p[0] | (uint32_t)p[1] << 8);
}

static void other_bytes(const KiGame *g, const uint8_t old[16], bool ultra) {
    for (unsigned i = 0; i < 16; ++i) {
        if (ultra ? (i != 10 && i != 11) : i != 8) {
            assert(g->cpu_ai_state.reserved[i] == old[i]);
        }
    }
    assert(g->combat.danger_lock == 43 && g->cpu_ai_output[12] == 237);
    assert(!(g->combat.players[0].error | g->combat.players[1].error | g->effects.errors));
}

typedef struct {
    KiGame *game;
    uint8_t expected;
    unsigned calls;
} Observer;

static void sound(void *context, const KiSoundEvent *event) {
    Observer *o = context;
    assert(event->value == (o->expected == 5 ? 5520u : 1400u));
    assert(o->game->cpu_ai_state.reserved[8] == o->expected);
    assert(o->game->combat.finishing.type == o->expected);
    if (o->expected == 5) {
        assert(o->game->cpu_ai_state.selector.bytes[0] == 0xa5);
        assert(o->game->combat.commands[event->side].ultra_score_ticks == 111);
    }
    ++o->calls;
}

static void finisher(unsigned player, bool five) {
    KiGame g, decoded;
    uint32_t pc = five ? 0x8804a996u : 0x8804a8cau;
    setup(&g, player, pc);
    uint8_t old[16];
    memcpy(old, g.cpu_ai_state.reserved, sizeof old);
    assert(script_byte(player, pc) == 0 && script_byte(player, pc + 1) == 73);
    memset(g.cpu_ai_state.selector.bytes, 0xa5, sizeof g.cpu_ai_state.selector.bytes);
    Observer o = {&g, five ? 5 : 1, 0};
    KiCombatHooks hooks = {.finishing_locks = &g.cpu_ai_state.reserved[8],
                           .finishing_victim = g.cpu_ai_state.selector.bytes,
                           .sound = sound,
                           .sound_context = &o};
    KiInput input = {0};
    advance_fighter_script(&g.combat, &hooks, &g.simulation, player, &input);
    assert(o.calls == 1 && g.cpu_ai_state.reserved[8] == o.expected);
    other_bytes(&g, old, false);
    uint8_t wire[KI_GAME_STATE_CAPACITY], again[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(&g, wire, sizeof wire) == 94912);
    assert(ki_game_load(&decoded, wire, 94912));
    assert(ki_game_save(&decoded, again, sizeof again) == 94912 && !memcmp(wire, again, 94912));
    assert(decoded.cpu_ai_state.reserved[8] == o.expected);
    assert(decoded.cpu_ai_state.selector.bytes[0] == (player ^ 17));
    for (unsigned i = 1; i < sizeof decoded.cpu_ai_state.selector.bytes; ++i) {
        assert(decoded.cpu_ai_state.selector.bytes[i] == 0xa5);
    }
}

static void ultra(unsigned player, unsigned raw, unsigned projection, bool borrow) {
    KiGame g;
    /* Real second74 ends at a frame boundary, without a further lock producer. */
    setup(&g, player, 0x8804ad34u);
    uint8_t *p = &g.cpu_ai_state.reserved[8];
    p[2] = (uint8_t)raw;
    p[3] = (uint8_t)(raw >> 8);
    uint8_t old[16];
    memcpy(old, g.cpu_ai_state.reserved, sizeof old);
    g.combat.announcer.ultra_mode = (uint16_t)projection;
    KiCombatHooks hooks = {.finishing_locks = borrow ? p : NULL};
    KiInput input = {0};
    advance_fighter_script(&g.combat, &hooks, &g.simulation, player, &input);
    unsigned before = borrow ? raw : projection;
    uint16_t expected = (uint16_t)(before == 1 ? 2 : 1);
    assert(g.combat.announcer.ultra_mode == expected);
    assert(g.combat.finishing.hold == (before == 1 ? 0 : 255));
    assert(g.combat.finishing.display == (before == 1 ? 0 : 3));
    assert(g.combat.commands[player].ultra_score_ticks == (before == 1 ? 111u : 200u));
    assert(half(p + 2) == (borrow ? expected : raw));
    other_bytes(&g, old, true);
}

typedef struct {
    unsigned opcode, value, reads;
    bool missing;
} Operand;

static bool finisher_byte(void *context, uint32_t address, uint8_t *value) {
    Operand *op = context;
    unsigned i = address - 0x880a1000u;
    unsigned order[] = {0, 1, 2, 4, 5};
    assert(op->reads < 5 && i == order[op->reads++]);
    if (i == 2 && op->missing) {
        return false;
    }
    *value = (uint8_t[]){0, op->opcode, op->value, 0, 3, 2}[i];
    return true;
}

static void checked_finisher(unsigned player, unsigned opcode, unsigned value, bool missing,
                             bool claimed, bool special) {
    KiGame game;
    setup(&game, player, 0x880a1000u);
    KiCombatRuntime *runtime = &game.combat;
    KiFinishingState *finish = &runtime->finishing;
    uint8_t *locks = game.cpu_ai_state.reserved + 8;
    locks[0] = special ? 5 : 1;
    finish->type = opcode == 75 ? (special ? 1 : 5) : locks[0];
    unsigned old_type = finish->type;
    game.simulation.stage = KI1_STAGE_CASTLE_ROOFTOP;
    finish->delay = 17;
    finish->result_owner = claimed ? 8 + player : 0;
    finish->result_ticks = 67;
    finish->display = 42;
    uint8_t prior[4];
    memcpy(prior, locks, sizeof prior);
    runtime->reaction_ticks[1 - player] = 4;
    game.simulation.fighters[player].script_rate = 208;
    Operand op = {opcode, value, 0, missing};
    KiCombatVmReadContext reader = {finisher_byte, &op};
    KiCombatVmResult result;
    KiCombatHooks hooks = {.finishing_locks = locks, .match_clock = &game.match_clock};
    advance_fighter_script_run(runtime, &hooks, &game.simulation, player, &(KiInput){0}, true,
                               &reader, &result);
    assert(finish->display == (opcode == 73 ? 1 : 42));
    assert(!memcmp(locks + 1, prior + 1, 3));
    if (missing) {
        assert(op.reads == 3 && result.status == KI_COMBAT_VM_STOPPED);
        assert(result.source_address == (opcode == 73 ? 0x88007d9cu : 0x88007ee4u));
        assert(vm_source_support_stop(result.source_address) && result.read_address == 0x880a1002u);
        assert(locks[0] == prior[0] && finish->type == old_type && finish->delay == 17);
        assert(runtime->reaction_ticks[1 - player] == 4 && finish->result_ticks == 67);
        return;
    }
    assert(op.reads == 5 && result.status == KI_COMBAT_VM_RETURNED);
    assert(runtime->players[player].script == 0x880a1006u);
    if (opcode == 73) {
        assert(locks[0] == value && finish->type == value);
        assert(runtime->vitals[1 - player].danger_ticks == 200 &&
               !runtime->reaction_ticks[1 - player]);
        assert(finish->hold == 255 && finish->delay == 17);
        assert(game.simulation.stage_turn_ticks == 255);
    } else {
        assert(locks[0] == prior[0]);
        assert(finish->delay == (special ? 250u : value > 120 ? value - 90 : 30u));
        assert(finish->result_owner == (claimed ? 8 + player : (player ^ 9)));
        assert(finish->result_ticks == (claimed ? 67 : 230));
    }
}

static void retained(void) {
    KiGame a, b, other;
    setup(&a, 0, 0x8804ad34u);
    setup(&other, 1, 0x8804ad34u);
    a.cpu_ai_state.reserved[10] = 1;
    a.cpu_ai_state.reserved[11] = 0;
    other.cpu_ai_state.reserved[10] = 0;
    other.cpu_ai_state.reserved[11] = 1;
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(&a, wire, sizeof wire) == 94912 && ki_game_load(&b, wire, 94912));
    KiInput input = {0};
    KiCombatHooks ah = {.finishing_locks = &a.cpu_ai_state.reserved[8]};
    KiCombatHooks bh = {.finishing_locks = &b.cpu_ai_state.reserved[8]};
    KiCombatHooks oh = {.finishing_locks = &other.cpu_ai_state.reserved[8]};
    advance_fighter_script(&a.combat, &ah, &a.simulation, 0, &input);
    advance_fighter_script(&other.combat, &oh, &other.simulation, 1, &input);
    advance_fighter_script(&b.combat, &bh, &b.simulation, 0, &input);
    assert(half(&a.cpu_ai_state.reserved[10]) == 2 && half(&other.cpu_ai_state.reserved[10]) == 1);
    uint8_t again[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(&a, wire, sizeof wire) == 94912);
    assert(ki_game_save(&b, again, sizeof again) == 94912 && !memcmp(wire, again, 94912));
    assert(ki_game_reset_players(&a, 0, 0, 0));
    assert(!a.cpu_ai_state.reserved[8] && !a.cpu_ai_state.reserved[9] &&
           !a.cpu_ai_state.reserved[10] && !a.cpu_ai_state.reserved[11]);
    assert(half(&other.cpu_ai_state.reserved[10]) == 1);
}

int main(void) {
    for (unsigned player = 0; player < 2; ++player) {
        checked_finisher(player, 73, 5, true, false, false);
        checked_finisher(player, 75, 120, true, false, true);
        for (unsigned value = 0; value < 256; ++value) {
            checked_finisher(player, 73, value, false, false, false);
            for (unsigned flags = 0; flags < 4; ++flags) {
                checked_finisher(player, 75, value, false, flags & 1, flags & 2);
            }
        }
        finisher(player, false);
        finisher(player, true);
        ultra(player, 0, 1, true);
        ultra(player, 1, 0, true);
        ultra(player, 2, 1, true);
        ultra(player, 0x101, 1, true);
        ultra(player, 0xffff, 1, true);
        ultra(player, 0x101, 1, false);
        ultra(player, 1, 2, false);
    }
    retained();
    puts("actual73/74 raw publication/width/order/legacy/restore checks passed");
    return 0;
}
