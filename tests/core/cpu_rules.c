/* Controlled leaf/routine fixtures, not a natural CPU match or AI oracle.
 * Expected heal/base/reduction branches are observed in original v1.5d:
 * docs/eyedol-cpu-rules.md. Human input replays remain separate regressions. */
#include "core/game/game.h"
#include "core/combat/damage.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    const unsigned life[] = {0x5000, 0x5000, 0x7400, 0x7700, 0x7800};
    const unsigned cpu[] = {0, 1, 1, 1, 1}, want[] = {0x5000, 0x5400, 0x7800, 0x7800, 0x7800};
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned i = 0; i < 5; ++i) {
            KiGame g;
            assert(ki_game_reset_players(&g, p ? 1 : KI_CHARACTER_EYEDOL,
                                         p ? KI_CHARACTER_EYEDOL : 1, cpu[i] << p));
            g.combat.players[p] = (KiCombatState){
                .active = 1, .action = 14, .group = 32, .flags = 4, .script = 0x8807cdec};
            g.combat.vitals[p].life_q8 = life[i];
            g.hud.players[p].display_q8 = 0x6607;
            KiInput in[2] = {{0}, {0}};
            ki_combat_prepare_state(&g.combat, NULL, &g.simulation, in);
            ki_combat_simulate_state(&g.combat, NULL, &g.simulation, in);
            assert(!g.combat.players[p].error);
            assert(g.combat.vitals[p].life_q8 == want[i]);
            assert(!g.combat.vitals[p].second_bar);
            assert(g.hud.players[p].display_q8 == 0x6607);
            printf("HEAL player=%u cpu=%u before=%X after=%X display=%X bar=%u\n", p, cpu[i],
                   life[i], g.combat.vitals[p].life_q8, g.hud.players[p].display_q8,
                   g.combat.vitals[p].second_bar);
        }
    }
    KiDamageContext context = {.attacker_life = 0x7800, .victim_life = 0x7800, .hit_scale = 256};
    for (unsigned projectile = 0; projectile < 2; ++projectile) {
        for (unsigned mask = 0; mask < 4; ++mask) {
            bool reduction = !projectile && !(mask & 1) && (mask & 2);
            unsigned damage = ki_damage_q8_owned(12, 0, 0, &context, reduction);
            assert(damage == (reduction ? 0xb40 : 0xf00));
            assert(ki_damage_q8(12, 0, 0, &context) == 0xf00);
            printf("DAMAGE projectile=%u mask=%u before=F00 after=%X\n", projectile, mask, damage);
        }
    }
    puts("CPU_RULES_RESULT controlled healing=10 damage=8 passed");
}
