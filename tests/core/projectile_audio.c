/* Source04b24/04b5c and CD0 table34214. Synthetic caller-boundary checks;
 * natural Eyedol hit/block traces are separate in verify_projectile_audio.py. */
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
static KiSoundEvent event;
static unsigned calls;

static void receive(void *u, const KiSoundEvent *e) {
    (void)u;
    event = *e;
    ++calls;
}

int main(void) {
    for (unsigned owner = 0; owner < 2; ++owner) {
        for (unsigned branch = 0; branch < 6; ++branch) {
            KiGame g;
            assert(ki_game_reset_characters(&g, KI_CHARACTER_EYEDOL, KI_CHARACTER_FULGORE));
            g.simulation.tick = 132;
            g.combat.announcer.suppression = 7;
            KiEffect *e = &g.effects.actors[2];
            *e = (KiEffect){.type = 18,
                            .character = KI_CHARACTER_EYEDOL,
                            .owner = owner,
                            .flags = branch == 0   ? 196
                                     : branch == 4 ? 0
                                                   : 68,
                            .variant = branch == 2   ? 1
                                       : branch == 3 ? 2
                                                     : 0,
                            .kind = branch == 5 ? 20 : 0,
                            .timer = 1024,
                            .pc = 0x8806d53c,
                            .sx = 160 << 16,
                            .scale = 4096,
                            .dx = 256,
                            .facing = 1};
            KiCombatHooks hooks = {.sound = receive};
            calls = 0;
            ki_combat_projectile_tick(&g.combat, &hooks, &g.effects, &g.simulation, 2);
            assert(!g.effects.errors);
            if (branch < 2) {
                assert(calls == 1 && event.tick == 132 && event.source == 0x88004b5c);
                assert(event.value == (branch == 0 ? 4507 : 251) && event.direct == 1);
                assert(event.character == KI_CHARACTER_EYEDOL && event.side == owner &&
                       event.suppression == 7);
                assert(!g.effects.actors[2].type);
            } else {
                assert(!calls);
            }
        }
    }
    puts("PROJECTILE_AUDIO_RESULT hit/block/side/suppression/deletion and bypass branches=12 "
         "passed");
}
