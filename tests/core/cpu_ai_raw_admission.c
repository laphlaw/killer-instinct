/* Raw-mode02880 admission at native actor entry (AI-07.39). Argument: effects
 * bank. ki_game_step_raw saves/selects/replaces each actor's working word before
 * its body, restores it at the ordinary exit and leaves it replaced on a frozen
 * tick. Legacy ki_game_step is the comparison baseline. */
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *bank;

static uint8_t *read_file(const char *path) {
    FILE *file = fopen(path, "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long n = ftell(file);
    assert(n > 0);
    rewind(file);
    uint8_t *data = malloc((size_t)n);
    assert(data && fread(data, 1, (size_t)n, file) == (size_t)n);
    fclose(file);
    return data;
}

static void put32(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(v >> (8u * i));
    }
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Original08234 sampler over the current working low half (original bit order). */
static void sample(const KiGame *g, const uint16_t now[2], uint8_t span[14]) {
    memset(span, 0, 14);
    for (unsigned p = 0; p < 2; ++p) {
        uint16_t old = (uint16_t)get32(g->cpu_ai_output + p * 4);
        put32(span + p * 4, now[p] | (uint32_t)(uint16_t)(now[p] & ~old) << 16);
        uint16_t release = (uint16_t)(old & ~now[p]);
        span[8 + p * 4] = (uint8_t)release;
        span[9 + p * 4] = (uint8_t)(release >> 8);
    }
}

static void raw_tick(KiGame *g, const uint16_t now[2]) {
    uint8_t span[14];
    sample(g, now, span);
    assert(ki_game_step_raw(g, bank, g->simulation.tick, span, NULL, NULL, NULL, NULL, NULL));
}

static uint32_t latest(const KiGame *g, unsigned p) {
    return g->combat.input.samples[p][(g->combat.input.cursor + 255u) & 255u];
}

/* Conditioned p2-bar1-finish ticks206..209: 8520=43, P2 holds LP; the frozen
 * tick leaves the replaced0, so the next sample is a new LP press. */
static void finish_rows(void) {
    static KiGame g;
    assert(ki_game_reset_players(&g, 0, 1, 0));
    const uint16_t lp[2] = {0, 1};
    raw_tick(&g, lp); /* Lead-in: working LP. */
    g.combat.finish_committed = 43;
    g.combat.freeze_ticks = 0;
    raw_tick(&g, lp);
    assert(latest(&g, 1) == 1 && get32(g.cpu_ai_output + 4) == 1); /* Restored. */
    g.combat.freeze_ticks = 1; /* CONDITIONED entry freeze for this tick. */
    raw_tick(&g, lp);
    assert(g.simulation.freeze_actors);
    assert(latest(&g, 1) == 1 && get32(g.cpu_ai_output + 4) == 0); /* Restore skipped. */
    assert(!g.combat.input.held[1] && !g.combat.input.pressed[1] && !g.combat.input.released[1]);
    g.combat.freeze_ticks = 0;
    raw_tick(&g, lp);
    assert(!g.simulation.freeze_actors);
    assert(latest(&g, 1) == 0x00010001u && get32(g.cpu_ai_output + 4) == 0x00010001u);
}

/* Result mode (8523 nonzero, no legacy forced control): the selector zeroes the
 * acting view, so a pressed LP that legacy accepts does not start an attack. */
static void result_suppression(void) {
    static KiGame raw, legacy;
    assert(ki_game_reset_players(&raw, 0, 1, 0) && ki_game_reset_players(&legacy, 0, 1, 0));
    for (unsigned i = 0; i < 30; ++i) { /* Settle into ordinary idle. */
        const uint16_t none[2] = {0, 0};
        raw_tick(&raw, none);
        KiTickInput idle = {.tick = legacy.simulation.tick};
        assert(ki_game_step(&legacy, bank, &idle));
    }
    raw.combat.finishing.result_ticks = legacy.combat.finishing.result_ticks = 90;
    const uint16_t press[2] = {1, 0};
    raw_tick(&raw, press);
    KiTickInput lp = {.tick = legacy.simulation.tick, .held = {16, 0}};
    assert(ki_game_step(&legacy, bank, &lp));
    assert(latest(&raw, 0) == 0x00010001u); /* History keeps the press. */
    assert(legacy.combat.players[0].active && !raw.combat.players[0].active);
    assert(get32(raw.cpu_ai_output) == 0x00010001u); /* Restored after the body. */
}

/* A reached absent gate writes nothing: unequal depths make61f4 absent, so a
 * first-bar winner keeps the published word. */
static void missing_keeps_word(void) {
    static KiGame g;
    assert(ki_game_reset_players(&g, 0, 1, 0));
    g.combat.round_ticks = 111;
    g.combat.round_6229 = 111;
    g.combat.round_loser = 1;
    g.simulation.fighters[1].depth_q8 += 1; /* CONDITIONED: flat dz != 0. */
    KiWorkingInputGates gates = ki_game_working_input_gates(&g, 0);
    KiWorkingInputSelection s = ki_combat_input_select_raw(&gates, 0);
    assert(s.disposition == KI_WORKING_MISSING && s.missing == KI_WORKING_GATE_DISTANCE);
    const uint16_t right[2] = {512, 0};
    raw_tick(&g, right);
    assert(get32(g.cpu_ai_output) == 0x02000200u && g.combat.input.held[0] == 0x0200);
    assert(g.combat.vitals[0].last_input_mask == 8); /* Published view, no replacement. */
}

static void clock_contact(void) {
    KiGame game, before;
    assert(ki_game_reset_characters(&game, KI_CHARACTER_SABREWULF, KI_CHARACTER_COMBO));
    game.simulation.fighters[1].x_q8 = game.simulation.fighters[0].x_q8 + 52 * 256;
    game.match_clock = 1; /* Displayed 00, with one clock update remaining. */
    KiCombatHooks hooks = {.match_clock = &game.match_clock};
    KiInput input[2] = {{.attacks = 1, .pressed_attacks = 1}, {0}};
    for (unsigned n = 0; n < 30; ++n) {
        ki_combat_prepare_state(&game.combat, &hooks, &game.simulation, input);
        ki_combat_simulate_state(&game.combat, &hooks, &game.simulation, input);
        before = game;
        ki_combat_tick_state(&game.combat, &hooks, &game.simulation, input);
        if (game.combat.hit_event.serial) {
            unsigned slot = before.combat.commands[0].attack_slot;
            assert(slot && game.combat.commands[0].hits == 1);
            assert(game.combat.vitals[1].life_q8 < before.combat.vitals[1].life_q8);
            game = before;
            game.match_clock = 0;
            ki_combat_tick_state(&game.combat, &hooks, &game.simulation, input);
            assert(!game.combat.hit_event.serial && !game.combat.commands[0].hits);
            assert(game.combat.vitals[1].life_q8 == before.combat.vitals[1].life_q8);
            assert(game.combat.attacks[slot - 1].life + 1u == before.combat.attacks[slot - 1].life);
            return;
        }
        input[0] = (KiInput){0};
    }
    assert(0 && "expected a Sabrewulf quick punch contact");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    bank = read_file(argv[1]);
    finish_rows();
    result_suppression();
    missing_keeps_word();
    clock_contact();
    printf("RAW_ADMISSION finish_rows=1/0/10001 frozen_skip=1 result_press_suppressed=1 "
           "missing_no_write=1 clock_zero_suppresses_contact=1\n");
    free(bank);
    return 0;
}
