/* Explicit conditioned raw VM sound borrows; source corpus, no device/Count. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <stdio.h>

typedef struct {
    char tag;
    uint32_t x[5];
} Event;

typedef struct {
    KiGame *g;
    uint8_t *image;
    unsigned op, p, character, operand, gates[3], flag, draw, deny, occ, random_ok;
    unsigned stop, missing, local, draws, n, pos, seen, reads, randoms, consumes, audios, operands,
        tail;
    uint32_t last_half, shared, expected_shared;
    bool operand_second, pending_direct, fail_second;
    KiCharacterSoundCallRequest request;
    Event events[1000];
    KiCharacterSoundCallContext leaf;
    KiCharacterSoundCallResult result;
} Context;

static Event pop(Context *c, char tag) {
    assert(c->shared == c->expected_shared);
    assert(c->pos < c->n);
    Event e = c->events[c->pos++];
    assert(e.tag == tag);
    return e;
}

static bool denied(Context *c, uint32_t pc) {
    return pc == c->deny && ++c->seen == c->occ;
}

static uint32_t readword(Context *c, uint32_t a, unsigned w) {
    assert(a >= 0x88000000 && a + w <= 0x88800000);
    uint32_t v = 0;
    for (unsigned i = 0; i < w; ++i) {
        v |= (uint32_t)c->image[a - 0x88000000 + i] << (8 * i);
    }
    return v;
}

static bool data(Context *c, uint32_t a, unsigned w, uint32_t *out) {
    Event e = pop(c, 'r');
    assert(e.x[1] == a && e.x[2] == w);
    ++c->reads;
    if (denied(c, e.x[0])) {
        *out = 0xdeadbeef;
        return false;
    }
    *out = readword(c, a, w);
    return true;
}

static bool read32(void *v, uint32_t a, uint32_t *out) {
    return data(v, a, 4, out);
}

static bool read16(void *v, uint32_t a, uint16_t *out) {
    Context *c = v;
    uint32_t x;
    if (!data(c, a, 2, &x)) {
        *out = 0xffff;
        return false;
    }
    *out = (uint16_t)x;
    c->last_half = x;
    return true;
}

static bool random_checked(void *v, uint32_t *out) {
    Context *c = v;
    Event e = pop(c, 'n');
    assert(e.x[0] == 0x88003ddc);
    ++c->randoms;
    if (!c->random_ok) {
        *out = 0xdeadbeef;
        return false;
    }
    ++c->draws;
    c->shared = c->expected_shared = c->draw;
    *out = c->draw;
    return true;
}

static bool prefix(void *v, KiCombatSoundPrefix field, unsigned slot, uint8_t *out) {
    Context *c = v;
    Event e = pop(c, 'r');
    uint32_t pc, a;
    uint8_t value;
    if (field == KI_SOUND_PREFIX_9F10) {
        pc = 0x88007664;
        a = 0x88089f10;
        value = (uint8_t)c->flag;
        assert(slot == c->p);
    } else if (field == KI_SOUND_PREFIX_ACTOR_E4) {
        pc = 0x88007670;
        a = 0x8808bce4 + slot * 256;
        value = 0xa5;
        assert(slot == c->p);
    } else if (field == KI_SOUND_PREFIX_DEAD_BE00) {
        pc = 0x880076a4;
        a = 0x8808be00;
        value = 0x18;
        assert(c->op == 48 && c->p == 1 && slot == 2);
    } else {
        assert(field == KI_SOUND_PREFIX_FIGHTER_00);
        a = 0x8808bc00 + slot * 256;
        value = (uint8_t)c->character;
        pc = c->op == 48 ? (c->p ? 0x880076a8 : 0x880076a4) : 0x88007678;
        assert(slot == (c->op == 48 ? 1 - c->p : c->p));
    }
    assert(e.x[0] == pc && e.x[1] == a && e.x[2] == 1 && !e.x[3]);
    ++c->reads;
    if (denied(c, pc)) {
        *out = 255;
        return false;
    }
    *out = value;
    return true;
}

static bool gate(void *v, KiCharacterSoundGate gate, uint8_t *out) {
    Context *c = v;
    if (c->pending_direct) {
        Event d = pop(c, 'd');
        assert(d.x[0] == 0x88003e08 &&
               d.x[1] == c->last_half + (c->request.source_a1 ? 2000u : 0u) &&
               d.x[2] == c->request.source_a1 && d.x[3] == c->request.return_pc);
        c->pending_direct = false;
    }
    static const uint32_t pcs[] = {0x88003e18, 0x88003e28, 0x88003e38},
                          as[] = {0x8808622b, 0x8808f5e2, 0x88086244};
    assert(gate <= KI_SOUND_GATE_6244);
    Event e = pop(c, 'r');
    assert(e.x[0] == pcs[gate] && e.x[1] == as[gate] && e.x[2] == 1 && !e.x[3]);
    ++c->reads;
    if (denied(c, e.x[0])) {
        *out = 255;
        return false;
    }
    *out =
        gate == KI_SOUND_GATE_622B ? c->g->combat.announcer.suppression : (uint8_t)c->gates[gate];
    return true;
}

static KiCharacterSoundCallResult consume(void *v, const KiCharacterSoundCallRequest *q) {
    Context *c = v;
    ++c->consumes;
    c->request = *q;
    Event e = pop(c, q->kind == KI_SOUND_CALL_SELECTOR ? 's' : 'd');
    assert(q->physical_slot == c->p &&
           q->source_jal == (c->op == 44 || c->op == 63 ? 0x8800767cu
                             : c->op == 48              ? 0x880076b4u
                             : c->op == 51 ? (c->consumes == 1 ? 0x88007814u : 0x88007834u)
                                           : 0x880076ecu));
    if (q->kind == KI_SOUND_CALL_SELECTOR) {
        assert(e.x[0] == 0x88003d7c && e.x[1] == q->original_character && e.x[2] == q->command &&
               e.x[3] == q->source_a1 && e.x[4] == q->return_pc);
        c->pending_direct = true;
    } else {
        assert(e.x[0] == 0x88003e08 && e.x[1] == q->command && e.x[2] == q->source_a1 &&
               e.x[3] == q->return_pc);
    }
    KiCharacterSoundCallResult r = ki_character_sound_call_checked(&c->leaf, q);
    if (r.status != KI_SOUND_CALL_STOPPED) {
        Event t = pop(c, 't');
        assert(t.x[0] == 0x88003f5c && t.x[1] == q->return_pc && t.x[2] == q->source_a1 &&
               r.source_pc == 0x88003f5c);
        c->pending_direct = false;
    } else if (r.source_pc == 0x88003e44) {
        Event u = pop(c, 'u');
        assert(u.x[0] == 0x88003e44);
    }
    return r;
}

static bool byte(void *v, uint32_t a, uint8_t *out) {
    Context *c = v;
    if (a == 0x88020000 || a == 0x88020001) {
        assert(c->pos == 0);
        *out = a == 0x88020000 ? 0 : (uint8_t)c->op;
        return true;
    }
    if (a == 0x88020002) {
        assert(c->g->combat.announcer.suppression == c->gates[0]);
        Event e = pop(c, 'r');
        assert(e.x[1] == a && e.x[2] == 2 && !e.x[3]);
        ++c->operands;
        assert(!c->operand_second);
        if (denied(c, e.x[0])) {
            *out = 255;
            return false;
        }
        c->operand_second = true;
        *out = (uint8_t)c->operand;
        return true;
    }
    if (a == 0x88020003) {
        assert(c->operand_second);
        if (c->fail_second) {
            *out = 255;
            return false;
        }
        c->operand_second = false;
        *out = (uint8_t)(c->operand >> 8);
        return true;
    }
    if (a == 0x88020004 || a == 0x88020005) {
        if (c->pos < c->n) {
            Event w = pop(c, 'w');
            assert(c->op == 51 && w.x[0] == 0x88007844 && w.x[1] == 0x8808622b && w.x[2] == 1 &&
                   w.x[3] == 70 && c->g->combat.announcer.suppression == 70);
        }
        assert(c->pos == c->n);
        ++c->tail;
        *out = a == 0x88020004 ? 7 : 1;
        return true;
    }
    *out = 255;
    return false;
}

static void audio(void *v, const KiSoundEvent *e) {
    Context *c = v;
    (void)e;
    ++c->audios;
    assert(0 && "checked admitted route is silent/suppressed, no audible event");
}

static void initialize(KiGame *g, unsigned p, unsigned suppression) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    g->combat.round_ticks = 33;
    g->combat.announcer.music_flags = 15;
    g->combat.announcer.suppression = (uint8_t)suppression;
    for (unsigned i = 0; i < 2; ++i) {
        g->simulation.fighters[i].script_rate = 256;
        g->simulation.fighters[i].motion_controls = false;
        g->simulation.fighters[i].combat_lock = true;
        g->simulation.fighters[i].elevation_q8 = g->simulation.fighters[i].shadow_height_q8 = 5000;
        g->simulation.fighters[i].velocity_y_q8 = g->simulation.fighters[i].gravity = 0;
        g->combat.players[i] = (KiCombatState){.script = 0x88020004, .timer_q8 = 65536, .flags = 4};
    }
    g->combat.players[p] = (KiCombatState){.script = 0x88020000,
                                           .timer_q8 = 0,
                                           .active = 1,
                                           .age = 10,
                                           .frame = 17,
                                           .group = 28,
                                           .hurt = 19,
                                           .flags = 4};
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n == 94912 && ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static void restore(const KiGame *a, KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n == 94912 && ki_game_load(b, x, n));
    same(a, b);
}

static KiCombatVmResult run(Context *c, bool sink) {
    KiCombatSoundCalls bundle = {.read_prefix8 = prefix,
                                 .prefix_context = c,
                                 .consume = consume,
                                 .consume_context = c,
                                 .result = &c->result};
    KiCombatHooks h = {.sound_calls = &bundle, .sound = sink ? audio : NULL, .sound_context = c};
    KiCombatVmReadContext reader = {byte, c};
    KiCombatVmResult d;
    KiInput in = {0};
    advance_fighter_script_run(&c->g->combat, &h, &c->g->simulation, c->p, &in, true, &reader, &d);
    return d;
}

static void corpus(uint8_t *image, const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    unsigned n = 0;
    Context c = {0};
    char tag;
    while (fscanf(f, " %c", &tag) == 1) {
        assert(tag == 'C');
        unsigned expected_draws;
        assert(fscanf(f, "%x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x", &c.op, &c.p,
                      &c.character, &c.operand, &c.gates[0], &c.gates[1], &c.gates[2], &c.flag,
                      &c.draw, &c.deny, &c.occ, &c.random_ok, &c.stop, &c.missing, &c.local,
                      &expected_draws, &c.n) == 17);
        assert(c.n < 1000);
        for (unsigned i = 0; i < c.n; ++i) {
            Event *e = &c.events[i];
            assert(fscanf(f, " %c %x %x %x %x %x", &e->tag, &e->x[0], &e->x[1], &e->x[2], &e->x[3],
                          &e->x[4]) == 6);
        }
        KiGame g, pre, expected, restored;
        initialize(&g, c.p, c.gates[0]);
        pre = expected = g;
        c.g = &g;
        c.image = image;
        c.pos = c.seen = c.reads = c.randoms = c.draws = c.consumes = c.audios = c.operands =
            c.tail = 0;
        c.operand_second = c.pending_direct = false;
        c.shared = c.expected_shared = 0x12345678;
        c.leaf = (KiCharacterSoundCallContext){read32, read16, &c, random_checked, &c, gate, &c};
        KiCombatVmResult d = run(&c, n & 1);
        ++expected.combat.players[c.p].age;
        assert(c.pos == c.n && c.draws == expected_draws && !c.audios &&
               c.result.selector.successful_draws == expected_draws &&
               c.shared == (expected_draws ? c.draw : 0x12345678u));
        if (c.stop) {
            expected.combat.players[c.p].error = c.stop;
            assert(d.status == KI_COMBAT_VM_STOPPED && d.source_address == c.stop &&
                   d.read_address == c.missing && d.local_cursor == c.local &&
                   d.stored_script == 0x88020000 && vm_source_support_stop(c.stop));
            assert(c.result.status == KI_SOUND_CALL_STOPPED);
            unsigned reads = c.reads, draws = c.draws, calls = c.consumes, operands = c.operands;
            KiGame stopped = g;
            KiCombatVmResult retry = run(&c, true);
            assert(retry.status == KI_COMBAT_VM_LATCHED && c.reads == reads && c.draws == draws &&
                   c.consumes == calls && c.operands == operands);
            same(&g, &stopped);
        } else {
            expected.combat.players[c.p].script = 0x88020006;
            expected.combat.players[c.p].frame = 7;
            expected.combat.players[c.p].timer_q8 = 0;
            if (c.op == 51) {
                expected.combat.announcer.suppression = 70;
            }
            assert(d.status == KI_COMBAT_VM_RETURNED && d.local_cursor == 0x88020006 &&
                   d.stored_script == 0x88020006 && c.tail == 2);
            assert(c.result.status != KI_SOUND_CALL_STOPPED);
        }
        same(&g, &expected);
        restore(&g, &restored);
        same(&restored, &expected);
        if (n % 31 == 0) {
            restore(&pre, &restored);
            Context rebound = c;
            rebound.g = &restored;
            rebound.pos = rebound.seen = rebound.reads = rebound.randoms = rebound.draws =
                rebound.consumes = rebound.audios = rebound.operands = rebound.tail = 0;
            rebound.operand_second = rebound.pending_direct = false;
            rebound.shared = rebound.expected_shared = 0x12345678;
            rebound.leaf = (KiCharacterSoundCallContext){read32,   read16, &rebound, random_checked,
                                                         &rebound, gate,   &rebound};
            KiCombatVmResult rd = run(&rebound, false);
            assert(rd.status == d.status && rd.source_address == d.source_address &&
                   rebound.draws == expected_draws);
            same(&restored, &expected);
        }
        ++n;
    }
    assert(feof(f) && !ferror(f) && !fclose(f) && n == 1277);
    puts("SHARED_SOUND 1277original_word goldens bothslots "
         "prefix/deadBE00/atomicoperands/sharedcount1/fresh51/70late/U32gates/3E44/poison/latch/"
         "fullcodec/rebind PASS");
}

static KiCharacterSoundCallResult invalid_return(void *v, const KiCharacterSoundCallRequest *q) {
    (void)v;
    assert(q->kind == KI_SOUND_CALL_DIRECT);
    return (KiCharacterSoundCallResult){.status = KI_SOUND_CALL_RETURNED_SUPPRESSED,
                                        .source_pc = 0x88003e08};
}

static void dependencies(void) {
    for (unsigned p = 0; p < 2; ++p) {
        KiGame g, expected;
        initialize(&g, p, 0);
        expected = g;
        Context c = {.g = &g, .op = 44, .p = p};
        c.n = 1;
        c.events[0] = (Event){'r', {0x88007664, 0x88089f10, 1, 0, 0}};
        KiCombatSoundCalls b = {.result = &c.result};
        KiCombatHooks h = {.sound_calls = &b};
        KiCombatVmReadContext rd = {byte, &c};
        KiCombatVmResult d;
        KiInput in = {0};
        advance_fighter_script_run(&g.combat, &h, &g.simulation, p, &in, true, &rd, &d);
        ++expected.combat.players[p].age;
        expected.combat.players[p].error = 0x88007664;
        assert(d.source_address == 0x88007664 && d.local_cursor == p && !c.pos);
        same(&g, &expected);
        /* Missing consume is a reached call stop after the direct operand, never fallback. */
        initialize(&g, p, 0);
        expected = g;
        c = (Context){.g = &g, .op = 45, .p = p, .operand = 65535, .n = 1};
        c.events[0] = (Event){'r', {0x880076e4, 0x88020002, 2, 0, 0}};
        b = (KiCombatSoundCalls){.result = &c.result};
        h = (KiCombatHooks){.sound_calls = &b, .sound = audio, .sound_context = &c};
        rd = (KiCombatVmReadContext){byte, &c};
        advance_fighter_script_run(&g.combat, &h, &g.simulation, p, &in, true, &rd, &d);
        ++expected.combat.players[p].age;
        expected.combat.players[p].error = 0x880076ec;
        assert(d.source_address == 0x880076ec && d.local_cursor == 0x88020000 && c.pos == 1 &&
               c.operands == 1 && !c.audios);
        same(&g, &expected);
        initialize(&g, p, 0);
        expected = g;
        c = (Context){.g = &g, .op = 45, .p = p, .operand = 65535, .n = 1, .fail_second = true};
        c.events[0] = (Event){'r', {0x880076e4, 0x88020002, 2, 0, 0}};
        b = (KiCombatSoundCalls){.consume = consume, .consume_context = &c, .result = &c.result};
        h = (KiCombatHooks){.sound_calls = &b};
        rd = (KiCombatVmReadContext){byte, &c};
        advance_fighter_script_run(&g.combat, &h, &g.simulation, p, &in, true, &rd, &d);
        ++expected.combat.players[p].age;
        expected.combat.players[p].error = 0x880076e4;
        assert(d.source_address == 0x880076e4 && d.read_address == 0x88020003 &&
               d.local_cursor == 0x88020000 && !c.consumes);
        same(&g, &expected);
        initialize(&g, p, 0);
        expected = g;
        c = (Context){.g = &g, .op = 45, .p = p, .operand = 65535, .n = 1};
        c.events[0] = (Event){'r', {0x880076e4, 0x88020002, 2, 0, 0}};
        b = (KiCombatSoundCalls){.consume = invalid_return, .result = &c.result};
        h = (KiCombatHooks){.sound_calls = &b};
        rd = (KiCombatVmReadContext){byte, &c};
        advance_fighter_script_run(&g.combat, &h, &g.simulation, p, &in, true, &rd, &d);
        ++expected.combat.players[p].age;
        expected.combat.players[p].error = 0x880076ec;
        assert(d.source_address == 0x880076ec && d.local_cursor == 0x88020000 &&
               c.result.status == KI_SOUND_CALL_STOPPED &&
               c.result.stop == KI_SOUND_CALL_BAD_CONTEXT);
        same(&g, &expected);
    }
    puts("SHARED_SOUND missing prefix/consume/reached-only/atomicsecondbyte/selected-not-returned "
         "nofallback PASS");
}

static unsigned calls_sound, calls_gate;

static void count_audio(void *v, const KiSoundEvent *e) {
    unsigned *n = v;
    assert(e);
    ++*n;
}

static bool forbidden_prefix(void *v, KiCombatSoundPrefix f, unsigned p, uint8_t *out) {
    (void)v;
    (void)f;
    (void)p;
    (void)out;
    assert(0 && "legacy/direct must not read prefix");
    return false;
}

static uint32_t actual_direct(unsigned *character) {
    for (unsigned c = 0; c < KI_CHARACTER_COUNT; ++c) {
        for (unsigned i = 0; i + 6 < script_size[c]; ++i) {
            if (script_data[c][i] == 0 && script_data[c][i + 1] == 45 && script_data[c][i + 4]) {
                *character = c;
                return script_base[c] + i;
            }
        }
    }
    assert(0);
    return 0;
}

static bool zero_gate(void *v, KiCharacterSoundGate gate, uint8_t *out) {
    KiGame *g = v;
    assert(gate <= KI_SOUND_GATE_6244);
    ++calls_gate;
    *out = gate == KI_SOUND_GATE_622B ? g->combat.announcer.suppression : 0;
    return true;
}

static KiCharacterSoundCallResult outer_consume(void *v, const KiCharacterSoundCallRequest *q) {
    KiGame *g = v;
    assert(q->kind == KI_SOUND_CALL_DIRECT);
    ++calls_sound;
    KiCharacterSoundCallContext c = {.read_gate8 = zero_gate, .gate_context = g};
    return ki_character_sound_call_checked(&c, q);
}

static void legacy_checks(void) {
    for (unsigned p = 0; p < 2; ++p) {
        unsigned ch;
        uint32_t pc = actual_direct(&ch);
        KiGame g, old;
        initialize(&g, p, 0);
        g.simulation.fighters[p].character = ch;
        g.simulation.prior_fighters[p].character = ch;
        g.hud.players[p].character = ch;
        g.combat.players[p].script = pc;
        old = g;
        unsigned a = 0, b = 0;
        KiCombatSoundCalls bundle = {.read_prefix8 = forbidden_prefix};
        KiCombatHooks newer = {.sound_calls = &bundle, .sound = count_audio, .sound_context = &a},
                      prior = {.sound = count_audio, .sound_context = &b};
        KiInput in = {0};
        advance_fighter_script(&g.combat, &newer, &g.simulation, p, &in);
        advance_fighter_script(&old.combat, &prior, &old.simulation, p, &in);
        same(&g, &old);
        assert(a == b && a > 0);
        initialize(&g, p, 0);
        g.simulation.fighters[p].character = ch;
        g.simulation.prior_fighters[p].character = ch;
        g.hud.players[p].character = ch;
        g.combat.players[p].script = pc;
        old = g;
        newer.sound_calls = NULL;
        KiCombatVmResult d1, d2;
        advance_fighter_script_run(&g.combat, &newer, &g.simulation, p, &in, true, NULL, &d1);
        advance_fighter_script_run(&old.combat, &prior, &old.simulation, p, &in, true, NULL, &d2);
        same(&g, &old);
        assert(d1.status == d2.status && d1.local_cursor == d2.local_cursor);
    }
    puts("SHARED_SOUND legacybundle ignored/sourceNULLbundle unchanged actualcompiledscript PASS");
}

static uint32_t never_random(void *v) {
    (void)v;
    assert(0 && "direct sound never draws");
    return 0;
}

static bool never_byte(void *v, uint32_t a, uint8_t *out) {
    (void)v;
    (void)a;
    (void)out;
    assert(0);
    return false;
}

static void never_order(void *v, unsigned p, unsigned n) {
    (void)v;
    (void)p;
    (void)n;
    assert(0 && "no painter mutation in sound call");
}

static void outer(void) {
    for (unsigned p = 0; p < 2; ++p) {
        unsigned ch;
        uint32_t pc = actual_direct(&ch);
        KiGame g;
        initialize(&g, p, 0);
        g.simulation.fighters[p].character = ch;
        g.simulation.prior_fighters[p].character = ch;
        g.hud.players[p].character = ch;
        g.combat.players[p].script = pc;
        g.simulation.fighters[p].velocity_y_q8 = 16;
        g.simulation.fighters[p].motion_rate = 256;
        KiCharacterSoundCallResult result;
        KiCombatSoundCalls bundle = {.read_prefix8 = forbidden_prefix,
                                     .consume = outer_consume,
                                     .consume_context = &g,
                                     .result = &result};
        KiCombatRawActorHooks raw = {.slots = 3, .frame_clock = 0xbeef};
        KiCombatAiHintHooks ai = {.shared = &g.cpu_ai_state.hints,
                                  .random = never_random,
                                  .action = ki_cpu_ai_hint_action_to,
                                  .opcode60 = ki_cpu_ai_hint_opcode60,
                                  .read_byte = never_byte};
        KiCombatHooks h = {
            .sound_calls = &bundle, .raw_actors = &raw, .ai_hints = &ai, .order = never_order};
        KiInput in[2] = {{0}, {0}};
        unsigned tick = g.simulation.tick, age = g.combat.players[p].age;
        int before_height = g.simulation.fighters[p].elevation_q8;
        unsigned next_age = g.combat.players[1].age;
        calls_sound = calls_gate = 0;
        assert(!ki_combat_simulate_state_raw_actors(&g.combat, &h, &g.simulation, in));
        assert(calls_sound == 1 && calls_gate >= 2 && result.source_pc == 0x88003e44 &&
               g.combat.players[p].error == 0x88003e44 &&
               raw.results[p].source_address == 0x88003e44 &&
               raw.results[p].vm_error == 0x88003e44 && raw.results[p].vm_calls == 1);
        assert(g.simulation.tick == tick && g.combat.players[p].age == age + 1 &&
               g.simulation.fighters[p].elevation_q8 == before_height + 16);
        if (!p) {
            assert(g.combat.players[1].age == next_age);
        }
        KiGame stopped = g, restored;
        unsigned saved_calls = calls_sound, saved_reads = calls_gate;
        assert(!ki_combat_simulate_state_raw_actors(&g.combat, &h, &g.simulation, in));
        assert(calls_sound == saved_calls && calls_gate == saved_reads &&
               raw.results[p].source_address == 0x88003e44);
        if (!p) {
            KiGame expected_retry = stopped;
            expected_retry.simulation.prior_fighters[0] = stopped.simulation.fighters[0];
            expected_retry.simulation.prior_fighters[1] = stopped.simulation.fighters[1];
            expected_retry.simulation.prior_gap =
                stopped.simulation.fighters[1].x_q8 - stopped.simulation.fighters[0].x_q8;
            ki_simulation_axis(&expected_retry.simulation);
            same(&g, &expected_retry);
        } else { /* Slot0 precedes a slot1 stop on a new attempt; caller must restore whole
                    pre-tick. */
            assert(g.simulation.fighters[p].elevation_q8 ==
                       stopped.simulation.fighters[p].elevation_q8 &&
                   g.combat.players[p].age == stopped.combat.players[p].age);
        }
        restore(&stopped, &restored);
        h.sound_calls = &bundle;
        bundle.consume_context = &restored;
        assert(
            !ki_combat_simulate_state_raw_actors(&restored.combat, &h, &restored.simulation, in));
        assert(calls_sound == saved_calls && calls_gate == saved_reads &&
               restored.combat.players[p].error == 0x88003e44);
    }
    puts("SHARED_SOUND actualrawactor 3E44 "
         "preciseSTOP/no-nextactor/no-finalize/latch-before-selectedphysics/codec PASS");
}

/* Malformed opt-in callback metadata must use a known call stop, so the
 * containing raw actor can latch before selected lifecycle/vertical work. */
static KiCharacterSoundCallResult invalid_stop_metadata(void *v,
                                                        const KiCharacterSoundCallRequest *q) {
    (void)v;
    assert(q->kind == KI_SOUND_CALL_DIRECT);
    ++calls_sound;
    return (KiCharacterSoundCallResult){.status = KI_SOUND_CALL_STOPPED,
                                        .stop = KI_SOUND_CALL_GATE,
                                        .source_pc = 0x1234,
                                        .read_address = 0x8808f5e2,
                                        .read_width = 1};
}

static void malformed_stop(void) {
    for (unsigned p = 0; p < 2; ++p) {
        unsigned ch;
        uint32_t pc = actual_direct(&ch);
        KiGame g;
        initialize(&g, p, 0);
        g.simulation.fighters[p].character = ch;
        g.simulation.prior_fighters[p].character = ch;
        g.hud.players[p].character = ch;
        g.combat.players[p].script = pc;
        g.simulation.fighters[p].velocity_y_q8 = 16;
        g.simulation.fighters[p].motion_rate = 256;
        KiCharacterSoundCallResult result;
        KiCombatSoundCalls bundle = {
            .read_prefix8 = forbidden_prefix, .consume = invalid_stop_metadata, .result = &result};
        KiCombatRawActorHooks raw = {.slots = 3, .frame_clock = 0xbeef};
        KiCombatAiHintHooks ai = {.shared = &g.cpu_ai_state.hints,
                                  .random = never_random,
                                  .action = ki_cpu_ai_hint_action_to,
                                  .opcode60 = ki_cpu_ai_hint_opcode60,
                                  .read_byte = never_byte};
        KiCombatHooks h = {
            .sound_calls = &bundle, .raw_actors = &raw, .ai_hints = &ai, .order = never_order};
        KiInput in[2] = {{0}, {0}};
        int height = g.simulation.fighters[p].elevation_q8;
        unsigned age = g.combat.players[p].age, tick = g.simulation.tick;
        calls_sound = 0;
        assert(!ki_combat_simulate_state_raw_actors(&g.combat, &h, &g.simulation, in));
        int stopped_height = g.simulation.fighters[p].elevation_q8;
        uint32_t error = g.combat.players[p].error;
        assert(!ki_combat_simulate_state_raw_actors(&g.combat, &h, &g.simulation, in));
        printf("SHARED_SOUND malformed_stop slot=%u error=%08x heights=%d/%d/%d calls=%u\n", p,
               error, height, stopped_height, g.simulation.fighters[p].elevation_q8, calls_sound);
        fflush(stdout);
        assert(error == 0x880076ecu && result.status == KI_SOUND_CALL_STOPPED &&
               result.stop == KI_SOUND_CALL_BAD_CONTEXT && result.source_pc == 0x880076ecu &&
               !result.read_address && !result.read_width);
        assert(stopped_height == height + 16 &&
               g.simulation.fighters[p].elevation_q8 == stopped_height &&
               g.combat.players[p].age == age + 1 && calls_sound == 1 &&
               g.simulation.tick == tick && raw.results[p].source_address == 0x880076ecu);
    }
    puts("SHARED_SOUND malformedcallback preciseJAL/selectedretry_latched bothslots PASS");
}

static void leaf_null(void) {
    KiCharacterSoundCallRequest q = {.kind = KI_SOUND_CALL_SELECTOR};
    KiCharacterSoundCallResult r = ki_character_sound_call_checked(NULL, &q);
    assert(r.status == KI_SOUND_CALL_RETURNED_SILENT && r.source_pc == 0x88003f5c);
    q.kind = KI_SOUND_CALL_DIRECT;
    r = ki_character_sound_call_checked(NULL, &q);
    assert(r.status == KI_SOUND_CALL_STOPPED && r.source_pc == 0x88003e28 &&
           r.read_address == 0x8808f5e2 && r.read_width == 1);
    q.command = 4000;
    r = ki_character_sound_call_checked(NULL, &q);
    assert(r.source_pc == 0x88003e18 && r.read_address == 0x8808622b);
    q.kind = KI_SOUND_CALL_SELECTOR;
    q.command = 1;
    r = ki_character_sound_call_checked(NULL, &q);
    assert(r.source_pc == 0x88003d94);
    q.command = 65536;
    r = ki_character_sound_call_checked(NULL, &q);
    assert(r.stop == KI_SOUND_CALL_BAD_CONTEXT);
    puts("SHARED_SOUND NULL/reached-only selectorzero versus directzero/width domain PASS");
}

int main(int argc, char **argv) {
    assert(argc == 3);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    uint8_t *image = malloc(0x800000);
    assert(image && fread(image, 1, 0x800000, f) == 0x800000 && fgetc(f) == EOF && !fclose(f));
    corpus(image, argv[2]);
    dependencies();
    legacy_checks();
    outer();
    malformed_stop();
    leaf_null();
    free(image);
    puts("SHARED_SOUND_VM_PASS");
    return 0;
}
