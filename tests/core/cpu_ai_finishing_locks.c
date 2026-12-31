/* Actual fighter73/74 producers; source-boundary contexts are conditioned.
 * This does not accept complete finishing handlers, expiry or AI scheduling. */
#include "core/game/game.h"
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
    assert(g.combat.commands[player].ultra_score_ticks == (before == 1 ? 111u : 200u));
    assert(half(p + 2) == (borrow ? expected : raw));
    other_bytes(&g, old, true);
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
