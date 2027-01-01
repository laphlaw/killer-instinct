/* Additive two-original-CPU host route. Native initialization/Count are modeled;
 * no natural original demo or full game comparison is claimed. */
#include "runtime/arcade_ai.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include "runtime/projected_stage.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

typedef struct {
    uint8_t row[256];
    unsigned calls, fail;
} Reader;

static bool hud(void *u, uint32_t a, uint64_t *v) {
    Reader *r = u;
    assert(a >= 0x88094b00u && a <= 0x88094bf8u && !(a & 7));
    unsigned off = a - 0x88094b00u;
    assert(off / 8 == r->calls % 32);
    if (r->calls++ == r->fail) {
        *v = UINT64_MAX;
        return false;
    }
    *v = 0;
    for (unsigned b = 0; b < 8; ++b) {
        *v |= (uint64_t)r->row[(off + b) ^ 1u] << (8 * b);
    }
    return true;
}

static const uint8_t *bank;
static FILE *trace;
static KiProjectedScene6 seed6;
static KiProjectedScene7 seed7;
static KiProjectedScene8 seed8;
static unsigned sounds;

static void sound(void *u, const KiSoundEvent *e) {
    (void)u;
    (void)e;
    ++sounds;
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n && ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static void init(KiGame *g, KiArcadeAi *e, Reader *r, unsigned a, unsigned b, unsigned stage) {
    if (stage == KI1_STAGE_CASTLE_ROOFTOP) {
        assert(ki_game_reset_castle_rooftop_players_from(g, a, b, 3, NULL));
        assert(ki_game_castle_rooftop_scene_init(g, &seed6));
    } else if (stage == KI1_STAGE_CHICAGO_ROOFTOP) {
        assert(ki_game_reset_chicago_rooftop_players_from(g, a, b, 3, NULL));
        assert(ki_game_chicago_rooftop_scene_init(g, &seed7));
    } else if (stage == KI1_STAGE_DESERT_ROOFTOP) {
        assert(ki_game_reset_desert_rooftop_players_from(g, a, b, 3, NULL));
        assert(ki_game_desert_rooftop_scene_init(g, &seed8));
    } else {
        assert(ki_game_reset_players(g, a, b, 3));
        g->simulation.stage = stage;
    }
    r->calls = 0;
    r->fail = UINT_MAX;
    assert(ki_arcade_ai_attract_begin(e, g, a, b, stage, 50, hud, r, trace));
    assert(e->initialized && e->attract_profile && g->combat.cpu_mask == 3 && !e->calls &&
           !e->ticks);
}

static void advance(KiArcadeAi *e, KiGame *g, bool active) {
    KiTickInput in = {.tick = g->simulation.tick};
    unsigned before = g->simulation.tick, cursor = g->combat.input.cursor, calls = e->calls,
             ticks = e->ticks;
    uint32_t frame_clock = e->frame_clock;
    bool ok = active ? ki_arcade_ai_step(e, g, bank, &in, sound, NULL)
                     : ki_arcade_ai_step_quiet(e, g, bank, &in, sound, NULL);
    if (!ok) {
        fprintf(stderr, "ATTRACT_FAIL tick=%u active=%u mask=%u reason=%s source=%08x read=%08x\n",
                before, active, e->called_slots, e->stop_reason, e->source_pc, e->read_address);
    }
    assert(e->frame_clock == frame_clock + 1);
    assert(ok && g->simulation.tick == before + 1 &&
           g->combat.input.cursor == ((cursor + 1) & 255));
    assert(e->called_slots == (active ? 3u : 0u) && e->calls == calls + (active ? 2u : 0u) &&
           e->ticks == ticks + (active ? 1u : 0u));
    assert(!g->combat.players[0].error && !g->combat.players[1].error && !g->effects.errors);
    assert(!sounds);
}

static void flat_projectile_clip(const KiSimulation *s) {
    int32_t out[3] = {123, -456, 789};
    ki_simulation_project_point(s, 0, 0, 0, out);
    assert(out[0] == 123 && out[1] == -456 && out[2] == 0);
    out[2] = 789;
    ki_simulation_project_point(s, INT32_MAX, 0, 68608, out);
    assert(out[0] == 123 && out[1] == -456 && out[2] == 0);
    ki_simulation_project_point(s, s->camera_x_q8, 0, 68608, out);
    assert(out[0] != 123 && out[1] != -456 && out[2] > 0);
}

static void castle_ready(Reader r) {
    KiGame g;
    KiArcadeAi e;
    init(&g, &e, &r, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, KI1_STAGE_CASTLE_INTERIOR);
    /* Preview bats still occupy the opening slots. Initialization must
     * not replace them before the explicit READY transition. */
    assert(g.effects.actors[2].type == 18);
    assert(!ki_cpu_ai_native_castle_setup(&g));
    assert(g.effects.actors[2].type == 18);
    for (unsigned t = 0; t < 80; t++) {
        KiTickInput in = {.tick = t};
        assert(ki_arcade_ai_step_inactive(&e, &g, bank, &in, sound, NULL));
        assert(!e.calls && !g.effects.errors);
        assert(g.simulation.fighters[0].x_q8 == 196 * 256 &&
               g.simulation.fighters[1].x_q8 == 388 * 256);
        for (unsigned i = 2; i < 6; i++) {
            assert(g.effects.actors[i].type == (i == 5 ? 24u : 23u));
        }
        for (unsigned i = 6; i <= 6 + t / 32; i++) {
            const KiEffect *bat = &g.effects.actors[i];
            assert(bat->type == 18 && bat->kind == 20 && bat->owner == 1);
        }
        assert((g.effects.actors[6].scale == 0) == (t < 5));
        /* Ordering uses the preceding projection. The first visible
         * bat crosses the owner on the following tick. */
        if (t <= 6) {
            assert(g.effects.order[t == 6 ? 0 : 29] == 6);
            assert(g.effects.order[t == 6 ? 1 : 0] == 5);
        }
        for (unsigned i = 2; i < 6; ++i) {
            const KiEffect *effect = &g.effects.actors[i];
            assert(effect->variant && effect->variant <= 32 && effect->frame >= 1 &&
                   effect->frame <= 20);
            if (effect->style) {
                assert(effect->scale == 4096);
            }
        }
    }
    assert(!ki_cpu_ai_native_castle_setup(&g));
}

static void ready_draws(Reader r) {
    KiGame g;
    KiArcadeAi e;
    init(&g, &e, &r, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 3);
    flat_projectile_clip(&g.simulation);
    for (unsigned tick = 0; tick < 80; ++tick) {
        unsigned before = e.draws;
        KiTickInput in = {.tick = tick};
        assert(ki_arcade_ai_step_inactive(&e, &g, bank, &in, sound, NULL));
        assert(!e.called_slots && !e.calls && !e.ticks && !r.calls && !sounds);
        assert(e.frame_clock == tick + 1 && g.simulation.tick == tick + 1);
        assert(e.draws > before && (tick || e.draws == 3));
        assert(g.combat.commands[1].orbit_count == 1 + tick / 32);
    }
}

static void run(Reader template, unsigned a, unsigned b, unsigned stage) {
    KiGame g, restored, noise;
    KiArcadeAi e, re, ne;
    Reader r = template, rr = template, rn = template;
    init(&g, &e, &r, a, b, stage);
    for (unsigned t = 0; t < 120; ++t) {
        advance(&e, &g, false);
    }
    assert(!e.calls && !e.draws && !r.calls);
    unsigned active = 0, contacts[2] = {0}, serial = g.combat.hit_event.serial, moves[2] = {0},
             queued[2] = {0};
    bool have_restore = false;
    for (unsigned t = 0; t < 1200; ++t) {
        int32_t old[2] = {g.simulation.fighters[0].x_q8, g.simulation.fighters[1].x_q8};
        advance(&e, &g, true);
        ++active;
        for (unsigned p = 0; p < 2; ++p) {
            moves[p] += old[p] != g.simulation.fighters[p].x_q8;
            queued[p] += e.slot_queued_BF[p] != 0;
        }
        if (g.combat.hit_event.serial != serial) {
            ++contacts[g.combat.hit_event.attacker];
            serial = g.combat.hit_event.serial;
        }
        if (have_restore) {
            advance(&re, &restored, true);
            same(&g, &restored);
            assert(e.frame_clock == re.frame_clock);
            assert(e.rng_state == re.rng_state && e.experimental_count == re.experimental_count &&
                   e.draws == re.draws && e.calls == re.calls && e.ticks == re.ticks);
        }
        if (t == 99) {
            uint8_t wire[KI_GAME_STATE_CAPACITY];
            size_t n = ki_game_save(&g, wire, sizeof wire);
            assert(n && ki_game_load(&restored, wire, n));
            rr = r;
            same(&g, &restored);
            n = ki_arcade_ai_save(&e, &g, wire, sizeof wire);
            assert(n && ki_arcade_ai_load(&re, &restored, wire, n, hud, &rr, trace));
            same(&g, &restored);
            have_restore = true;
            /* An unrelated demo cannot own this pair's RNG/axes/shared hint state. */
            init(&noise, &ne, &rn, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 3);
            for (unsigned i = 0; i < 17; ++i) {
                advance(&ne, &noise, true);
            }
        }
        if (g.combat.vitals[0].defeated || g.combat.vitals[1].defeated) {
            break;
        }
    }
    assert(active >= 100 && e.calls == 2 * active && r.calls == 32 * active && have_restore);
    assert(moves[0] && moves[1] && contacts[0] && contacts[1] && queued[0] && queued[1]);
    printf("ATTRACT_GAME_PASS pair=%u/%u stage=%u active=%u calls=%u draws=%u contacts=%u/%u "
           "moves=%u/%u restored_interleaved=1\n",
           a, b, stage, active, e.calls, e.draws, contacts[0], contacts[1], moves[0], moves[1]);
}

/* Original demo clocks ED and 161. Condition the scripts and chance,
 * then exercise publication to the other slot after both decisions. */
static void demo_hints(Reader template) {
    for (unsigned p = 0; p < 2; ++p) {
        KiGame g;
        KiArcadeAi e;
        Reader r = template;
        init(&g, &e, &r, KI_CHARACTER_JAGO, KI_CHARACTER_COMBO, 10);
        unsigned category = p ? 25 : 13;
        g.cpu_ai_state.hints.chance[category] = 255;
        g.cpu_ai_state.hints.delay[category] = 9;
        g.combat.players[p].active = 1;
        g.combat.players[p].script = p ? 0x88049744u : 0x88042030u;
        g.combat.players[p].timer_q8 = 0;
        g.combat.round_ticks = 32;
        advance(&e, &g, true);
        KiCpuAiHint *hint = &g.combat.ai_actors[1 - p].hint;
        assert(hint->category == category && hint->delay == 9);
        assert(g.cpu_ai_state.hints.delay[category] == 8);
        advance(&e, &g, true);
        assert(hint->category == category && hint->delay == 8);
    }
}

static void operator_levels(Reader template) {
    static const unsigned levels[] = {35, 45, 50, 50, 50};
    for (unsigned i = 0; i < KI_ARCADE_DIFFICULTY_COUNT; i++) {
        KiGame g;
        KiArcadeAi e;
        Reader r = template;
        r.fail = UINT_MAX;
        assert(ki_game_reset_players(&g, KI_CHARACTER_JAGO, KI_CHARACTER_COMBO, 3));
        g.simulation.stage = 10;
        assert(ki_arcade_ai_attract_operator(&e, &g, KI_CHARACTER_JAGO, KI_CHARACTER_COMBO, 10, i,
                                             0, hud, &r, trace));
        assert(e.config.effective_level == levels[i] &&
               g.cpu_ai_globals.difficulty.effective_level == levels[i]);
        for (unsigned tick = 0; tick <= 80; tick++) {
            advance(&e, &g, tick >= 80);
        }
        assert(e.calls == 2 && e.called_slots == 3);
    }
}

static void warm_demo(Reader template) {
    static const unsigned levels[] = {31, 41, 46, 46, 46};
    for (unsigned i = 0; i < KI_ARCADE_DIFFICULTY_COUNT; ++i) {
        for (unsigned loss = 0; loss < 2; ++loss) {
            KiGame g;
            KiArcadeAi e;
            Reader r = template;
            r.fail = UINT_MAX;
            KiCpuAiDifficultyState prior = {.adjustment = loss ? 0 : 14};
            assert(ki_cpu_ai_difficulty_adjust_slots(&prior, 8, 1, 1).status ==
                   KI_CPU_AI_DIFFICULTY_RESET_REQUIRED);
            assert(ki_game_reset_players(&g, KI_CHARACTER_JAGO, KI_CHARACTER_COMBO, 3));
            g.simulation.stage = 10;
            assert(ki_arcade_ai_attract_operator(&e, &g, KI_CHARACTER_JAGO, KI_CHARACTER_COMBO, 10,
                                                 i, prior.adjustment, hud, &r, trace));
            unsigned expected = loss ? levels[i] : (i == 0 ? 45 : 50);
            uint32_t special = !loss && i >= 2 ? 0x8808bc00u : 0;
            for (unsigned t = 0; t <= 81; ++t) {
                assert(e.config.effective_level == expected &&
                       g.cpu_ai_globals.difficulty.effective_level == expected &&
                       g.cpu_ai_globals.difficulty.adjustment == prior.adjustment &&
                       g.cpu_ai_globals.difficulty.special_actor == special);
                if (t < 81) {
                    advance(&e, &g, t >= 80);
                }
            }
            assert(e.calls == 2 && e.called_slots == 3);
        }
    }
}

static void failures(Reader template) {
    for (unsigned kind = 0; kind < 3; ++kind) {
        KiGame g;
        KiArcadeAi e;
        Reader r = template;
        assert(ki_game_reset_players(&g, KI_CHARACTER_JAGO, KI_CHARACTER_COMBO, kind == 0 ? 2 : 3));
        g.simulation.stage = 10;
        KiGame before = g;
        assert(!ki_arcade_ai_attract_begin(&e, &g, KI_CHARACTER_JAGO, KI_CHARACTER_COMBO, 10,
                                           kind == 1   ? 0
                                           : kind == 2 ? 51
                                                       : 50,
                                           hud, &r, trace));
        assert(e.stopped && !e.initialized && !memcmp(&g, &before, sizeof g));
    }
    for (unsigned slot = 0; slot < 2; ++slot) {
        KiGame g;
        KiArcadeAi e;
        Reader r = template;
        init(&g, &e, &r, KI_CHARACTER_JAGO, KI_CHARACTER_COMBO, 10);
        g.cpu_ai_state.records[slot].bytes[4] = 255;
        g.cpu_ai_state.records[slot].bytes[5] = 1;
        g.combat.ai_actors[slot].hint.cooldown = 2;
        KiCommandHistory history = g.combat.input;
        KiTickInput in = {0};
        assert(!ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
        assert(e.stopped && e.called_slots == (slot ? 3u : 1u) && e.calls == slot + 1 && !e.ticks &&
               !g.simulation.tick && !memcmp(&history, &g.combat.input, sizeof history));
        KiGame partial = g;
        KiArcadeAi latched = e;
        assert(!ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
        assert(!memcmp(&g, &partial, sizeof g) && !memcmp(&e, &latched, sizeof e));
    }
    for (unsigned kind = 0; kind < 6; ++kind) {
        KiGame g;
        KiArcadeAi e;
        Reader r = template;
        init(&g, &e, &r, KI_CHARACTER_JAGO, KI_CHARACTER_COMBO, 10);
        KiTickInput in = {0};
        if (kind == 0) {
            g.combat.cpu_mask = 2;
        }
        if (kind == 1) {
            in.held[0] = 16;
        }
        if (kind == 2) {
            in.held[1] = 16;
        }
        if (kind == 3) {
            g.simulation.stage = 9;
        }
        if (kind == 4) {
            g.simulation.fighters[0].character = KI_CHARACTER_THUNDER;
        }
        if (kind == 5) {
            g.combat.players[1].error = 123;
        }
        KiGame before = g;
        assert(!ki_arcade_ai_step(&e, &g, bank, &in, NULL, NULL));
        assert(e.stopped && !e.calls && !e.draws && !memcmp(&g, &before, sizeof g));
    }
    puts("ATTRACT_FAILURE_PASS slot0_slot1_latched_before_history_physics "
         "mask_physical_domain_guards");
}

static void demo_sound_option(Reader reader) {
    KiGame game;
    KiArcadeAi cpu;
    init(&game, &cpu, &reader, KI_CHARACTER_JAGO, KI_CHARACTER_COMBO, KI1_STAGE_TIGER_SHRINE);
    game.combat.bug_fixes = KI_BUG_FIX_DEMO_SOUNDS;
    for (unsigned tick = 0; tick < 600 && !sounds; ++tick) {
        KiTickInput input = {.tick = game.simulation.tick};
        assert(ki_arcade_ai_step(&cpu, &game, bank, &input, sound, NULL));
    }
    assert(sounds);
    game.combat.bug_fixes = 0;
    sounds = 0;
    for (unsigned tick = 0; tick < 300; ++tick) {
        advance(&cpu, &game, true);
    }
}

static void log_order(void) {
    rewind(trace);
    char line[1024];
    unsigned next = 0, tick, slot, first = 0, calls = 0;
    while (fgets(line, sizeof line, trace)) {
        if (sscanf(line, "ARCADE_AI ATTRACT_DECISION tick=%u slot=%u", &tick, &slot) != 2) {
            continue;
        }
        assert(slot == next);
        if (!slot) {
            first = tick;
        } else {
            assert(tick == first);
        }
        next ^= 1;
        ++calls;
    }
    assert(!next && calls > 12000);
    assert(!fseek(trace, 0, SEEK_END));
    puts("ATTRACT_LOG_ORDER_PASS actual0_then1_before_each_physics");
}

int main(int argc, char **argv) {
    assert(argc == 6);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    uint8_t *b = malloc(KI_FX_BYTES);
    assert(b && fread(b, 1, KI_FX_BYTES, f) == KI_FX_BYTES);
    fclose(f);
    bank = b;
    Reader r = {0};
    f = fopen(argv[2], "rb");
    assert(f);
    uint8_t header[16];
    assert(fread(header, 1, 16, f) == 16 && !memcmp(header, "KIHU", 4) && header[7] == 2);
    assert(fread(r.row, 1, 256, f) == 256);
    fclose(f);
    trace = tmpfile();
    assert(trace);
    for (unsigned stage = KI1_STAGE_CASTLE_ROOFTOP; stage <= KI1_STAGE_DESERT_ROOFTOP; ++stage) {
        f = fopen(argv[stage - 3], "rb");
        assert(f && !fseek(f, 0, SEEK_END));
        long n = ftell(f);
        assert(n > 0 && !fseek(f, 0, SEEK_SET));
        uint8_t *data = malloc((size_t)n);
        assert(data && fread(data, 1, (size_t)n, f) == (size_t)n);
        fclose(f);
        KiProjectedAsset asset;
        assert(ki_projected_asset_open(&asset, data, (size_t)n, stage));
        if (stage == KI1_STAGE_CASTLE_ROOFTOP) {
            assert(ki_projected_scene6_boot(&seed6, &asset));
        } else if (stage == KI1_STAGE_CHICAGO_ROOFTOP) {
            assert(ki_projected_scene7_boot(&seed7, &asset));
        } else {
            assert(ki_projected_scene8_boot(&seed8, &asset));
        }
        free(data);
    }
    ready_draws(r);
    castle_ready(r);
    run(r, KI_CHARACTER_JAGO, KI_CHARACTER_COMBO, 10);
    run(r, KI_CHARACTER_SPINAL, KI_CHARACTER_THUNDER, 6);
    run(r, KI_CHARACTER_GLACIUS, KI_CHARACTER_FULGORE, 3);
    run(r, KI_CHARACTER_CINDER, KI_CHARACTER_SABREWULF, 8);
    run(r, KI_CHARACTER_ORCHID, KI_CHARACTER_RIPTOR, 7);
    log_order();
    demo_hints(r);
    operator_levels(r);
    warm_demo(r);
    failures(r);
    demo_sound_option(r);
    fclose(trace);
    free(b);
    puts("ARCADE_AI_ATTRACT_PASS source_five_pairs "
         "both_slots_one_physics_shared_rng_silent_no_custom_cpu");
}
