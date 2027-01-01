/* Windowless replay of the desktop tick gate and a two-CPU demo. */
#include "platform/desktop/shared/tick_budget.h"
#include "runtime/arcade_ai.h"
#include "runtime/session.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <string.h>

typedef struct {
    KiSession session;
    KiGame game;
    KiArcadeAi ai;
} Run;

static Run regular, batched;
static FILE *trace;
static uint8_t bank[KI_FX_BYTES], palette[256];
static uint8_t snapshot[2][KI_GAME_STATE_CAPACITY];

static bool hud(void *unused, uint32_t address, uint64_t *value) {
    (void)unused;
    unsigned offset = address - 0x88094b00u;
    assert(offset <= 248 && !(offset & 7));
    *value = 0;
    for (unsigned i = 0; i < 8; ++i) {
        *value |= (uint64_t)palette[(offset + i) ^ 1] << (8 * i);
    }
    return true;
}

static void start(Run *r) {
    ki_session_init_arcade(&r->session, 0);
    r->session.cabinet = true;
    r->session.phase = KI_SESSION_ATTRACT_DEMO;
    assert(ki_game_reset_players(&r->game, KI_CHARACTER_JAGO, KI_CHARACTER_COMBO, 3));
    r->game.simulation.stage = 10;
    assert(ki_arcade_ai_attract_operator(&r->ai, &r->game, KI_CHARACTER_JAGO, KI_CHARACTER_COMBO,
                                         10, 2, 0, hud, NULL, trace));
}

static void step(Run *r) {
    const unsigned keys[2] = {0};
    unsigned out[2];
    KiTickInput in = {.tick = r->game.simulation.tick};
    assert(r->ai.frame_clock == in.tick);
    uint16_t last[2] = {r->game.combat.commands[0].action_tick,
                        r->game.combat.commands[1].action_tick};
    bool active = ki_session_cpu_active(&r->session, in.tick);
    assert(ki_session_step_arcade_clock(&r->session, &r->game, keys, keys, false, false, out));
    assert(!out[0] && !out[1]);
    assert((active ? ki_arcade_ai_step : ki_arcade_ai_step_inactive)(&r->ai, &r->game, bank, &in,
                                                                     NULL, NULL));
    assert(r->ai.frame_clock == in.tick + 1);
    for (unsigned p = 0; p < 2; p++) {
        uint16_t stamp = r->game.combat.commands[p].action_tick;
        if (stamp != last[p]) {
            assert(stamp == (uint16_t)in.tick);
        }
    }
}

static size_t save(Run *r, unsigned index) {
    size_t n = ki_arcade_ai_save(&r->ai, &r->game, snapshot[index], sizeof snapshot[index]);
    assert(n);
    return n;
}

/* Both cabinet sides feed history before actors can use the stick. */
static void ready_history(unsigned side) {
    Run *r = &regular;
    memset(r, 0, sizeof *r);
    ki_session_init_arcade(&r->session, KI_CHARACTER_COMBO);
    r->session.cabinet = true;
    r->session.input_player = side;
    r->session.phase = KI_SESSION_READY;
    r->session.characters[1] = KI_CHARACTER_SABREWULF;
    assert(ki_game_reset_players(&r->game, side ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO,
                                 side ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF,
                                 ki_session_cpu_mask(&r->session)));
    r->game.simulation.stage = KI1_STAGE_CASTLE_INTERIOR;
    KiArcadeAiBout bout = {
        KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_CASTLE_INTERIOR, {13, 0, 0}};
    ki_arcade_ai_new_run(&r->ai, trace);
    assert(ki_arcade_ai_begin_bout(&r->ai, &r->game, &bout, hud, NULL));
    unsigned held[2] = {0}, out[2], pressed[2] = {0};
    int start = 0;
    for (unsigned t = 0; t < 82; t++) {
        held[side] = t >= 19 ? (side ? 1 : 2) : 0;
        assert(
            ki_session_step_arcade_clock(&r->session, &r->game, held, pressed, false, false, out));
        assert(out[side] == held[side] && !out[side ^ 1]);
        KiTickInput in = {.tick = t, .held = {out[0], out[1]}};
        assert((ki_session_cpu_active(&r->session, t)
                    ? ki_arcade_ai_step
                    : ki_arcade_ai_step_inactive)(&r->ai, &r->game, bank, &in, NULL, NULL));
        assert(r->game.combat.round_ticks == 111 - t && !r->game.combat.round_6229);
        unsigned raw = side ? 256 : 512;
        assert(r->game.combat.input.samples[side][t] == (t < 19 ? 0 : t == 19 ? raw * 65537 : raw));
        assert(r->ai.calls == (t < 80 ? 0 : t - 79));
        int x = r->game.simulation.fighters[side].x_q8;
        if (!t) {
            start = x;
        }
        if (t <= 80) {
            assert(x == start);
        } else {
            assert(side ? x < start : x > start);
        }
    }
}

int main(int argc, char **argv) {
    assert(argc == 3);
    FILE *f = fopen(argv[1], "rb");
    assert(f && fread(bank, 1, sizeof bank, f) == sizeof bank);
    fclose(f);
    f = fopen(argv[2], "rb");
    char header[16];
    assert(f && fread(header, 1, 16, f) == 16 && !memcmp(header, "KIHU", 4) && header[7] == 2);
    assert(fread(palette, 1, sizeof palette, f) == sizeof palette);
    fclose(f);
    trace = tmpfile();
    assert(trace);
    start(&regular);
    start(&batched);
    double budget = 0, tick = 1.0 / KI_ARCADE_HZ;
    for (unsigned pump = 0; batched.game.simulation.tick < 1000; ++pump) {
        if (pump % 17 == 7) {
            size_t n = save(&batched, 0);
            assert(!ki_desktop_tick_budget(budget, .02, false, false, false));
            assert(!ki_desktop_tick_budget(budget, .03, true, true, false));
            assert(!ki_desktop_tick_budget(budget, 3, true, false, false));
            budget = ki_desktop_tick_budget(budget, .08, true, false, true);
            assert(!budget);
            assert(save(&batched, 1) == n && !memcmp(snapshot[0], snapshot[1], n));
            continue;
        }
        budget = ki_desktop_tick_budget(budget, tick * (1 + pump % 9) / 2, true, false, false);
        while (budget >= tick && batched.game.simulation.tick < 1000) {
            budget -= tick;
            step(&regular);
            step(&batched);
            size_t n = save(&regular, 0);
            assert(save(&batched, 1) == n && !memcmp(snapshot[0], snapshot[1], n));
            assert(!memcmp(&regular.session, &batched.session, sizeof(KiSession)));
            if (batched.game.simulation.tick == 375) {
                KiSession session = batched.session;
                memset(&batched, 0, sizeof batched);
                batched.session = session;
                assert(ki_arcade_ai_load(&batched.ai, &batched.game, snapshot[1], n, hud, NULL,
                                         trace));
            }
        }
    }
    assert(batched.ai.calls == 1840);
    ready_history(0);
    ready_history(1);
    fclose(trace);
    puts("PASS 1000 ticks, 1840 decisions, 625 ticks after restore");
}
