/* Source-conditioned actual regular-actor timer/expiry tests. These do not
 * accept the complete startup/round/Count caller or missing84F6 response owner. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <stdio.h>

enum { WIRE_BYTES = 94912 };

static void initialize(KiGame *g, unsigned p, unsigned timer) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
    g->cpu_ai_state.reserved[8] = 0;
    g->cpu_ai_state.reserved[9] = 177;
    g->cpu_ai_state.reserved[10] = g->cpu_ai_state.reserved[11] = 0;
    g->combat.danger_lock = 197;
    g->combat.announcer.music_flags = 15; /* No earlier music observer by default. */
    g->combat.players[p].active = 1;
    g->combat.players[p].flags = 4;
    g->combat.players[p].script = p ? 0x8806c472u : 0x88048efcu;
    g->combat.players[p].timer_q8 = 0x1000;
    g->combat.commands[p].finish = 1;
    g->combat.commands[p].stun = 17;
    g->combat.commands[p].received_metadata = 19;
    g->combat.vitals[p].life_q8 = 0;
    g->combat.vitals[p].second_bar = 1;
    g->combat.vitals[p].danger = 43;
    g->combat.vitals[p].half_damage = 1;
    g->combat.vitals[p].danger_ticks = timer;
}

static KiCombatHooks hooks(KiGame *g) {
    return (KiCombatHooks){.finishing_locks = &g->cpu_ai_state.reserved[8],
                           .match_clock = &g->match_clock};
}

static void prepare(KiGame *g, unsigned p, uint16_t pressed) {
    KiInput input[2] = {{0}};
    KiCombatHooks h = hooks(g);
    (void)prepare_actor(&g->combat, &h, &g->simulation, input, p, pressed, false);
    assert(!(g->combat.players[0].error | g->combat.players[1].error | g->effects.errors));
}

static void response(const KiGame *g, unsigned p, unsigned lock) {
    assert(g->combat.vitals[p].danger_ticks == 0 && !g->combat.commands[p].finish &&
           !g->combat.commands[p].stun);
    assert(g->combat.finish_committed == (uint8_t)g->combat.vitals[p].danger);
    assert(g->combat.danger_lock == lock && g->combat.players[p].reaction == 37);
    assert(g->combat.commands[p].invulnerability == 128 &&
           g->simulation.fighters[p].recovery_protection == 224);
}

static void timer_boundaries(unsigned p) {
    static const struct {
        unsigned old, timer;
        bool expires;
    } cases[] = {
        {0, 0, false},      {1, 0, true},        {2, 0, true},          {71, 0, true},
        {72, 0, true},      {73, 71, false},     {65535, 65533, false}, {0x10000, 0x10000, false},
        {0x10001, 0, true}, {0x10049, 71, false}};

    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        KiGame g;
        initialize(&g, p, cases[i].old);
        prepare(&g, p, 0);
        assert(g.combat.vitals[p].danger_ticks == cases[i].timer);
        assert(!g.combat.commands[p].stun && !g.combat.commands[p].received_metadata &&
               !g.combat.vitals[p].half_damage);
        if (cases[i].expires) {
            response(&g, p, 43);
        } else {
            assert(!g.combat.finish_committed && g.combat.danger_lock == 197 &&
                   !g.combat.players[p].reaction);
        }
    }
    KiGame g;
    initialize(&g, p, 72);
    g.combat.players[p].active = 0;
    g.combat.players[p].flags = 16;
    g.combat.vitals[p].life_q8 = 256; /* Avoid unrelated inactive zero-life entry. */
    prepare(&g, p, 1);
    assert(g.combat.vitals[p].danger_ticks == 72 && g.combat.vitals[p].danger == 43 &&
           g.combat.commands[p].finish == 1 && g.combat.danger_lock == 197 &&
           g.combat.commands[p].received_metadata == 18);
    initialize(&g, p, 72);
    g.combat.players[p].active = 0;
    g.combat.players[p].flags = 16;
    g.combat.vitals[p].life_q8 = 256;
    KiInput input[2] = {{0}};
    ki_game_tick(&g, NULL, input);
    assert(g.combat.commands[p].received_metadata == 18 &&
           g.combat.vitals[p].danger_ticks == 72); /* Same raw2C branch, once. */
    initialize(&g, p, 73);
    g.combat.commands[p].finish = 0;
    prepare(&g, p, 0);
    assert(g.combat.vitals[p].danger_ticks == 72);
}

static void qualification(unsigned p) {
    for (unsigned gate = 0; gate < 5; ++gate) {
        KiGame g;
        initialize(&g, p, 72);
        if (gate == 0) {
            g.combat.vitals[p].life_q8 = 1;
        }
        if (gate == 1) {
            g.combat.vitals[p].second_bar = 0;
        }
        if (gate == 2) {
            g.cpu_ai_state.reserved[10] = 1;
        }
        if (gate == 3) {
            g.cpu_ai_state.reserved[11] = 1;
        }
        if (gate == 4) {
            g.cpu_ai_state.reserved[8] = 1;
            g.combat.vitals[p].danger_ticks = 70;
        }
        prepare(&g, p, 0);
        if (gate == 4) {
            assert(!g.combat.players[p].reaction && !g.combat.commands[p].invulnerability &&
                   !g.simulation.fighters[p].recovery_protection);
            assert(!g.combat.vitals[p].danger_ticks && !g.combat.commands[p].finish &&
                   g.combat.finish_committed == 43 && g.combat.danger_lock == 197);
        } else {
            response(&g, p, 197);
        }
    }
    KiGame g;
    initialize(&g, p, 72);
    g.combat.vitals[p].life_q8 = 0x10000;
    g.combat.vitals[p].second_bar = 0x101;
    g.combat.vitals[p].danger = 0x12b;
    prepare(&g, p, 0);
    response(&g, p, 43);
    for (unsigned gate = 0; gate < 2; ++gate) {
        initialize(&g, p, 73);
        if (gate) {
            g.cpu_ai_state.reserved[8] = 5;
        } else {
            g.combat.finish_committed = 255;
        }
        prepare(&g, p, 0x3ff);
        assert(g.combat.vitals[p].danger_ticks == 73 && g.combat.vitals[p].danger == 43);
    }
    initialize(&g, p, 70);
    g.combat.finish_committed = 255;
    prepare(&g, p, 0x3ff);
    response(&g, p, 43); /* Held timer still compares. */
    initialize(&g, p, 72);
    g.combat.finishing.type = 5;
    prepare(&g, p, 0);
    response(&g, p, 43); /* Typed projection is not a gate. */
    initialize(&g, p, 500);
    g.match_clock = 0;
    prepare(&g, p, 0x3ff);
    response(&g, p, 43); /* Force10, no mash. */
    initialize(&g, p, 73);
    g.match_clock = 0x1000000;
    prepare(&g, p, 0);
    assert(g.combat.vitals[p].danger_ticks == 71);
}

static void pressed_projection(unsigned p) {
    KiGame g;
    initialize(&g, p, 500);
    KiCombatHooks h = hooks(&g);
    g.combat.input.pressed[p] = 0xa55a;
    assert(timer_working_pressed(&g.combat, &h, p) == 0xa55a);
    g.combat.finishing.type = 5; /* Canonical byte, not this projection, governs. */
    assert(timer_working_pressed(&g.combat, &h, p) == 0xa55a);
    for (unsigned gate = 0; gate < 7; ++gate) {
        initialize(&g, p, 500);
        h = hooks(&g);
        g.combat.input.pressed[p] = 0xffff;
        if (gate == 0) {
            g.cpu_ai_state.reserved[8] = 1;
        }
        if (gate == 1) {
            g.match_clock = 0;
        }
        if (gate == 2) {
            g.combat.vitals[p].danger = 0x100;
        }
        if (gate == 3) {
            g.combat.boss_death_ticks = 1;
        }
        if (gate == 4) {
            g.combat.finish_committed = 43;
        }
        if (gate == 5) {
            g.combat.finishing.result_ticks = 1;
        }
        if (gate == 6) {
            g.combat.round_ticks = 32;
        }
        assert(!timer_working_pressed(&g.combat, &h, p));
        g.cpu_ai_state.reserved[8] = 90;
        assert(timer_working_pressed(&g.combat, &h, p) == 0xffff); /* First bypass. */
    }
    initialize(&g, p, 500);
    h = hooks(&g);
    g.combat.input.pressed[p] = 0xffff;
    g.combat.round_ticks = 0x100;
    assert(timer_working_pressed(&g.combat, &h, p) == 0xffff);
}

typedef struct {
    KiGame *game;
    unsigned player, seen;
} RevivalObserver;

static void revival_sound(void *context, const KiSoundEvent *e) {
    RevivalObserver *o = context;
    const KiGame *g = o->game;
    unsigned p = o->player;
    assert(e->value == (o->seen ? 1156u : 3156u));
    assert(!g->combat.commands[p].stun && !g->combat.commands[p].finish &&
           !g->combat.vitals[p].danger_ticks && g->combat.vitals[p].life_q8 == 256);
    assert(!g->combat.finish_committed && g->combat.danger_lock == 197);
    ++o->seen;
}

static void mash(unsigned p) {
    KiGame g;
    initialize(&g, p, 500);
    prepare(&g, p, 0x3ff);
    assert(g.combat.vitals[p].danger == 44 && g.combat.vitals[p].danger_ticks == 498 &&
           g.combat.players[p].timer_q8 == 0xd00); /* Once, not popcount. */
    initialize(&g, p, 500);
    prepare(&g, p, 0xfc00);
    assert(g.combat.vitals[p].danger == 43 && g.combat.vitals[p].danger_ticks == 498 &&
           g.combat.players[p].timer_q8 == 0x1000);
    initialize(&g, p, 100);
    g.combat.vitals[p].danger = 0;
    g.combat.vitals[p].life_q8 = 256;
    prepare(&g, p, 0x3ff);
    assert(!g.combat.vitals[p].danger_ticks && !g.combat.commands[p].finish &&
           g.combat.players[p].script == (p ? 0x8806c4b4u : 0x88048f10u));
    assert(!g.combat.finish_committed && g.combat.danger_lock == 197);
    initialize(&g, p, 100);
    g.combat.vitals[p].danger = 0;
    g.combat.vitals[p].life_q8 = 256;
    prepare(&g, p, 0xfc00);
    assert(g.combat.vitals[p].danger_ticks == 99);
    initialize(&g, p, 500);
    g.combat.vitals[p].danger = 255;
    g.combat.commands[1 - p].hits = 4;
    g.combat.commands[1 - p].hit_action = 7;
    g.combat.commands[p].previous_reaction = 16;
    g.combat.commands[p].pending = 9;
    g.combat.guards[p].block_script = 0x88040000;
    KiCombatHooks h = hooks(&g);
    RevivalObserver observer = {&g, p, 0};
    h.sound = revival_sound;
    h.sound_context = &observer;
    KiInput input[2] = {{0}};
    (void)prepare_actor(&g.combat, &h, &g.simulation, input, p, 1, false);
    assert(observer.seen == 2 && !g.combat.vitals[p].danger && g.combat.vitals[p].life_q8 == 256 &&
           !g.combat.players[p].script);
    assert(g.combat.commands[1 - p].hits == 4 && g.combat.commands[1 - p].hit_action == 7 &&
           g.combat.commands[p].pending == 9 && g.combat.guards[p].block_script == 0x88040000);
    initialize(&g, p, 72);
    g.combat.commands[p].previous_reaction = 16;
    g.combat.commands[1 - p].hits = 4;
    g.combat.commands[1 - p].state_dc = 7;
    prepare(&g, p, 0);
    response(&g, p, 43);
    assert(g.combat.commands[1 - p].hits == 4 && g.combat.commands[1 - p].state_dc == 7);
}

typedef struct {
    KiGame *game;
    unsigned player, seen;
} SnapshotObserver;

static void snapshot_sound(void *context, const KiSoundEvent *event) {
    SnapshotObserver *o = context;
    if (event->source == 0x880029ccu) {
        assert(o->game->combat.vitals[o->player].danger == 43 &&
               o->game->combat.vitals[o->player].danger_ticks == 500);
        /* CONDITIONED observer mutation distinguishes the captured prefix
         * value from a later reload. No original sound mutation is claimed. */
        o->game->combat.input.pressed[o->player] = 0;
        ++o->seen;
    }
}

static void actual_snapshot(unsigned p) {
    KiGame g;
    initialize(&g, p, 500);
    g.combat.announcer.music_flags = 0;
    SnapshotObserver observer = {&g, p, 0};
    KiInput input[2] = {{0}};
    input[p].attacks = 1;
    ki_game_tick_sound(&g, NULL, input, snapshot_sound, &observer);
    assert(observer.seen == 1 && g.combat.vitals[p].danger == 44 &&
           g.combat.vitals[p].danger_ticks == 498);
}

static void actual_round_snapshot(unsigned p) {
    for (unsigned old = 31; old <= 32; ++old) {
        KiGame g;
        initialize(&g, p, 500);
        g.combat.round_ticks = old;
        KiInput input[2] = {{0}};
        input[p].attacks = 1;
        ki_game_tick(&g, NULL, input);
        /* Source C350 decrements after actors. Old32 must suppress this
         * actor's press, whereas old31 retains it. Native READY initialization
         * and complete source round chronology remain separate limits. */
        assert(g.combat.round_ticks == old - 1 && g.combat.vitals[p].danger_ticks == 498 &&
               g.combat.vitals[p].danger == (old == 31 ? 44u : 43u));
    }
}

static void round_clock_sound(void *context, const KiSoundEvent *event) {
    KiGame *g = context;
    assert(event->value == 430 && event->source == 0x8800c0e8u);
    assert(g->combat.round_ticks == 31 && g->match_clock == 10);
    ++g->cpu_ai_output[13]; /* CONDITIONED observer counter only. */
}

static void round_lifecycle(void) {
    KiGame g;
    initialize(&g, 0, 500);
    g.combat.round_ticks = 32;
    g.combat.freeze_ticks = 3;
    g.match_clock = 10;
    g.combat.danger_lock = 0;
    g.cpu_ai_output[13] = 0;
    KiInput input[2] = {{0}};
    ki_game_tick_sound(&g, NULL, input, round_clock_sound, &g);
    assert(g.cpu_ai_output[13] == 1 && g.combat.round_ticks == 31 &&
           g.combat.vitals[0].danger_ticks == 500 && g.match_clock == 9);
    initialize(&g, 0, 500);
    g.combat.round_ticks = 1;
    ki_game_tick(&g, NULL, input);
    assert(!g.combat.round_ticks);
    initialize(&g, 0, 500);
    g.combat.round_ticks = 0x100;
    ki_game_tick(&g, NULL, input);
    assert(g.combat.round_ticks == 0x100);
}

static uint32_t defeat_pc(unsigned p) {
    return p ? 0x8806bc5eu : 0x8804993cu;
}

typedef struct {
    uint32_t start;
    unsigned reads, limit;
} ReactionPrefix;

static bool prefix_byte(void *context, uint32_t address, uint8_t *out) {
    ReactionPrefix *r = context;
    assert(address == r->start + r->reads);
    if (r->reads++ == r->limit) {
        return false;
    }
    return resident_script_byte(address, out);
}

static void boss_clear(unsigned p) {
    for (unsigned limit = 4; limit <= 12; limit += 4) {
        KiGame g;
        initialize(&g, p, 301);
        g.simulation.fighters[p].character = KI_CHARACTER_EYEDOL;
        g.simulation.fighters[p].script_rate = 208;
        KiCombatHooks h = hooks(&g);
        begin_reaction(&g.combat, &h, &g.simulation, p, 47);
        KiCombatState *s = &g.combat.players[p];
        assert(s->script && g.combat.commands[p].finish == 1 && g.combat.vitals[p].danger == 43);
        ReactionPrefix prefix = {s->script, 0, limit};
        KiCombatVmReadContext reader = {prefix_byte, &prefix};
        KiCombatVmResult result;
        advance_fighter_script_run(&g.combat, &h, &g.simulation, p, &(KiInput){0}, true, &reader,
                                   &result);
        assert(result.status == KI_COMBAT_VM_STOPPED && result.source_address == 0x880067a8u);
        assert(result.read_address == prefix.start + limit && prefix.reads == limit + 1);
        assert(g.combat.commands[p].finish == (limit == 4));
        assert(g.combat.vitals[p].danger == (limit == 12 ? 0u : 43u));
        assert(g.combat.vitals[p].danger_ticks == 301 && g.combat.danger_lock == 197);
    }
}

static bool defeat_byte(void *u, uint32_t address, uint8_t *out) {
    (void)u;
    unsigned i = address - 0x880a1000u;
    if (i >= 6) {
        return false;
    }
    *out = (uint8_t[]){3, 2, 0, 22, 4, 2}[i];
    return true;
}

static void defeat_gate(unsigned p) {
    for (unsigned flags = 0; flags < 16; ++flags) {
        KiGame g;
        initialize(&g, p, 300);
        KiCombatHooks h = hooks(&g);
        KiCombatRuntime *c = &g.combat;
        bool ultra = flags & 1, danger = flags & 2, claimed = flags & 4, first = flags & 8;
        c->announcer.music_flags = 7;
        c->players[p].script = 0x880a1002u;
        c->players[p].timer_q8 = 0;
        c->players[1 - p].script = 17;
        c->vitals[p].danger = danger ? 43 : 0;
        c->vitals[1 - p].second_bar = !first;
        c->announcer.ultra_mode = !ultra;
        g.cpu_ai_state.reserved[11] = ultra;
        c->finishing.result_owner = claimed ? 8 + (1 - p) : 0;
        c->finishing.result_ticks = 13;
        g.simulation.fighters[p].script_rate = 208;
        KiCombatVmReadContext reader = {defeat_byte, NULL};
        KiCombatVmResult result;
        advance_fighter_script_run(c, &h, &g.simulation, p, &(KiInput){0}, true, &reader, &result);
        assert(result.status == KI_COMBAT_VM_RETURNED);
        bool publish = !claimed && (danger || ultra);
        assert(!c->vitals[p].danger_ticks && !c->commands[p].finish && !c->commands[p].stun);
        assert(c->vitals[p].danger == (ultra && !claimed ? 1u : danger ? 43u : 0u));
        assert(c->finish_committed == (ultra && !claimed));
        assert(c->finishing.result_owner == (claimed ? 8 + (1 - p) : publish ? 8 + p : 0));
        assert(c->finishing.result_ticks == (publish ? 240u : 13u));
        assert(c->finishing.display == (first && !claimed ? 3u : 0u));
        assert(c->players[p].frame == (publish || claimed ? 3u : 4u));
        if (!claimed && !publish) {
            assert(!c->vitals[p].defeated && !(c->announcer.music_flags & 8));
            assert(!c->players[1 - p].script);
        }
    }
}

static void defeat_writers(unsigned p) {
    KiGame g;
    initialize(&g, p, 0);
    KiCombatHooks h = hooks(&g);
    KiInput in = {0};
    uint32_t pc = defeat_pc(p);
    assert(script_byte(p, pc) == 0 && script_byte(p, pc + 1) == 22);
    g.combat.players[p].script = pc;
    g.combat.players[p].timer_q8 = 0;
    g.combat.vitals[p].second_bar = 0;
    g.combat.round_loser = 1 - p;
    advance_fighter_script(&g.combat, &h, &g.simulation, p, &in);
    assert(g.combat.round_ticks == 111 && g.combat.vitals[p].life_q8 == 0x7800);
    assert(g.combat.round_6229 == 111 && g.combat.round_loser == p); /* 06e54/06e64. */
    initialize(&g, p, 0);
    h = hooks(&g);
    g.match_clock = 0;
    g.combat.round_ticks = 19;
    g.combat.vitals[p].second_bar = 0;
    g.combat.players[p].script = pc;
    g.combat.players[p].timer_q8 = 0;
    g.combat.round_loser = 1 - p;
    advance_fighter_script(&g.combat, &h, &g.simulation, p, &in);
    assert(g.combat.round_ticks == 19);
    assert(!g.combat.round_6229 && g.combat.round_loser == p); /* 06e54 skipped,06e64 kept. */
    initialize(&g, p, 0);
    h = hooks(&g);
    g.combat.announcer.music_flags = 7;
    g.combat.players[p].script = pc;
    g.combat.players[p].timer_q8 = 0;
    g.combat.players[1 - p].active = 1;
    g.combat.players[1 - p].group = 5;
    advance_fighter_script(&g.combat, &h, &g.simulation, p, &in);
    assert(g.combat.finish_committed == 20 && g.combat.players[p].script == pc &&
           g.combat.players[p].timer_q8 == 0x200);
}

static void first_bar_actor_order(void) {
    KiGame g;
    initialize(&g, 0, 0);
    g.combat.players[0].script = defeat_pc(0);
    g.combat.players[0].timer_q8 = 0;
    g.combat.vitals[0].second_bar = 0;
    g.combat.players[1].active = 1;
    g.combat.players[1].flags = 4;
    g.combat.players[1].script = 0x8806c472;
    g.combat.players[1].timer_q8 = 0x1000;
    g.combat.vitals[1].life_q8 = 0;
    g.combat.vitals[1].second_bar = 1;
    g.combat.vitals[1].danger = 43;
    g.combat.vitals[1].danger_ticks = 500;
    g.combat.commands[1].finish = 1;
    KiInput input[2] = {{0}};
    input[1].attacks = 1;
    ki_game_tick(&g, NULL, input);
    assert(g.combat.round_6229 == 111); /* No HUD countdown, unlike6228. */
    assert(g.combat.round_ticks == 110 && g.combat.vitals[0].life_q8 == 0x7800 &&
           g.combat.vitals[1].danger == 43 && g.combat.vitals[1].danger_ticks == 498);
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(a, x, sizeof x) == WIRE_BYTES &&
           ki_game_save(b, y, sizeof y) == WIRE_BYTES && !memcmp(x, y, WIRE_BYTES));
}

static void codec_suffix(void) {
    KiGame a, b, other;
    initialize(&a, 0, 500);
    initialize(&other, 1, 500);
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    static const unsigned raw[] = {20, 43, 255};
    for (unsigned i = 0; i < sizeof raw / sizeof *raw; ++i) {
        a.combat.finish_committed = raw[i];
        assert(ki_game_save(&a, wire, sizeof wire) == WIRE_BYTES &&
               ki_game_load(&b, wire, WIRE_BYTES));
        same(&a, &b);
    }
    a.combat.finish_committed = 256;
    assert(ki_game_save(&a, wire, sizeof wire) == WIRE_BYTES);
    KiGame before;
    memcpy(&before, &b, sizeof b);
    assert(!ki_game_load(&b, wire, WIRE_BYTES) && !memcmp(&b, &before, sizeof b));
    initialize(&a, 0, 76);
    assert(ki_game_save(&a, wire, sizeof wire) == WIRE_BYTES && ki_game_load(&b, wire, WIRE_BYTES));
    KiInput input[2] = {{0}};
    for (unsigned i = 0; i < 4; ++i) {
        ki_game_tick(&a, NULL, input);
        ki_game_tick(&other, NULL, input);
        ki_game_tick(&b, NULL, input);
        same(&a, &b);
        assert(ki_game_save(&a, wire, sizeof wire) == WIRE_BYTES &&
               ki_game_load(&b, wire, WIRE_BYTES));
    }
    assert(a.combat.finish_committed == 43 && a.combat.danger_lock == 43 &&
           other.combat.danger_lock == 197 && other.combat.vitals[1].danger_ticks == 492);
}

/* 02e98 indexes the recovery table by original ID after the timer
 * expires without a committed finisher. Check the first script consumer. */
static void recovery_table(const char *path) {
    FILE *ram = fopen(path, "rb");
    assert(ram);
    for (unsigned c = 0; c < KI_CHARACTER_COUNT; ++c) {
        unsigned id = ki_character_original(c);
        uint8_t bytes[4];
        assert(id && id <= 11 && !fseek(ram, 0x33c6c + 4 * id, SEEK_SET));
        assert(fread(bytes, 1, 4, ram) == 4);
        uint32_t expected = (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
                            (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
        for (unsigned p = 0; p < 2; ++p) {
            KiGame g;
            initialize(&g, p, 100);
            g.simulation.fighters[p].character = c;
            g.combat.vitals[p].danger = 0;
            g.combat.vitals[p].life_q8 = 256;
            prepare(&g, p, 0x3ff);
            assert(!g.combat.vitals[p].danger_ticks && !g.combat.commands[p].finish);
            if (g.combat.players[p].script != expected) {
                fprintf(stderr, "recovery id=%u slot=%u got=%08x expected=%08x\n", id, p,
                        g.combat.players[p].script, expected);
            }
            assert(g.combat.players[p].script == expected);
        }
    }
    assert(!fclose(ram));
}

static uint32_t reaction_draw(void *context) {
    unsigned *calls = context;
    return (*calls)++;
}

static void reaction_entry(unsigned p) {
    for (unsigned route = 0; route < 4; route++) {
        KiGame g;
        initialize(&g, p, route == 0 ? 0 : route == 1 ? 340 : 341);
        g.combat.vitals[p].danger = route == 3;
        KiActorCommands *other = &g.combat.commands[1 - p];
        other->state_dc = 3;
        other->stun_cooldown = 179;
        g.combat.commands[p].finish = 0;
        if (route) {
            g.combat.vitals[p].life_q8 = 256;
            g.combat.commands[p].previous_reaction = 16;
        } else {
            g.combat.players[p].active = 0;
        }
        unsigned calls = 0;
        KiCombatAiHintHooks ai = {.random = reaction_draw,
                                  .random_context = &calls,
                                  .reaction = ki_cpu_ai_hint_reaction,
                                  .effective_level = 13,
                                  .shared = &g.cpu_ai_state.hints};
        KiCombatHooks h = hooks(&g);
        h.ai_hints = &ai;
        KiInput input[2] = {{0}};
        (void)prepare_actor(&g.combat, &h, &g.simulation, input, p, 0, false);
        if (route) {
            assert(!other->state_dc && !other->stun_cooldown);
        } else {
            assert(other->state_dc == 3 && other->stun_cooldown == 179);
            finish_actor_combo(&g.combat, p);
            assert(!other->state_dc && !other->stun_cooldown);
        }
        KiCpuAiHint hint = g.combat.ai_actors[1 - p].hint;
        if (route == 1) {
            assert(!calls && !hint.category && !g.combat.commands[p].finish);
            continue;
        }
        assert(calls == 1 && hint.category == (route == 2 ? 39 : 40) && hint.delay == 70);
        assert(g.combat.players[p].reaction == 47 && g.combat.vitals[p].half_damage == 1);
        assert(g.combat.commands[p].finish == 1 && g.combat.commands[p].stun_cooldown == 180);
    }
}

typedef struct {
    uint32_t start;
    unsigned opcode, reads;
    bool missing;
} DangerBranch;

static bool branch_byte(void *u, uint32_t address, uint8_t *out) {
    DangerBranch *b = u;
    uint32_t next = (b->start + 8) & ~3u;
    ++b->reads;
    if (address == b->start || address == b->start + 1) {
        *out = address == b->start ? 0 : b->opcode;
    } else if (address >= next - 4 && address < next) {
        if (b->missing) {
            return false;
        }
        *out = 0x880a2000u >> (8 * (address - (next - 4)));
    } else {
        assert(address == next || address == next + 1 || address == 0x880a2000u ||
               address == 0x880a2001u);
        *out = (address & 1) ? 2 : 3;
    }
    return true;
}

static void danger_branch(unsigned p, unsigned opcode, unsigned ticks, unsigned alignment,
                          bool enter, bool missing) {
    DangerBranch b = {0x880a1000u + alignment, opcode, 0, missing};
    KiGame g;
    initialize(&g, p, ticks);
    g.combat.players[p].script = b.start;
    g.combat.players[p].timer_q8 = 0;
    g.combat.commands[p].finish = 0;
    g.combat.vitals[p].danger = 0;
    g.combat.finishing.type = 5;
    g.cpu_ai_state.reserved[8] = 5;
    g.cpu_ai_state.reserved[11] = enter ? 0 : 1;
    g.simulation.separation_distance_q8 = -1;
    g.simulation.fighters[p].script_rate = 208;
    KiCombatHooks h = hooks(&g);
    KiCombatVmReadContext reader = {branch_byte, &b};
    KiCombatVmResult result;
    advance_fighter_script_run(&g.combat, &h, &g.simulation, p, &(KiInput){0}, true, &reader,
                               &result);
    bool starts = opcode == 25 && enter;
    bool taken = starts || ticks >= (opcode == 25 ? 300u : 70u);
    assert(g.combat.vitals[p].danger == (starts ? 17u : 0u));
    assert(g.combat.vitals[p].danger_ticks == (starts ? 500u : ticks));
    uint32_t next = (b.start + 8) & ~3u;
    if (missing && taken) {
        assert(result.status == KI_COMBAT_VM_STOPPED && result.read_address == next - 4);
        assert(result.source_address == (opcode == 25 ? 0x88007278u : 0x88007364u));
        assert(vm_source_support_stop(result.source_address) && b.reads == 3);
        assert(g.combat.commands[p].finish == starts);
    } else {
        assert(result.status == KI_COMBAT_VM_RETURNED);
        assert(b.reads == (taken ? 8u : 4u));
        assert(g.combat.players[p].script == (taken ? 0x880a2000u : next) + 2);
        assert(g.combat.commands[p].finish == (opcode == 25 && taken));
    }
}

static void danger_widths(unsigned p) {
    static const struct {
        unsigned op, life, bar, timer, pc, offset;
    } cases[] = {{25, 65536, 256, 65536, 0x7228, 0x54},
                 {25, 0, 256, 65536, 0x7238, 0x8f},
                 {25, 0, 1, 65536, 0x7248, 0},
                 {25, 1, 256, 65536, 0x725c, 0x92},
                 {26, 65536, 256, 65536, 0x7348, 0x92}};

    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        KiGame g;
        initialize(&g, p, cases[i].timer);
        DangerBranch b = {0x880a1000u, cases[i].op, 0, false};
        g.combat.players[p].script = b.start;
        g.combat.players[p].timer_q8 = 0;
        g.combat.vitals[p].life_q8 = cases[i].life;
        g.combat.vitals[p].second_bar = cases[i].bar;
        KiCombatVmReadContext reader = {branch_byte, &b};
        KiCombatVmResult result;
        advance_fighter_script_run(&g.combat, NULL, &g.simulation, p, &(KiInput){0}, true, &reader,
                                   &result);
        assert(b.reads == 2 && result.status == KI_COMBAT_VM_STOPPED);
        assert(result.source_address == 0x88000000u + cases[i].pc);
        assert(result.read_address ==
               (cases[i].offset ? 0x8808bc00u + 256 * p + cases[i].offset : 0x88089f12u));
        assert(vm_source_support_stop(result.source_address) && result.local_cursor == b.start);
    }
}

static void danger_branches(unsigned p) {
    static const unsigned timers[] = {0, 69, 70, 299, 300, 65535};
    for (unsigned op = 26; op >= 25; --op) {
        for (unsigned i = 0; i < sizeof timers / sizeof *timers; ++i) {
            for (unsigned flags = 0; flags < 8; ++flags) {
                danger_branch(p, op, timers[i], flags & 2, flags & 1, flags & 4);
            }
        }
    }
}

int main(int argc, char **argv) {
    assert(argc == 1 || argc == 2);
    if (argc == 2) {
        recovery_table(argv[1]);
    }
    for (unsigned p = 0; p < 2; ++p) {
        danger_widths(p);
        danger_branches(p);
        reaction_entry(p);
        timer_boundaries(p);
        qualification(p);
        pressed_projection(p);
        mash(p);
        actual_snapshot(p);
        actual_round_snapshot(p);
        boss_clear(p);
        defeat_gate(p);
        defeat_writers(p);
    }
    round_lifecycle();
    first_bar_actor_order();
    codec_suffix();
    puts("conditioned actual timer/expiry widths/pressed/locks/response/codec/restored checks "
         "passed");
    return 0;
}
