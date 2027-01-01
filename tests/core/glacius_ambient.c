/* Source0af3c/04e10/06670 directed RNG outcomes; not natural arcade RNG/pool QA. */
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    unsigned at, bytes[5];
} Random;

static unsigned draw(void *u) {
    Random *r = u;
    assert(r->at < 5);
    return r->bytes[r->at++];
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    uint8_t *bank = malloc(size);
    assert(bank && fread(bank, 1, size, f) == (size_t)size);
    fclose(f);
    for (unsigned choice = 0; choice < 4; ++choice) {
        unsigned value = (unsigned[]){0, 1, 64, 69}[choice];
        Random r = {.bytes = {255, 123, 201, 73, value}};
        KiEffectsState effects;
        ki_effects_reset(&effects);
        KiSimulation s;
        ki_simulation_reset(&s);
        s.fighters[1].character = KI_CHARACTER_GLACIUS;
        s.fighters[1].x_q8 = 65001;
        s.fighters[1].elevation_q8 = 987;
        s.fighters[1].walk_phase_q8 = 0x1234;
        s.tick = 1;
        ki_effects_glacius_tail(&effects, &s, 1, s.tick + 222, draw, &r);
        assert(!r.at && !effects.actors[2].type);
        s.tick = 2;
        ki_effects_glacius_tail(&effects, &s, 1, s.tick + 222, draw, &r);
        assert(r.at == 5);
        KiEffect *e = &effects.actors[2];
        assert(e->type == 22 && e->owner == 0 && e->character == KI_CHARACTER_GLACIUS);
        assert(e->x == 65001 && e->z == 68608 && e->y == 987 + 73 * 64 && e->gravity == 24 &&
               e->glow == 96 && e->color == 10);
        assert(e->facing == ((value & 4) ? 1 : -1) && e->script == ((value & 1) ? 10 : 11));
        assert(s.fighters[1].walk_phase_q8 == (0x1200 | (uint8_t)((value & 64) - 32)));
        unsigned frame = 0, next = 0, duration = (value & 1) ? 4 : 5;
        int timer = 0;
        for (unsigned tick = 0; tick < 75; ++tick) {
            bool alive = true;
            if (timer >= 256) {
                timer -= 256;
            } else if (next == 25) {
                alive = false;
            } else {
                frame = (value & 1) ? 25 - next : next + 1;
                ++next;
                timer = (timer & 255) + duration * 128 - 256;
            }
            ki_effects_tick_actors(&effects, bank, &s, NULL, NULL);
            assert(!!e->type == alive);
            if (!alive) {
                assert(next == 25);
                break;
            }
            assert(e->frame == frame && e->timer == timer && e->group == 2 &&
                   effects.order[0] == 2);
            assert(e->x == 65001 && e->z == 68608 && e->y == 987 + 73 * 64 && !e->stretch_x &&
                   !e->stretch_y);
            assert(!effects.errors);
        }
        assert(!e->type);
    }
    /* A recoil on the emission tick precedes 0AF7C. The fighter's
     * own finalization still owns the movement and decay. */
    KiSimulation recoil;
    ki_simulation_reset(&recoil);
    KiFighter *victim = &recoil.fighters[1];
    victim->character = KI_CHARACTER_GLACIUS;
    victim->x_q8 = 68734;
    victim->impact_direction = -1;
    victim->impact_speed_q8 = 768;
    victim->impact_decay_q8 = 255;
    KiEffectsState frost;
    ki_effects_reset(&frost);
    Random rng = {0};
    ki_effects_glacius_tail(&frost, &recoil, 1, 144, draw, &rng);
    assert(rng.at == 5 && frost.actors[2].x == 67966);
    assert(victim->x_q8 == 68734 && victim->impact_speed_q8 == 768);
    free(bank);
    puts("GLACIUS_AMBIENT_OK branches=4 five_rng_draws=1 phase_low_only=1 vm_divisor=512 "
         "lifecycle=1 static_geometry=1 source_owner_zero=1");
}
