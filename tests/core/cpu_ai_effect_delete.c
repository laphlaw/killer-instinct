/* Original successful caller deletes; source-conditioned native bank fixtures.
 * No natural full-effect/GP1 or error-path source acceptance is claimed.
 * CLI: immutable effects-bank original-word terminal corpus. */
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PROGRAM = 0x100, STATE_BYTES = 94912 };

static void put32(uint8_t *p, uint32_t n) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(n >> (8 * i));
    }
}

static uint8_t *fixture(const uint8_t *bank, bool terminal) {
    uint8_t *copy = malloc(KI_FX_BYTES);
    assert(copy);
    memcpy(copy, bank, KI_FX_BYTES);
    /* Initializer0 and ordinary relative PC point to the same conditioned
     * program. Other immutable data stays byte-identical to the actual bank. */
    put32(copy, 0x8805e310u + PROGRAM);
    copy[4] = 1;
    copy[5] = copy[6] = copy[7] = 0;
    copy[PROGRAM] = terminal ? 0 : 7;
    copy[PROGRAM + 1] = terminal ? 20 : 2;
    copy[PROGRAM + 2] = 0;
    copy[PROGRAM + 3] = 20;
    return copy;
}

static KiEffect seeded(unsigned type, unsigned stretch) {
    KiEffect e;
    memset(&e, 0x5a, sizeof e);
    e.type = type;
    e.owner = 0;
    e.character = type == 22 ? KI_CHARACTER_GLACIUS : KI_CHARACTER_COMBO;
    e.victim = 1;
    e.palette = 1;
    e.script = 0;
    e.pc = PROGRAM;
    e.group = 4;
    e.frame = 3;
    e.flags = 0;
    e.timer = 0;
    e.x = 12345;
    e.y = 4096;
    e.z = 68608;
    e.vy = e.gravity = e.dx = e.dz = e.speed = e.impulse = 0;
    e.sx = 0x12345678;
    e.sy = 0;
    e.scale = 0;
    e.facing = 1;
    e.variant = 1;
    e.attack_slot = 1;
    e.color = type == 22 ? 10 : 3;
    e.glow = type == 22 ? 96 : 0;
    e.stretch_x = 2048;
    e.stretch_y = (uint16_t)stretch;
    return e;
}

static void cleared(const KiEffect *e) {
    const unsigned char *p = (const unsigned char *)e;
    for (size_t i = 0; i < sizeof *e; ++i) {
        assert(p[i] == 0);
    }
}

static void same_game(const KiGame *a, const KiGame *b) {
    uint8_t x[STATE_BYTES], y[STATE_BYTES];
    assert(ki_game_save(a, x, sizeof x) == sizeof x);
    assert(ki_game_save(b, y, sizeof y) == sizeof y && !memcmp(x, y, sizeof x));
}

static void initialize(KiGame *g, unsigned slot, unsigned type, unsigned stretch) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    for (unsigned i = 2; i < 32; ++i) {
        memset(&g->effects.actors[i], 0x33, sizeof(KiEffect));
        g->effects.actors[i].type = 0;
    }
    g->effects.actors[slot] = seeded(type, stretch);
    g->effects.active = 1;
    g->effects.peak = 7;
}

static void isolated(const KiEffectsState *a, const KiEffectsState *b, unsigned slot) {
    for (unsigned i = 0; i < 32; ++i) {
        if (i != slot) {
            assert(!memcmp(&a->actors[i], &b->actors[i], sizeof(KiEffect)));
        }
    }
    assert(!memcmp(a->order, b->order, sizeof a->order));
    assert(!memcmp(a->particles, b->particles, sizeof a->particles));
    assert(!memcmp(a->status, b->status, sizeof a->status));
    assert(a->rng == b->rng && a->random_clock == b->random_clock && a->peak == b->peak);
    assert(!memcmp(a->previous_fighter_x, b->previous_fighter_x, sizeof a->previous_fighter_x));
}

typedef struct {
    KiEffectsState *effects;
    unsigned slot, calls;
} Probe;

static void callback(void *context, KiSimulation *simulation, unsigned slot) {
    Probe *q = context;
    (void)simulation;
    assert(slot == q->slot && q->effects->actors[slot].type == 30);
    ++q->calls;
}

static void no_sound(void *context, const KiSoundEvent *event) {
    (void)context;
    (void)event;
    assert(0 && "unexpected fixture sound");
}

static void caller(const uint8_t *bank, unsigned slot, unsigned type, unsigned stretch,
                   bool terminal) {
    KiGame game, resumed;
    initialize(&game, slot, type, stretch);
    KiEffectsState before = game.effects;
    uint8_t *program = fixture(bank, terminal), data[STATE_BYTES];
    assert(ki_game_save(&game, data, sizeof data) == sizeof data &&
           ki_game_load(&resumed, data, sizeof data));
    Probe q = {&game.effects, slot, 0};
    ki_effects_tick_actors_sound(&game.effects, program, &game.simulation, &q, callback, no_sound,
                                 NULL, 0);
    ki_effects_tick_actors(&resumed.effects, program, &resumed.simulation, NULL, NULL);
    assert(!game.effects.errors && !resumed.effects.errors);
    same_game(&game, &resumed);
    isolated(&game.effects, &before, slot);
    if (terminal) {
        cleared(&game.effects.actors[slot]);
        assert(!q.calls && !game.effects.active);
    } else {
        const KiEffect *e = &game.effects.actors[slot];
        assert(e->type == (type == 20 ? 21 : type));
        assert(e->pc == PROGRAM + 2 && e->frame == 7);
        assert(e->stretch_y == (uint16_t)(stretch + (type == 26 ? 128 : 0)));
        assert(q.calls == (unsigned)(type == 30) && game.effects.active == 1);
    }
    free(program);
}

static unsigned original_cases(const uint8_t *bank, const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    unsigned slot, type, stretch, count = 0;
    while (fscanf(file, "%u %u %u", &slot, &type, &stretch) == 3) {
        caller(bank, slot, type, stretch, true);
        ++count;
    }
    assert(!ferror(file) && feof(file) && fclose(file) == 0 && count == 36);
    return count;
}

static void pc_zero_live(const uint8_t *bank) {
    KiGame g;
    initialize(&g, 2, 21, 77);
    uint8_t *copy = fixture(bank, false);
    g.effects.actors[2].pc = 0;
    g.effects.actors[2].timer = 256;
    /* Relative PC0 is live when the timer bypasses script execution. */
    ki_effects_tick_actors(&g.effects, copy, &g.simulation, NULL, NULL);
    assert(g.effects.actors[2].type == 21 && !g.effects.actors[2].pc && !g.effects.actors[2].timer);
    copy[0] = 7;
    copy[1] = 2;
    ki_effects_tick_actors(&g.effects, copy, &g.simulation, NULL, NULL);
    assert(g.effects.actors[2].type == 21 && g.effects.actors[2].pc == 2 &&
           g.effects.actors[2].frame == 7);
    assert(!g.effects.errors);
    free(copy);
}

static void culls(const uint8_t *bank) {
    static const uint32_t values[] = {0,          290u << 16,  (291u << 16) - 1, 291u << 16,
                                      292u << 16, 0x7fffffffu, 0x80000000u,      0xffffffffu};
    for (unsigned i = 0; i < sizeof values / sizeof values[0]; ++i) {
        KiGame g;
        initialize(&g, 2, 17, 77);
        g.effects.actors[2].timer = 256;
        int32_t sy;
        memcpy(&sy, &values[i], sizeof sy);
        g.effects.actors[2].sy = sy;
        KiEffectsState before = g.effects;
        ki_effects_tick_actors(&g.effects, bank, &g.simulation, NULL, NULL);
        isolated(&g.effects, &before, 2);
        if (sy >= 291 * 65536) {
            cleared(&g.effects.actors[2]);
            assert(!g.effects.active);
        } else {
            assert(g.effects.actors[2].type == 17 && g.effects.active == 1);
        }
        assert(!g.effects.errors);
    }
}

static void body_clip(const uint8_t *bank) {
    static const unsigned variants[] = {0, 1, 255};
    uint8_t *program = fixture(bank, false);
    for (unsigned owner = 0; owner < 2; ++owner) {
        for (unsigned v = 0; v < 3; ++v) {
            for (unsigned ce = 0; ce < 2; ++ce) {
                KiGame game, resumed, other;
                initialize(&game, 2, 30, 77);
                game.effects.actors[2].owner = (uint8_t)owner;
                game.effects.actors[2].variant = (uint8_t)variants[v];
                game.combat.commands[owner].body_clip_mode = (uint8_t)(ce ? 2 : 0);
                game.combat.commands[owner].body_clip = 0x01230045u;
                game.combat.players[owner].frame = 11;
                game.combat.players[owner].group = 12;
                game.combat.players[owner].glow = 13;
                uint8_t saved[STATE_BYTES];
                assert(ki_game_save(&game, saved, sizeof saved) == sizeof saved);
                assert(ki_game_load(&resumed, saved, sizeof saved));
                assert(ki_game_reset_players(&other, KI_CHARACTER_FULGORE, KI_CHARACTER_COMBO, 0));
                KiTickInput in = {0};
                assert(ki_game_step(&game, program, &in));
                assert(ki_game_step(&other, program, &in));
                assert(ki_game_step(&resumed, program, &in));
                same_game(&game, &resumed);
                const KiEffect *effect = &game.effects.actors[2];
                if (variants[v] && !ce) {
                    cleared(effect);
                } else {
                    assert(effect->type == 30);
                    if (variants[v]) {
                        assert(effect->frame == game.combat.players[owner].frame &&
                               effect->group == game.combat.players[owner].group);
                        assert(effect->facing == game.simulation.fighters[owner].facing &&
                               effect->glow == game.combat.players[owner].glow);
                        uint32_t clip = game.combat.commands[owner].body_clip;
                        assert(effect->body_clip == ((clip << 16) | (clip >> 16)));
                    } else {
                        assert(effect->frame == 7);
                    }
                }
                assert(!game.effects.errors &&
                       !(game.combat.players[0].error | game.combat.players[1].error));
            }
        }
    }
    free(program);
}

static void errors(const uint8_t *bank) {
    for (unsigned which = 0; which < 9; ++which) {
        KiGame g;
        initialize(&g, 2, 21, 77);
        uint8_t *copy = fixture(bank, false);
        KiEffect *e = &g.effects.actors[2];
        if (which == 0) {
            e->type = 22;
            e->character = KI_CHARACTER_GLACIUS;
            e->color = 10;
            e->glow = 96;
            e->script = 32;
            e->timer = 256;
        } else if (which == 1) {
            e->pc = UINT32_MAX;
        } else if (which == 2) {
            e->pc = 0x5ee;
            copy[0x5ee] = 0;
            copy[0x5ef] = 16;
        } else if (which == 3) {
            copy[PROGRAM] = 0;
            copy[PROGRAM + 1] = 18;
            copy[PROGRAM + 2] = 0x99;
        } else if (which == 4) {
            copy[PROGRAM] = 0;
            copy[PROGRAM + 1] = 33;
        } else if (which == 5) {
            copy[PROGRAM] = 0;
            copy[PROGRAM + 1] = 45;
        } else if (which == 6) {
            e->pc = 0x5f0 + KI_FX_SCRIPT_28_BYTES - 4;
            copy[KI_FX_SCRIPT_28 + KI_FX_SCRIPT_28_BYTES - 4] = 0;
            copy[KI_FX_SCRIPT_28 + KI_FX_SCRIPT_28_BYTES - 3] = 7;
        } else if (which == 7) {
            copy[PROGRAM] = 0;
            copy[PROGRAM + 1] = 255;
        } else {
            copy[PROGRAM] = 0;
            copy[PROGRAM + 1] = 7;
            put32(copy + PROGRAM + 4, 0x8805e310u + PROGRAM);
        }
        KiEffectsState before = g.effects;
        ki_effects_tick_actors(&g.effects, copy, &g.simulation, NULL, NULL);
        assert(g.effects.errors == 1 && !e->type && e->sx == 0x12345678 && e->stretch_y == 77);
        isolated(&g.effects, &before, 2);
        free(copy);
    }
}

static void replay(const uint8_t *bank) {
    KiGame game, resumed, other;
    initialize(&game, 2, 30, 0xff80);
    game.effects.actors[2].variant = 0;
    assert(ki_game_reset_players(&other, KI_CHARACTER_FULGORE, KI_CHARACTER_COMBO, 0));
    uint8_t *program = fixture(bank, false), saved[STATE_BYTES];
    assert(ki_game_save(&game, saved, sizeof saved) == sizeof saved &&
           ki_game_load(&resumed, saved, sizeof saved));
    unsigned restores = 1;
    for (unsigned tick = 0; tick < 12; ++tick) {
        if (tick == 1 || tick == 2 || tick == 5) {
            assert(ki_game_save(&game, saved, sizeof saved) == sizeof saved &&
                   ki_game_load(&resumed, saved, sizeof saved));
            ++restores;
        }
        KiTickInput in = {.tick = game.simulation.tick};
        assert(ki_game_step(&game, program, &in));
        KiTickInput noise = {.tick = other.simulation.tick};
        assert(ki_game_step(&other, program, &noise));
        if (tick == 4) {
            assert(ki_game_reset_players(&other, KI_CHARACTER_FULGORE, KI_CHARACTER_COMBO, 0));
        }
        assert(ki_game_step(&resumed, program, &in));
        same_game(&game, &resumed);
        if (tick < 2) {
            assert(game.effects.actors[2].type == 30);
        } else {
            cleared(&game.effects.actors[2]);
        }
    }
    assert(restores == 4 && !game.effects.errors);
    free(program);
}

int main(int argc, char **argv) {
    assert(argc == 3);
    FILE *file = fopen(argv[1], "rb");
    assert(file);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank);
    assert(fread(bank, 1, KI_FX_BYTES, file) == KI_FX_BYTES && fclose(file) == 0);
    unsigned count = original_cases(bank, argv[2]);
    static const unsigned types[] = {17, 20, 21, 22, 26, 30};
    for (unsigned t = 0; t < sizeof types / sizeof types[0]; ++t) {
        for (unsigned stretch = 0; stretch < 2; ++stretch) {
            caller(bank, 2, types[t], stretch ? 0xff80 : 1, false);
        }
    }
    pc_zero_live(bank);
    culls(bank);
    body_clip(bank);
    errors(bank);
    replay(bank);
    free(bank);
    printf("effect deletes: %u original terminal cases/6types, livePC0/cull boundaries/type30 "
           "owners+variants, 9error paths retained, codec and12interleaved/restored ticks PASS; "
           "SOURCE-CONDITIONED\n",
           count);
    return 0;
}
