#include "runtime/practice.h"
#include "core/combat/combat.c"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void health_states(void) {
    static const struct {
        KiPracticeHealth health;
        const char *name;
        unsigned life;
        bool second_bar;
    } states[KI_P2_HEALTH_STATES] = {
        {KI_P2_FIRST_BAR, "First life bar", 0x7800 * 55 / 100, false},
        {KI_P2_SECOND_BAR, "Second life bar", 0x7800 * 30 / 100, true},
        {KI_P2_ULTRA_READY, "Ultra ready", 0x2000, true},
        {KI_P2_DANGER, "Danger", 0, true},
    };

    const unsigned percent[KI_P2_LIFE_BARS] = {55, 30};
    KiGame game;
    assert(ki_game_reset_characters(&game, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE));
    const KiVitalState player = game.combat.vitals[0];
    for (unsigned i = 0; i < KI_P2_HEALTH_STATES; ++i) {
        KiPractice practice = {.active = true};
        assert(!strcmp(ki_practice_health_name(states[i].health), states[i].name));
        ki_practice_set_dummy_health(&game, states[i].health, percent);
        ki_practice_remember_health(&practice, &game);
        assert(ki_practice_ultra_ready(&practice) == (states[i].health == KI_P2_ULTRA_READY));
        game.combat.vitals[1].life_q8 = 1;
        game.combat.vitals[1].second_bar = !states[i].second_bar;
        ki_practice_apply_health(&practice, &game);
        const KiVitalState *life = &game.combat.vitals[1];
        const KiHudPlayer *hud = &game.hud.players[1];
        assert(life->life_q8 == states[i].life && life->second_bar == states[i].second_bar);
        assert(hud->life_q8 == states[i].life && hud->display_q8 == states[i].life &&
               hud->second_bar == states[i].second_bar);
        assert(game.simulation.fighters[1].zero_life == (states[i].life == 0));
        assert(!memcmp(&player, &game.combat.vitals[0], sizeof player));
    }
}

static void health_percentages(void) {
    assert(ki_practice_health_step(100, 1) == 5 && ki_practice_health_step(5, -1) == 100);
    unsigned percent = 100;
    for (unsigned i = 1; i <= 20; ++i) {
        percent = ki_practice_health_step(percent, 1);
        assert(percent == i * 5);
    }
}

int main(void) {
    health_states();
    health_percentages();
    puts("PASS Practice health states and percentages");
}
