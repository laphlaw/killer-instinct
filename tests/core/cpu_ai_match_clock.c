/* Actual73/74 raw84f8 producers in conditioned source-script contexts.
 * Construction/codec are native evidence, not original bout or clock pacing. */
#include "checkpoint_version.h"
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <stdio.h>

enum { WIRE_BYTES = 94912, PRIOR_BYTES = 94520, CLOCK_OFFSET = PRIOR_BYTES };

static uint32_t word(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put(uint8_t *p, uint32_t n) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(n >> (8 * i));
    }
}

static void setup(KiGame *g, unsigned player, uint32_t pc, uint32_t clock) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_COMBO, 0));
    g->match_clock = clock;
    g->combat.players[player].active = 1;
    g->combat.players[player].script = pc;
    g->combat.players[player].timer_q8 = 0;
    g->cpu_ai_state.reserved[8] = 0;
    g->cpu_ai_state.reserved[9] = 177;
    g->cpu_ai_state.reserved[10] = 0;
    g->cpu_ai_state.reserved[11] = 0;
    g->combat.danger_lock = 43;
    g->cpu_ai_output[12] = 237;
}

static KiCombatHooks hooks(KiGame *g, bool borrow) {
    return (KiCombatHooks){.finishing_locks = &g->cpu_ai_state.reserved[8],
                           .match_clock = borrow ? &g->match_clock : NULL};
}

static void unchanged(const KiGame *g, const KiHudState *hud) {
    assert(!memcmp(&g->hud, hud, sizeof *hud));
    assert(g->cpu_ai_state.reserved[9] == 177 && g->combat.danger_lock == 43 &&
           g->cpu_ai_output[12] == 237);
    assert(!(g->combat.players[0].error | g->combat.players[1].error | g->effects.errors));
}

typedef struct {
    KiGame *g;
    uint32_t old, after;
    unsigned kind, calls;
} Observer;

static void sound(void *context, const KiSoundEvent *event) {
    Observer *o = context;
    assert(o->g->cpu_ai_state.reserved[8] == o->kind);
    if (o->kind == 5) {
        assert(event->value == 5520 && o->g->match_clock == o->old);
    } else {
        assert(event->value == 1400 && o->g->match_clock == o->after);
    }
    ++o->calls;
}

static void finisher(unsigned player, bool five, uint32_t clock, bool borrow) {
    KiGame g;
    uint32_t pc = five ? 0x8804a996u : 0x8804a8cau;
    setup(&g, player, pc, clock);
    assert(script_byte(player, pc) == 0 && script_byte(player, pc + 1) == 73);
    KiHudState hud = g.hud;
    uint32_t after = borrow && !clock ? 1 : clock;
    Observer o = {&g, clock, after, five ? 5u : 1u, 0};
    KiCombatHooks h = hooks(&g, borrow);
    h.sound = sound;
    h.sound_context = &o;
    KiInput input = {0};
    advance_fighter_script(&g.combat, &h, &g.simulation, player, &input);
    assert(o.calls == 1 && g.match_clock == after);
    unchanged(&g, &hud);
}

static void ultra(unsigned player, unsigned mode, unsigned projection, uint32_t clock,
                  bool borrow) {
    KiGame g;
    setup(&g, player, 0x8804ad34u, clock);
    g.cpu_ai_state.reserved[10] = (uint8_t)mode;
    g.cpu_ai_state.reserved[11] = (uint8_t)(mode >> 8);
    g.combat.announcer.ultra_mode = (uint16_t)projection;
    KiHudState hud = g.hud;
    KiCombatHooks h = hooks(&g, borrow);
    KiInput input = {0};
    advance_fighter_script(&g.combat, &h, &g.simulation, player, &input);
    uint32_t after = borrow && mode != 1 && !clock ? 1 : clock;
    assert(g.match_clock == after);
    assert(g.cpu_ai_state.reserved[10] == (mode == 1 ? 2 : 1) && g.cpu_ai_state.reserved[11] == 0);
    unchanged(&g, &hud);
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(a, x, sizeof x) == WIRE_BYTES);
    assert(ki_game_save(b, y, sizeof y) == WIRE_BYTES && !memcmp(x, y, WIRE_BYTES));
}

static void codec(void) {
    KiGame a, b;
    setup(&a, 0, 0x8804ad34u, 0);
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    static const uint32_t values[] = {0, 1, 0x100, 0x10000, 0x1000000, UINT32_MAX};
    for (unsigned i = 0; i < sizeof values / sizeof *values; ++i) {
        a.match_clock = values[i];
        assert(ki_game_save(&a, x, sizeof x) == WIRE_BYTES);
        assert(word(x + 4) == CHECKPOINT_VERSION && word(x + 8) == WIRE_BYTES &&
               word(x + CLOCK_OFFSET) == values[i] && word(x + PRIOR_BYTES - 4) == 43);
        assert(ki_game_load(&b, x, WIRE_BYTES) && b.match_clock == values[i]);
        same(&a, &b);
    }
    memcpy(y, x, WIRE_BYTES);
    put(y + 4, 61);
    KiGame before;
    memcpy(&before, &b, sizeof before);
    assert(!ki_game_load(&b, y, WIRE_BYTES) && !memcmp(&before, &b, sizeof b));
    assert(!ki_game_load(&b, x, PRIOR_BYTES) && !memcmp(&before, &b, sizeof b));
    memset(y, 0xa5, sizeof y);
    assert(!ki_game_save(&a, y, WIRE_BYTES - 1));
    for (unsigned i = 0; i < sizeof y; ++i) {
        assert(y[i] == 0xa5);
    }
}

static void actual_tick_restore(void) {
    KiGame a, b, other;
    setup(&a, 0, 0x8804ad34u, 0);
    setup(&other, 1, 0x8804ad34u, 0x1000000);
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(&a, wire, sizeof wire) == WIRE_BYTES && ki_game_load(&b, wire, WIRE_BYTES));
    KiInput input[2] = {{0}};
    ki_game_tick(&a, NULL, input); /* Actual game hook, not a supplied test pointer. */
    ki_game_tick(&other, NULL, input);
    ki_game_tick(&b, NULL, input);
    assert(a.match_clock == 1 && b.match_clock == 1 && other.match_clock == 0x1000000);
    same(&a, &b);
    assert(ki_game_save(&a, wire, sizeof wire) == WIRE_BYTES && ki_game_load(&b, wire, WIRE_BYTES));
    for (unsigned i = 0; i < 3; ++i) {
        ki_game_tick(&a, NULL, input);
        ki_game_tick(&other, NULL, input);
        ki_game_tick(&b, NULL, input);
        same(&a, &b);
        assert(a.match_clock == 1 && other.match_clock == 0x1000000);
    }
    assert(ki_game_reset_players(&a, 0, 0, 0) && a.match_clock == 0x909c0);
    assert(other.match_clock == 0x1000000);
}

int main(void) {
    static const uint32_t clocks[] = {0, 1, 0x100, 0x10000, 0x1000000, UINT32_MAX};
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned i = 0; i < sizeof clocks / sizeof *clocks; ++i) {
            finisher(p, false, clocks[i], true);
            finisher(p, true, clocks[i], true);
            ultra(p, 0, 1, clocks[i], true);
            ultra(p, 1, 0, clocks[i], true);
        }
        ultra(p, 0x101, 1, 0, true);
        ultra(p, 0xffff, 1, 0, true);
        finisher(p, true, 0, false);
        ultra(p, 0, 1, 0, false);
    }
    codec();
    actual_tick_restore();
    puts("actual73/74 raw84f8 fullword/order/codec/game-hook/restore checks passed");
    return 0;
}
