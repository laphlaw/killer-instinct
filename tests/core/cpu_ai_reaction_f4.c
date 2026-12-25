/* Canonical F4 owner/producers/codec, conditioned original source contexts.
 * CLI: effects-bank input v66-stream prefix-corpus. No collision acceptance. */
#include "checkpoint_version.h"
#include "core/game/game.h"
#include "core/ai/cpu_ai_data.h"
#include "core/combat/combat.c"
#include <stdio.h>
#include <stdlib.h>

enum { WIRE = 94912, OLD_WIRE = 94548, OWNER = OLD_WIRE };

static uint32_t le32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(value >> (i * 8));
    }
}

static void repair(uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 16; i < n; ++i) {
        h = (h ^ p[i]) * 16777619u;
    }
    put32(p + 12, h);
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[WIRE], y[WIRE];
    assert(ki_game_save(a, x, sizeof x) == WIRE);
    assert(ki_game_save(b, y, sizeof y) == WIRE && !memcmp(x, y, sizeof x));
}

static void rejected(KiGame *g, const uint8_t *data, size_t n) {
    KiGame before = *g;
    assert(!ki_game_load(g, data, n) && !memcmp(g, &before, sizeof *g));
}

static void initialize(KiGame *g, unsigned p, unsigned character) {
    assert(ki_game_reset_players(g, p ? KI_CHARACTER_COMBO : character,
                                 p ? character : KI_CHARACTER_COMBO, 0));
    ki_cpu_ai_hints_initialize(&g->cpu_ai_state.hints, 50);
    g->simulation.fighters[p].script_rate = 208; /* Explicit source625D=0 rate. */
    g->combat.announcer.music_flags = 15;
    g->simulation.fighters[p].motion_controls = false;
    g->simulation.fighters[p].combat_lock = true;
    g->simulation.fighters[p].velocity_y_q8 = g->simulation.fighters[p].gravity = 0;
    g->combat.players[p] = (KiCombatState){
        .active = 1, .script = 0x8806cb3cu, .flags = 2, .group = 28, .frame = 3, .timer_q8 = 65536};
}

static void codec(const char *prior) {
    KiGame g, resumed, other;
    initialize(&g, 0, KI_CHARACTER_SABREWULF);
    initialize(&other, 1, KI_CHARACTER_SABREWULF);
    other.combat.reaction_ticks[0] = 73;
    other.combat.reaction_ticks[1] = 91;
    KiGame untouched = other;
    uint8_t data[WIRE], bad[WIRE], saved[WIRE];
    assert(ki_game_save(&g, NULL, 0) == WIRE);
    for (unsigned v = 0; v < 256; ++v) {
        g.combat.reaction_ticks[0] = (uint8_t)v;
        g.combat.reaction_ticks[1] = (uint8_t)(255 - v);
        assert(ki_game_save(&g, data, sizeof data) == WIRE &&
               le32(data + 4) == CHECKPOINT_VERSION && le32(data + 8) == WIRE);
        assert(le32(data + OWNER) == v && le32(data + OWNER + 4) == 255 - v);
        assert(ki_game_load(&resumed, data, sizeof data));
        same(&g, &resumed);
        same(&other, &untouched);
    }
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned byte = 1; byte < 4; ++byte) {
            memcpy(bad, data, WIRE);
            put32(bad + OWNER + p * 4, 1u << (byte * 8));
            repair(bad, WIRE);
            rejected(&resumed, bad, WIRE);
        }
    }
    memcpy(bad, data, WIRE);
    put32(bad + 4, 66);
    rejected(&resumed, bad, WIRE);
    memcpy(bad, data, WIRE);
    bad[OWNER] ^= 1;
    rejected(&resumed, bad, WIRE);
    rejected(&resumed, NULL, WIRE);
    rejected(&resumed, data, WIRE - 1);
    memset(bad, 0xa5, sizeof bad);
    assert(!ki_game_save(&g, bad, WIRE - 1));
    for (unsigned i = 0; i < WIRE; ++i) {
        assert(bad[i] == 0xa5);
    }
    FILE *f = fopen(prior, "rb");
    assert(f);
    uint8_t old[OLD_WIRE];
    unsigned states = 0;
    while (fread(old, 1, sizeof old, f) == sizeof old) {
        assert(le32(old + 4) == 66 && le32(old + 8) == OLD_WIRE);
        memcpy(data, old, OLD_WIRE);
        memset(data + OLD_WIRE, 0, WIRE - OLD_WIRE);
        put32(data + 4, CHECKPOINT_VERSION);
        put32(data + 8, WIRE);
        put32(data + OWNER, (states + 128) & 255);
        put32(data + OWNER + 4, (states + 255) & 255);
        repair(data, WIRE);
        assert(ki_game_load(&resumed, data, WIRE) && ki_game_save(&resumed, saved, WIRE) == WIRE);
        assert(!memcmp(saved + 16, old + 16, OLD_WIRE - 16) && !memcmp(saved, data, WIRE));
        ++states;
    }
    assert(feof(f) && !ferror(f) && fclose(f) == 0 && states == 4);
    for (unsigned p = 0; p < 2; ++p) {
        assert(ki_game_reset_players(&resumed, p, 1 - p, p));
        assert(!resumed.combat.reaction_ticks[0] && !resumed.combat.reaction_ticks[1]);
    }
    ki_game_reset(&resumed);
    assert(!resumed.combat.reaction_ticks[0] && !resumed.combat.reaction_ticks[1]);
}

static uint32_t random_draw(void *p) {
    (void)p;
    assert(0 && "no prefix RNG");
    return 0;
}

static void order(void *u, unsigned p, unsigned front) {
    (void)u;
    (void)p;
    (void)front;
    assert(0 && "no prefix painter");
}

static KiCombatHooks hooks(KiGame *g, unsigned p, KiCombatAiHintHooks *ai,
                           KiCombatRawActorHooks *raw) {
    *ai = (KiCombatAiHintHooks){.shared = &g->cpu_ai_state.hints,
                                .random = random_draw,
                                .action = ki_cpu_ai_hint_action_to,
                                .opcode60 = ki_cpu_ai_hint_opcode60,
                                .read_byte = ki_cpu_ai_data_read_byte};
    *raw = (KiCombatRawActorHooks){.slots = 1u << p, .frame_clock = 0xbeef};
    return (KiCombatHooks){.order = order,
                           .ai_hints = ai,
                           .raw_actors = raw,
                           .finishing_locks = &g->cpu_ai_state.reserved[8],
                           .match_clock = &g->match_clock};
}

static void before(KiGame *g, unsigned p, KiCombatHooks *h) {
    KiInput in[2] = {{0}};
    KiCombatActorContext ctx = {.runtime = &g->combat, .hooks = h, .input = in};
    actor_before(&ctx, &g->simulation, p);
}

static void prefix(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    unsigned p, a4, a5, finish, dd, de, jump, f4, ea4, ea5, edd, ede, ejump, ef4, count = 0;
    while (fscanf(f, "%u %u %u %u %u %u %u %u %u %u %u %u %u %u", &p, &a4, &a5, &finish, &dd, &de,
                  &jump, &f4, &ea4, &ea5, &edd, &ede, &ejump, &ef4) == 14) {
        KiGame g;
        initialize(&g, p, KI_CHARACTER_SABREWULF);
        g.combat.commands[p].invulnerability = (uint8_t)a4;
        g.simulation.fighters[p].recovery_protection = (int32_t)a5;
        g.combat.commands[p].finish = (uint8_t)finish;
        g.combat.commands[p].stun_cooldown = (uint8_t)dd;
        g.simulation.fighters[p].boundary_hold = (uint8_t)de;
        g.combat.jump_gate[p] = (uint8_t)jump;
        g.combat.reaction_ticks[p] = (uint8_t)f4;
        g.combat.reaction_ticks[1 - p] = 73;
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks raw;
        KiCombatHooks h = hooks(&g, p, &ai, &raw);
        before(&g, p, &h);
        assert(g.combat.commands[p].invulnerability == ea4 &&
               g.simulation.fighters[p].recovery_protection == (int32_t)ea5 &&
               g.combat.commands[p].stun_cooldown == edd &&
               g.simulation.fighters[p].boundary_hold == ede && g.combat.jump_gate[p] == ejump &&
               g.combat.reaction_ticks[p] == ef4 && g.combat.reaction_ticks[1 - p] == 73);
        ++count;
    }
    assert(feof(f) && !ferror(f) && fclose(f) == 0 && count == 7828);
    for (p = 0; p < 2; ++p) {
        for (f4 = 0; f4 < 256; ++f4) {
            KiGame g;
            initialize(&g, p, KI_CHARACTER_SABREWULF);
            g.combat.reaction_ticks[p] = (uint8_t)f4;
            KiCombatHooks h = {0};
            before(&g, p, &h);
            assert(g.combat.reaction_ticks[p] == (f4 ? f4 - 1 : 0));
        }
    }
}

typedef struct {
    KiGame *g;
    unsigned p, events;
    bool raw, five;
} Observer;

static void danger_sound(void *context, const KiSoundEvent *event) {
    Observer *q = context;
    KiGame *g = q->g;
    unsigned p = q->p;
    assert(event->source == 0x880031ccu && event->value == 5518 && event->side == p);
    assert(g->combat.reaction_ticks[p] == 10 && g->combat.reaction_ticks[1 - p] == 73);
    assert(g->simulation.fighters[p].boundary_hold == (q->raw ? 11 : 12) &&
           g->combat.jump_gate[p] == (q->raw ? 11 : 12));
    assert(g->combat.commands[p].ultra_score_ticks == 2 && g->combat.vitals[p].score == 500);
    ++q->events;
}

static void finish_sound(void *context, const KiSoundEvent *event) {
    Observer *q = context;
    assert(q->g->combat.reaction_ticks[q->p] == 128);
    assert(event->value == (q->five ? 5520u : 1400u));
    assert(q->g->combat.reaction_ticks[1 - q->p] == (q->five ? 255 : 0));
    assert(q->g->match_clock == (q->five ? 0u : 1u));
    ++q->events;
}

static void producers(unsigned p) {
    for (unsigned selected = 0; selected < 2; ++selected) {
        KiGame g;
        initialize(&g, p, KI_CHARACTER_SABREWULF);
        g.combat.players[p].active = 0;
        g.combat.players[p].flags = 0;
        g.combat.vitals[p].life_q8 = 0;
        g.combat.vitals[p].second_bar = 1;
        g.simulation.fighters[p].boundary_hold = 12;
        g.combat.jump_gate[p] = 12;
        g.combat.commands[p].ultra_score_ticks = 3;
        g.combat.reaction_ticks[p] = 255;
        g.combat.reaction_ticks[1 - p] = 73;
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks raw;
        KiCombatHooks h = hooks(&g, p, &ai, &raw);
        if (!selected) {
            h.raw_actors = NULL;
        }
        Observer q = {.g = &g, .p = p, .raw = selected != 0};
        h.sound = danger_sound;
        h.sound_context = &q;
        before(&g, p, &h);
        assert(q.events == 1 && g.combat.reaction_ticks[p] == 10 &&
               g.combat.commands[p].stun_cooldown == 180);
    }
    for (unsigned five = 0; five < 2; ++five) {
        KiGame g;
        initialize(&g, p, KI_CHARACTER_COMBO);
        g.combat.players[p].script = five ? 0x8804a996u : 0x8804a8cau;
        g.combat.players[p].timer_q8 = 0;
        g.combat.reaction_ticks[p] = 128;
        g.combat.reaction_ticks[1 - p] = 255;
        g.match_clock = 0;
        Observer q = {.g = &g, .p = p, .five = five != 0};
        KiCombatHooks h = {.sound = finish_sound,
                           .sound_context = &q,
                           .finishing_locks = &g.cpu_ai_state.reserved[8],
                           .match_clock = &g.match_clock};
        KiInput input = {0};
        advance_fighter_script_entry(&g.combat, &h, &g.simulation, p, &input, true);
        assert(q.events == 1 && g.combat.reaction_ticks[p] == 128 &&
               !g.combat.reaction_ticks[1 - p] && g.match_clock == 1);
    }
    static const uint16_t modes[] = {0, 1, 2, 0x100, 0x101, 65535};
    for (unsigned i = 0; i < sizeof modes / sizeof *modes; ++i) {
        KiGame g;
        initialize(&g, p, KI_CHARACTER_COMBO);
        g.combat.players[p].script = 0x8804ad34u;
        g.combat.players[p].timer_q8 = 0;
        g.cpu_ai_state.reserved[10] = (uint8_t)modes[i];
        g.cpu_ai_state.reserved[11] = (uint8_t)(modes[i] >> 8);
        g.combat.reaction_ticks[p] = 128;
        g.combat.reaction_ticks[1 - p] = 255;
        g.match_clock = 0;
        KiCombatHooks h = {.finishing_locks = &g.cpu_ai_state.reserved[8],
                           .match_clock = &g.match_clock};
        KiInput input = {0};
        advance_fighter_script_entry(&g.combat, &h, &g.simulation, p, &input, true);
        assert(g.combat.reaction_ticks[p] == 128 &&
               g.combat.reaction_ticks[1 - p] == (modes[i] == 1 ? 255 : 0));
        assert(g.match_clock == (modes[i] == 1 ? 0u : 1u));
    }
    KiGame g;
    initialize(&g, p, KI_CHARACTER_EYEDOL);
    g.combat.players[p].script = 0x8807cb04u;
    g.combat.players[p].timer_q8 = 0;
    g.combat.reaction_ticks[p] = 255;
    g.combat.reaction_ticks[1 - p] = 73;
    KiCombatHooks h = {0};
    KiInput input = {0};
    advance_fighter_script_entry(&g.combat, &h, &g.simulation, p, &input, true);
    assert(g.combat.reaction_ticks[p] == 30 && g.combat.reaction_ticks[1 - p] == 73 &&
           g.combat.players[p].script == 0x8807cb0au);
    /* Supplied halfword domain is separate from the reached Eyedol byte. */
    for (unsigned value = 0; value < 256; ++value) {
        g.combat.reaction_ticks[p] = 255;
        g.combat.commands[p].absorb_overflow = 73;
        assert(write_reaction_ticks(&g.combat, p, 1, 0xf4, value, true));
        assert(g.combat.reaction_ticks[p] == value && !g.combat.commands[p].absorb_overflow);
        KiGame before_ = g;
        assert(!write_reaction_ticks(&g.combat, p, 1, 0xf3, value, true) &&
               !memcmp(&g, &before_, sizeof g));
    }
}

static void stopped(const uint8_t *bank, unsigned p, bool frozen) {
    KiGame g;
    initialize(&g, p, KI_CHARACTER_SABREWULF);
    g.combat.reaction_ticks[p] = 255;
    g.combat.reaction_ticks[1 - p] = 128;
    g.simulation.fighters[p].recovery_protection = 256;
    if (frozen) {
        g.combat.freeze_ticks = 3;
    }
    KiGame old = g;
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    (void)hooks(&g, p, &ai, &raw);
    uint8_t span[14] = {0};
    assert(!ki_game_step_raw_actors(&g, bank, g.simulation.tick, span, NULL, NULL, NULL, NULL, NULL,
                                    &ai, &raw));
    assert(raw.results[p].source_address == (frozen ? 0x88002a70u : 0x88002c58u));
    assert(g.combat.reaction_ticks[p] == 255 &&
           g.combat.reaction_ticks[1 - p] == (p && !frozen ? 127 : 128));
    if (frozen) {
        assert(!memcmp(&g, &old, sizeof g));
    }
}

static void replay(const uint8_t *bank, const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    KiGame g, resumed, other;
    initialize(&g, 0, KI_CHARACTER_SABREWULF);
    initialize(&other, 1, KI_CHARACTER_SABREWULF);
    g.combat.reaction_ticks[0] = 255;
    g.combat.reaction_ticks[1] = 128;
    other.combat.reaction_ticks[0] = 73;
    other.combat.reaction_ticks[1] = 91;
    uint8_t wire[WIRE];
    assert(ki_game_save(&g, wire, WIRE) == WIRE && ki_game_load(&resumed, wire, WIRE));
    unsigned tick = 0, held[2];
    while (fscanf(f, "%u %u", held, held + 1) == 2) {
        if (tick == 32 || tick == 58 || tick == 83) {
            assert(ki_game_save(&g, wire, WIRE) == WIRE && ki_game_load(&resumed, wire, WIRE));
        }
        KiTickInput in = {.tick = tick, .held = {(uint16_t)held[0], (uint16_t)held[1]}};
        assert(ki_game_step(&g, bank, &in));
        KiTickInput noise = {.tick = other.simulation.tick};
        assert(ki_game_step(&other, bank, &noise));
        assert(ki_game_step(&resumed, bank, &in));
        same(&g, &resumed);
        ++tick;
    }
    assert(feof(f) && !ferror(f) && fclose(f) == 0 && tick == 100);
}

int main(int argc, char **argv) {
    assert(argc == 5);
    codec(argv[3]);
    prefix(argv[4]);
    FILE *f = fopen(argv[1], "rb");
    assert(f && !fseek(f, 0, SEEK_END));
    long n = ftell(f);
    assert(n > 0);
    rewind(f);
    uint8_t *bank = malloc((size_t)n);
    assert(bank && fread(bank, 1, (size_t)n, f) == (size_t)n && fclose(f) == 0);
    for (unsigned p = 0; p < 2; ++p) {
        producers(p);
        stopped(bank, p, false);
        stopped(bank, p, true);
    }
    replay(bank, argv[2]);
    free(bank);
    puts("PASS "
         "F4v67codec/4oldpayloads/7828sourceprefix/bytes/producers/freeze/stop/100restoredticks");
    return 0;
}
