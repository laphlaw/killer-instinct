#include "core/game/game.h"
#include "core/combat/combat.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TICK_LIMIT = 650, LOW_LIFE = 0x1c00 };

static bool step(KiGame *game, const uint8_t *bank, const uint16_t input[2]) {
    const KiTickInput record = {.tick = game->simulation.tick, .held = {input[0], input[1]}};
    return ki_game_step(game, bank, &record);
}

static void prepare(KiGame *game, const uint8_t *bank, unsigned player, unsigned scenario) {
    const unsigned victim = 1 - player;
    if (scenario == 1 || scenario == 2) {
        game->simulation.fighters[victim].x_q8 =
            game->simulation.fighters[player].x_q8 + (player ? -60 : 60) * 256;
    }
    if (scenario == 2) {
        game->combat.vitals[victim].life_q8 = LOW_LIFE;
        game->combat.vitals[victim].second_bar = 1;
        game->combat.vitals[victim].danger = 1;
        game->combat.vitals[victim].danger_ticks = 100;
        game->combat.commands[victim].finish = 1;
        game->hud.players[victim].life_q8 = LOW_LIFE;
        game->hud.players[victim].display_q8 = LOW_LIFE;
        game->hud.players[victim].second_bar = 1;
    }
    if (scenario == 3) {
        uint16_t up[2] = {0};
        up[player] = 4;
        assert(step(game, bank, up));
        for (unsigned i = 0; i < 8 && !game->simulation.fighters[player].airborne; ++i) {
            const uint16_t neutral[2] = {0};
            assert(step(game, bank, neutral));
        }
    }
}

static void run(const uint8_t *bank, unsigned attacker, unsigned opponent, unsigned action,
                unsigned player, unsigned scenario) {
    KiGame game;
    unsigned roster[2];
    roster[player] = attacker;
    roster[1 - player] = opponent;
    assert(ki_game_reset_characters(&game, roster[0], roster[1]));
    game.simulation.stage = 1;
    prepare(&game, bank, player, scenario);

    if (scenario == 3 && !game.simulation.fighters[player].airborne) {
        printf("%u,%u,setup_unreached,0,0,0,0,0,0,0\n", player, scenario);
        return;
    }
    assert(
        select_action(&game.combat, NULL, &game.simulation, player, action, scenario == 3 ? 2 : 0));
    const unsigned initial_script = game.combat.players[player].script;
    const unsigned initial_hit = game.combat.hit_event.serial;
    unsigned tick = 0, script_changes = 0, last_script = initial_script;
    unsigned finisher_type = 0, ultra = 0;
    const uint16_t neutral[2] = {0};
    const char *outcome = "still_active";
    while (tick < TICK_LIMIT) {
        const bool stepped = step(&game, bank, neutral);
        ++tick;
        const KiCombatState *actor = &game.combat.players[player];
        if (last_script != actor->script) {
            last_script = actor->script;
            ++script_changes;
        }
        if (game.combat.finishing.type) {
            finisher_type = game.combat.finishing.type;
        }
        if (game.combat.announcer.ultra_mode) {
            ultra = game.combat.announcer.ultra_mode;
        }
        if (!stepped || game.combat.players[0].error || game.combat.players[1].error ||
            game.effects.errors) {
            outcome = "error";
            break;
        }
        if (actor->action != action || !actor->active) {
            outcome = script_changes ? "exited" : "no_script_advance";
            break;
        }
    }
    printf("%u,%u,%s,%u,%08x,%08x,%u,%u,%u,%u\n", player, scenario, outcome, tick,
           game.combat.players[0].error, game.combat.players[1].error, game.effects.errors,
           game.combat.hit_event.serial - initial_hit, finisher_type, ultra);
}

int main(int argc, char **argv) {
    assert(argc == 5);
    const unsigned attacker = (unsigned)strtoul(argv[2], NULL, 10);
    const unsigned opponent = (unsigned)strtoul(argv[3], NULL, 10);
    const unsigned action = (unsigned)strtoul(argv[4], NULL, 10);
    assert(attacker < KI_CHARACTER_COUNT && opponent < KI_CHARACTER_COUNT &&
           action < ki_combat_action_count(attacker));
    uint8_t bank[KI_FX_BYTES];
    FILE *file = fopen(argv[1], "rb");
    assert(file && fread(bank, 1, sizeof bank, file) == sizeof bank);
    assert(fgetc(file) == EOF && !fclose(file));
    for (unsigned player = 0; player < 2; ++player) {
        for (unsigned scenario = 0; scenario < 4; ++scenario) {
            run(bank, attacker, opponent, action, player, scenario);
            fflush(stdout);
        }
    }
}
