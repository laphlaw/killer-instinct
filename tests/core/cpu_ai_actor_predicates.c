/* Canonical FB30 predicate owners, compared to original-word source goldens.
 * Unknown offsets and wide owner values retain reached unsupported stops. */
#ifndef NATIVE_SOURCE
#define NATIVE_SOURCE "../../core/ai/cpu_ai_native.c"
#endif
#include "checkpoint_version.h"
#include NATIVE_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>

static KiGame game, before, expected, restored;
static const char *corpus_path;

static void put32(uint8_t *b, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        b[i] = (uint8_t)(v >> (i * 8));
    }
}

static void init(KiGame *g) {
    memset(g, 0, sizeof(*g));
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
    g->simulation.stage = 0;
    for (unsigned s = 0; s < 2; ++s) {
        g->combat.vitals[s].life_q8 = 0x7000;
        g->combat.vitals[s].second_bar = 0;
        g->combat.ai_actors[s].hint.cooldown = 2;
        g->combat.players[s].flags = 0;
        g->combat.commands[s].charge_count = 3;
        g->combat.commands[s].orbit_count = 17;
    }
}

static void owner(KiCombatRuntime *c, unsigned slot, unsigned off, unsigned v) {
    switch (off) {
    case 0x2c:
        c->players[slot].flags = v;
        break;
    case 0x55:
        c->vitals[slot].life_q8 = v * 256u + 0xadu;
        break;
    case 0x5f:
        c->guards[slot].ticks = v;
        break;
    case 0x95:
        c->commands[slot].render_flags = (uint8_t)v;
        break;
    case 0xbb:
        c->commands[slot].charge_count = (uint8_t)v;
        break;
    default:
        assert(0);
    }
}

typedef struct {
    KiCombatRuntime *combat;
    uint32_t pc, reads[16];
    unsigned count, actors;
    unsigned slot, offset;
    bool mutate, reject;
    unsigned replacement;
} Reader;

static bool data(void *opaque, uint32_t address, uint8_t *value) {
    Reader *r = opaque;
    assert(r->count < 16);
    r->reads[r->count++] = address;
    if (r->reject && address == r->pc + 3) {
        return false;
    }
    bool ok = ki_cpu_ai_data_read_byte(NULL, address, value);
    if (ok && r->mutate && address == r->pc + 3) {
        owner(r->combat, r->slot, r->offset, r->replacement);
    }
    return ok;
}

static bool actor(void *opaque, unsigned slot, uint8_t offset, uint8_t *v) {
    Reader *r = opaque;
    assert(r->count == 4);
    assert(slot == r->slot && offset == r->offset);
    ++r->actors;
    return engine_read_actor_byte(r->combat, slot, offset, v);
}

static KiCpuAiInitialResult step(KiGame *g, unsigned self, uint32_t pc, Reader *r) {
    KiCpuAiVmActor actors[2] = {{0}, {0}};
    KiCpuAiVmDirectContext vm = {.record = &g->cpu_ai_state.records[self],
                                 .actors = actors,
                                 .self_slot = self,
                                 .read_byte = data,
                                 .read_context = r};
    KiCpuAiInitialContext initial = {.vm = &vm, .read_actor_byte = actor, .actor_read_context = r};
    return ki_cpu_ai_initial_step(&initial, pc);
}

static void corpus(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    unsigned n = 0;
    uint32_t pc, next;
    unsigned op, self, chosen, off, mask, wanted, raw, taken;
    while (fscanf(f, "%u%u%u%u%u%u%u%u%u%u", &pc, &op, &self, &chosen, &off, &mask, &wanted, &raw,
                  &taken, &next) == 10) {
        assert(op == 2 || op == 3);
        assert(chosen == (op == 2 ? 1 - self : self));
        assert((raw & mask) == wanted ? taken : !taken);
        memset(&game, 0, sizeof(game));
        owner(&game.combat, chosen, off, raw);
        owner(&game.combat, 1 - chosen, off, raw ^ 255);
        memset(&game.cpu_ai_state.records[self], 0xa5, sizeof(KiCpuAiVmRecord));
        before = game;
        expected = game;
        put32(expected.cpu_ai_state.records[self].bytes, pc);
        expected.cpu_ai_state.records[self].bytes[4] = (uint8_t)op;
        Reader r = {.combat = &game.combat, .pc = pc, .slot = chosen, .offset = off};
        KiCpuAiInitialResult result = step(&game, self, pc, &r);
        assert(result.status == KI_CPU_AI_INITIAL_CONTINUE && result.next_pc == next &&
               result.source_address == 0x8800f394u && !result.read_address);
        assert(r.actors == 1 && r.count == (taken ? 8u : 4u));
        for (unsigned i = 0; i < 4; ++i) {
            assert(r.reads[i] == pc + i);
        }
        if (taken) {
            for (unsigned i = 0; i < 4; ++i) {
                assert(r.reads[4 + i] == ((pc + 10) & ~3u) - 4 + i);
            }
        }
        assert(!memcmp(&game, &expected, sizeof(game)));
        ++n;
    }
    assert(feof(f) && n == 13824);
    fclose(f);
    printf("original predicate corpus: %u\n", n);
}

static uint32_t find_pc(unsigned off, unsigned *op) {
    /* Actual initial records selected from independently decoded graph. */
    FILE *f = fopen(corpus_path, "r");
    assert(f);
    uint32_t pc, next;
    unsigned self, chosen, o, mask, wanted, raw, taken;
    while (fscanf(f, "%u%u%u%u%u%u%u%u%u%u", &pc, op, &self, &chosen, &o, &mask, &wanted, &raw,
                  &taken, &next) == 10) {
        if (o == off) {
            fclose(f);
            return pc;
        }
    }
    assert(0);
    return 0;
}

static uint32_t taken_target(uint32_t pc) {
    uint32_t address = ((pc + 10) & ~3u) - 4, value = 0;
    for (unsigned i = 0; i < 4; ++i) {
        uint8_t b;
        assert(ki_cpu_ai_data_read_byte(NULL, address + i, &b));
        value |= (uint32_t)b << (i * 8);
    }
    return value;
}

static void width_and_late(void) {
    const unsigned offsets[] = {0x55, 0x5f, 0x95, 0xbb};
    for (unsigned self = 0; self < 2; ++self) {
        for (unsigned k = 0; k < 4; ++k) {
            unsigned op;
            uint32_t pc = find_pc(offsets[k], &op);
            unsigned slot = op == 2 ? 1 - self : self, off = offsets[k];
            uint8_t mask, wanted;
            assert(ki_cpu_ai_data_read_byte(NULL, pc + 2, &mask) &&
                   ki_cpu_ai_data_read_byte(NULL, pc + 3, &wanted));
            init(&game);
            owner(&game.combat, slot, off, wanted ^ mask);
            Reader r = {.combat = &game.combat,
                        .pc = pc,
                        .slot = slot,
                        .offset = off,
                        .mutate = true,
                        .replacement = wanted};
            KiCpuAiInitialResult a = step(&game, self, pc, &r);
            assert(a.status == KI_CPU_AI_INITIAL_CONTINUE && a.next_pc == taken_target(pc));
            uint8_t v = 0;
            assert(engine_read_actor_byte(&game.combat, slot, (uint8_t)off, &v) && v == wanted);
            init(&game);
            owner(&game.combat, slot, off, 5);
            before = game;
            r = (Reader){
                .combat = &game.combat, .pc = pc, .slot = slot, .offset = off, .reject = true};
            a = step(&game, self, pc, &r);
            assert(a.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ &&
                   a.source_address == 0x8800fb28u && a.read_address == pc + 3 && !r.actors &&
                   r.count == 4);
            if (k < 2) {
                static const unsigned wide[] = {256, 65536, UINT_MAX};
                for (unsigned i = 0; i < 3; ++i) {
                    init(&game);
                    if (off == 0x55) {
                        game.combat.vitals[slot].life_q8 = 65536u + (wide[i] & 0xffffu);
                    } else {
                        game.combat.guards[slot].ticks = wide[i];
                    }
                    before = game;
                    expected = game;
                    put32(expected.cpu_ai_state.records[self].bytes, pc);
                    expected.cpu_ai_state.records[self].bytes[4] = (uint8_t)op;
                    v = 0xa5;
                    assert(!engine_read_actor_byte(&game.combat, slot, (uint8_t)off, &v) &&
                           v == 0xa5);
                    r = (Reader){.combat = &game.combat, .pc = pc, .slot = slot, .offset = off};
                    a = step(&game, self, pc, &r);
                    assert(a.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ &&
                           a.source_address == 0x8800fb30u &&
                           a.read_address == 0x8808bc00u + slot * 256 + off && a.next_pc == pc &&
                           r.count == 4 && r.actors == 1);
                    assert(!memcmp(&game, &expected, sizeof(game)));
                }
            }
        }
    }
    init(&game);
    for (unsigned s = 0; s < 2; ++s) {
        for (unsigned off = 0; off < 256; ++off) {
            if (off != 0x2c && off != 0x55 && off != 0x5f && off != 0x95 && off != 0xbb) {
                uint8_t v = 0xa5;
                assert(!engine_read_actor_byte(&game.combat, s, (uint8_t)off, &v) && v == 0xa5);
            }
        }
    }
    uint8_t v = 0xa5;
    assert(!engine_read_actor_byte(&game.combat, 2, 0x2c, &v) && v == 0xa5);
    assert(!engine_read_actor_byte(&game.combat, 0, 0x2c, NULL));
}

static void codec_and_engine(void) {
    uint8_t wire[KI_GAME_STATE_CAPACITY], again[KI_GAME_STATE_CAPACITY];
    const unsigned offsets[] = {0x55, 0x5f, 0x95, 0xbb};
    for (unsigned self = 0; self < 2; ++self) {
        for (unsigned k = 0; k < 4; ++k) {
            unsigned op, off = offsets[k];
            uint32_t pc = find_pc(off, &op);
            unsigned selected = op == 2 ? 1 - self : self;
            init(&game);
            owner(&game.combat, selected, off, 120);
            owner(&game.combat, 1 - selected, off, 121);
            put32(game.cpu_ai_state.records[self].bytes, pc);
            size_t n = ki_game_save(&game, wire, sizeof(wire));
            assert(n == 94912 && wire[4] == CHECKPOINT_VERSION);
            init(&restored);
            assert(ki_game_load(&restored, wire, n));
            assert(ki_game_save(&restored, again, sizeof(again)) == n && !memcmp(wire, again, n));
            Reader r = {.combat = &restored.combat,
                        .pc = pc,
                        .slot = selected,
                        .offset = off,
                        .mutate = true,
                        .replacement = 255};
            KiCpuAiInitialResult a = step(&restored, self, pc, &r);
            assert(a.status == KI_CPU_AI_INITIAL_CONTINUE && r.actors == 1);
            uint8_t v = 0;
            assert(engine_read_actor_byte(&restored.combat, selected, (uint8_t)off, &v) &&
                   v == 255);
            KiCpuAiNativeEngineContext ctx = {.boundary = {.game = &game, .self_slot = self}};
            KiCpuAiEngineResult e = ki_cpu_ai_native_engine_game(&ctx);
            assert(!(e.source_address == 0x8800fb30u && e.local_pc == pc));
            printf("engine slot%u offset%02x: stage%u source%08x local%08x\n", self, off, e.stage,
                   e.source_address, e.local_pc);
            if (k < 2) {
                init(&game);
                put32(game.cpu_ai_state.records[self].bytes, pc);
                if (off == 0x55) {
                    game.combat.vitals[selected].life_q8 = 0x17000;
                } else {
                    game.combat.guards[selected].ticks = 256;
                }
                before = game;
                e = ki_cpu_ai_native_engine_game(&ctx);
                assert(e.event == KI_CPU_AI_ENGINE_UNSUPPORTED &&
                       e.stage == KI_CPU_AI_ENGINE_INITIAL &&
                       e.stage_status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ &&
                       e.source_address == 0x8800fb30u && e.local_pc == pc &&
                       e.read_address == 0x8808bc00u + selected * 256 + off);
                assert(game.cpu_ai_state.records[self].bytes[4] == op);
                expected = before;
                expected.cpu_ai_state = game.cpu_ai_state;
                expected.cpu_ai_output[self * 4] = expected.cpu_ai_output[self * 4 + 1] =
                    expected.cpu_ai_output[self * 4 + 2] = expected.cpu_ai_output[self * 4 + 3] = 0;
                expected.cpu_ai_output[self * 4 + 8] = expected.cpu_ai_output[self * 4 + 9] = 0;
                expected.cpu_ai_globals.global_danger = 0;
                expected.cpu_ai_globals.selection_latch[0] = 0;
                expected.cpu_ai_globals.opponent_size = (uint8_t)(self ? 5 : 11);
                expected.combat.ai_actors[self].history_cursor = 1;
                expected.combat.ai_actors[self].hint.cooldown = 1;
                assert(!memcmp(&game, &expected, sizeof(game)));
            }
        }
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus_path = argv[1];
    corpus(argv[1]);
    width_and_late();
    codec_and_engine();
    puts("canonical predicate reader source goldens/late owners/widths/codec/engine PASS");
    return 0;
}
