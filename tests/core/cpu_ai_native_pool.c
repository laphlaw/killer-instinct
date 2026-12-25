/* Private actual-owner binding preparation. Corpus expectations come from the
 * original69 words, not this reader. Source-conditioned, inactive, no clock or
 * projected-stage/lifetime acceptance. */
#ifndef NATIVE_SOURCE
#define NATIVE_SOURCE "../../core/ai/cpu_ai_native.c"
#endif
#include "checkpoint_version.h"
#include NATIVE_SOURCE
#include <stdio.h>
#include <limits.h>

static KiGame g, before, other, restored, expected;

static void put32(uint8_t *b, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        b[i] = (uint8_t)(v >> (i * 8));
    }
}

static int32_t s32(uint32_t v) {
    int32_t result;
    memcpy(&result, &v, 4);
    return result;
}

static void init(KiGame *game) {
    memset(game, 0, sizeof(*game));
    assert(ki_game_reset_players(game, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
    ki_effects_reset(&game->effects);
    game->simulation.stage = 0;
    for (unsigned i = 0; i < 2; ++i) {
        game->combat.players[i].flags = 0;
        game->combat.vitals[i].life_q8 = 0x7000;
        game->combat.vitals[i].second_bar = 0;
        game->combat.ai_actors[i].hint = (KiCpuAiHint){0, 0, 2};
    }
    game->cpu_ai_globals.difficulty.effective_level = 13;
    game->simulation.separation_distance_q8 = 0x20000;
}

typedef struct {
    KiGame *game;
    uint32_t addresses[400];
    unsigned count;
    bool mutate_header;
} Log;

static bool field(void *opaque, unsigned index, uint8_t offset, unsigned width, uint32_t *raw) {
    Log *l = opaque;
    assert(l->count < 400);
    l->addresses[l->count++] = 0x8808bc00u + index * 256 + offset;
    if (l->mutate_header && l->count == 1) {
        l->game->cpu_ai_state.records[0].bytes[14] = 0;
        l->game->cpu_ai_globals.opponent_size = 0;
    }
    return engine_read_object_field(l->game, index, offset, width, raw);
}

static KiCpuAiObjectsResult scan(KiGame *game, unsigned self, Log *l) {
    *l = (Log){.game = game};
    KiCpuAiObjectsContext c = {.record = &game->cpu_ai_state.records[self],
                               .opponent_size = &game->cpu_ai_globals.opponent_size,
                               .self_slot = self,
                               .read_field = field,
                               .read_context = l};
    return ki_cpu_ai_objects_scan(&c);
}

static void candidate(KiGame *game, unsigned self, unsigned slot) {
    KiFighter *f = &game->simulation.fighters[self];
    KiEffect *e = &game->effects.actors[slot];
    *e = (KiEffect){.type = 18,
                    .kind = 22,
                    .character = KI_CHARACTER_SABREWULF,
                    .owner = (uint8_t)(1 - self),
                    .facing = 1,
                    .sx = s32((uint32_t)f->screen_x_q16 - 256),
                    .x = s32((uint32_t)f->x_q8 + 768),
                    .z = s32((uint32_t)f->depth_q8 + 68608u + 1024),
                    .attack_class = 12};
}

static void metrics(KiCpuAiObjectsResult r, uint32_t n, uint32_t s, uint8_t marker,
                    uint32_t radius) {
    assert(r.status == KI_CPU_AI_OBJECTS_OK && r.source_address == 0x8800ff74u && !r.read_address);
    assert(r.nearest == n && r.second == s && r.marker == marker && r.radius_squared == radius);
}

static void corpus(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    unsigned self, radius, size, n = 0;
    while (fscanf(f, "%u%u%u", &self, &radius, &size) == 3) {
        memset(&g, 0, sizeof(g));
        g.simulation.stage = 0;
        g.cpu_ai_state.records[self].bytes[14] = (uint8_t)radius;
        g.cpu_ai_globals.opponent_size = (uint8_t)size;
        for (unsigned s = 0; s < 2; ++s) {
            uint32_t sx, x, z;
            assert(fscanf(f, "%u%u%u", &sx, &x, &z) == 3);
            g.simulation.fighters[s].screen_x_q16 = s32(sx);
            g.simulation.fighters[s].x_q8 = s32(x);
            g.simulation.fighters[s].depth_q8 = s32(z - 68608u);
        }
        for (unsigned a = 2; a < 32; ++a) {
            unsigned type, kind, owner, facing, marker;
            uint32_t sx, x, z;
            assert(fscanf(f, "%u%u%u%u%u%u%u%u", &type, &kind, &owner, &sx, &facing, &marker, &x,
                          &z) == 8);
            g.effects.actors[a] = (KiEffect){.type = type,
                                             .kind = (uint8_t)kind,
                                             .owner = (uint8_t)owner,
                                             .sx = s32(sx),
                                             .facing = facing == 254 ? -1 : 1,
                                             .attack_class = (uint8_t)marker,
                                             .x = s32(x),
                                             .z = s32(z),
                                             .character = KI_CHARACTER_SABREWULF};
        }
        uint32_t want[4];
        unsigned count;
        assert(fscanf(f, "%u%u%u%u%u", want, want + 1, want + 2, want + 3, &count) == 5);
        uint32_t reads[400];
        assert(count <= 400);
        for (unsigned i = 0; i < count; ++i) {
            assert(fscanf(f, "%u", reads + i) == 1);
        }
        before = g;
        Log log;
        KiCpuAiObjectsResult r = scan(&g, self, &log);
        metrics(r, want[0], want[1], (uint8_t)want[2], want[3]);
        assert(log.count == count && !memcmp(reads, log.addresses, count * 4) &&
               !memcmp(&g, &before, sizeof(g)));
        ++n;
    }
    assert(feof(f) && n == 384);
    fclose(f);
    printf("original pool corpus:%u\n", n);
}

static void ordered_stops(void) {
    for (unsigned self = 0; self < 2; ++self) {
        init(&g);
        g.cpu_ai_state.records[self].bytes[14] = 80;
        g.cpu_ai_globals.opponent_size = 20;
        Log l;
        candidate(&g, self, 2);
        candidate(&g, self, 17);
        g.effects.actors[17].character = KI_CHARACTER_FULGORE;
        before = g;
        KiCpuAiObjectsResult r = scan(&g, self, &l);
        assert(r.status == KI_CPU_AI_OBJECTS_UNSUPPORTED_READ && r.source_address == 0x8800fed4u &&
               r.read_address == 0x8808cd68u);
        assert(r.nearest == 25 && r.second == 0x10000000 && r.marker == 12 &&
               r.radius_squared == 10000);
        assert(l.count == 29 && !memcmp(&g, &before, sizeof(g))); /* 11 + 14 skipped + 4 failed */
        candidate(&g, self, 31);
        g.effects.actors[17].kind = 20;
        r = scan(&g, self, &l);
        metrics(r, 25, 25, 12, 10000);
        g.effects.actors[17].kind = 21;
        r = scan(&g, self, &l);
        metrics(r, 25, 25, 12, 10000);
        g.effects.actors[17].kind = 22;
        g.effects.actors[17].owner = (uint8_t)self;
        r = scan(&g, self, &l);
        metrics(r, 25, 25, 12, 10000); /* own unknown geometry not reached */
        g.effects.actors[17].owner = (uint8_t)(1 - self);
        g.effects.actors[17].character = KI_CHARACTER_SABREWULF;
        g.effects.actors[17].facing = 2;
        before = g;
        r = scan(&g, self, &l);
        assert(r.status == KI_CPU_AI_OBJECTS_UNSUPPORTED_READ && r.source_address == 0x8800fee0u &&
               r.read_address == 0x8808cd24u && r.nearest == 25 && r.marker == 12 &&
               !memcmp(&g, &before, sizeof(g)));
        for (unsigned facing = 0; facing < 3; ++facing) {
            g.effects.actors[17].facing = facing == 0 ? 0 : facing == 1 ? -2 : INT_MIN;
            r = scan(&g, self, &l);
            assert(r.source_address == 0x8800fee0u);
        }
        g.effects.actors[17].type = 256;
        before = g;
        r = scan(&g, self, &l);
        assert(r.status == KI_CPU_AI_OBJECTS_UNSUPPORTED_READ && r.source_address == 0x8800fea0u &&
               r.read_address == 0x8808cd00u && r.nearest == 25 && r.marker == 12 &&
               !memcmp(&g, &before, sizeof(g)));
        for (unsigned owner = 0; owner < 256; ++owner) {
            init(&g);
            candidate(&g, self, 31);
            g.effects.actors[31].owner = (uint8_t)owner;
            r = scan(&g, self, &l);
            metrics(r, owner == self ? 0x10000000 : 25, 0x10000000, owner == self ? 0 : 12, 0);
            assert(l.count == (owner == self ? 32u : 40u));
        }
    }
    for (unsigned self = 0; self < 2; ++self) {
        for (unsigned kind = 0; kind < 256; ++kind) {
            if (kind != 20 && kind != 21 && kind != 22) {
                init(&g);
                candidate(&g, self, 31);
                g.effects.actors[31].kind = (uint8_t)kind;
                Log l;
                KiCpuAiObjectsResult r = scan(&g, self, &l);
                assert(r.status == KI_CPU_AI_OBJECTS_UNSUPPORTED_READ &&
                       r.source_address == 0x8800fed4u && r.read_address == 0x8808db68u &&
                       l.count == 33);
            }
        }
    }
    for (unsigned type = 0; type < 256; ++type) {
        init(&g);
        g.effects.actors[31].type = type;
        g.effects.actors[31].kind = 20;
        Log l;
        metrics(scan(&g, 0, &l), 0x10000000, 0x10000000, 0, 0);
        assert(l.count == (type == 18 ? 31u : 30u));
    }
    init(&g);
    uint32_t value = 0xdeadbeef;
    assert(!engine_read_object_field(&g, 32, 0, 1, &value) && value == 0xdeadbeef);
    assert(!engine_read_object_field(&g, 0, 0x68, 1, &value) && value == 0xdeadbeef);
    assert(!engine_read_object_field(&g, 0, 0x54, 4, &value) && value == 0xdeadbeef);
    assert(!engine_read_object_field(&g, 2, 0x68, 4, &value) && value == 0xdeadbeef);
    assert(!engine_read_object_field(&g, 2, 0, 1, NULL));
    candidate(&g, 0, 2);
    assert(!engine_read_object_field(&g, 2, 0x68, 2, &value) && value == 0xdeadbeef);
    assert(!engine_read_object_field(&g, 2, 0x62, 1, &value) && value == 0xdeadbeef);
}

static void restore_late(void) {
    uint8_t wire[KI_GAME_STATE_CAPACITY], again[KI_GAME_STATE_CAPACITY];
    for (unsigned self = 0; self < 2; ++self) {
        init(&g);
        g.cpu_ai_state.records[self].bytes[14] = 80;
        g.cpu_ai_globals.opponent_size = 20;
        candidate(&g, self, 31);
        /* World is changed independently of retained68. Reader must not project. */
        g.effects.actors[31].x = g.simulation.fighters[self].x_q8 + 256;
        g.effects.actors[31].z = g.simulation.fighters[self].depth_q8 + 68608;
        before = g;
        Log l;
        metrics(scan(&g, self, &l), 1, 0x10000000, 12, 10000);
        assert(!memcmp(&g, &before, sizeof(g)));
        assert(ki_game_save(&g, wire, sizeof(wire)) == 94912 && wire[4] == CHECKPOINT_VERSION);
        init(&restored);
        assert(ki_game_load(&restored, wire, 94912));
        assert(ki_game_save(&restored, again, sizeof(again)) == 94912 &&
               !memcmp(wire, again, 94912));
        init(&other);
        candidate(&other, 1 - self, 2);
        Log inter;
        metrics(scan(&other, 1 - self, &inter), 25, 0x10000000, 12, 0);
        metrics(scan(&restored, self, &l), 1, 0x10000000, 12, 10000);
        /* Reborrow actual owners after restoration; no context pointer survives wire. */
        restored.effects.actors[31].x = s32((uint32_t)restored.simulation.fighters[self].x_q8 - 1);
        metrics(scan(&restored, self, &l), 1, 0x10000000, 12, 10000);
        restored.simulation.fighters[self].x_q8 = restored.effects.actors[31].x;
        restored.simulation.fighters[self].depth_q8 =
            s32((uint32_t)restored.effects.actors[31].z - 68608u - 256);
        metrics(scan(&restored, self, &l), 1, 0x10000000, 12, 10000);
        restored.simulation.fighters[self].screen_x_q16 =
            s32((uint32_t)restored.effects.actors[31].sx - 1);
        metrics(scan(&restored, self, &l), 0x10000000, 0x10000000, 0, 10000);
        uint32_t v;
        assert(engine_read_object_field(&restored, self, 8, 4, &v) &&
               v == (uint32_t)restored.effects.actors[31].z - 256u);
    }
}

static void exact_engine_game(unsigned self, unsigned phase, bool cached) {
    expected = before;
    expected.cpu_ai_state = g.cpu_ai_state;
    for (unsigned i = 0; i < 4; ++i) {
        expected.cpu_ai_output[self * 4 + i] = cached ? (uint8_t)(0x81234567u >> (i * 8)) : 0;
    }
    expected.cpu_ai_output[8 + self * 4] = expected.cpu_ai_output[9 + self * 4] = 0;
    expected.cpu_ai_globals.global_danger = 0;
    expected.cpu_ai_globals.selection_latch[0] = 0;
    expected.cpu_ai_globals.opponent_size = (uint8_t)(self ? 5 : 11);
    expected.combat.ai_actors[self].history_cursor = 1;
    expected.combat.ai_actors[self].hint.cooldown = (uint8_t)(phase == 4 ? 0 : 1);
    if (phase == 4) {
        expected.combat.cancels[self].mask = 0;
        expected.combat.cancels[self].pressed = 0;
    }
    assert(!memcmp(&g, &expected, sizeof(g)));
}

static void engine_phases(void) {
    uint8_t wire[KI_GAME_STATE_CAPACITY], post[KI_GAME_STATE_CAPACITY],
        replayed[KI_GAME_STATE_CAPACITY];
    const uint32_t initial[] = {0x8808003cu, 0x8807f686u, 0x8807ebf4u};
    for (unsigned self = 0; self < 2; ++self) {
        for (unsigned phase = 0; phase < 5; ++phase) {
            init(&g);
            candidate(&g, self, 31);
            g.effects.actors[31].character = KI_CHARACTER_FULGORE;
            uint8_t *r = g.cpu_ai_state.records[self].bytes;
            put32(r, phase < 3 ? initial[phase] : 0x88082b4eu);
            r[14] = 80;
            put32(r + 12, 0x12345678);
            if (phase == 3) {
                r[4] = 9;
                r[5] = 7;
                r[20] = 0xa5;
            }
            if (phase == 4) {
                r[4] = 9;
                r[5] = 7;
                r[26] = 4;
                g.combat.guards[self].ticks = 1;
                g.combat.ai_actors[self].hint.cooldown = 1;
                g.cpu_ai_state.history[self * 128 + 81] = 0x1a;
                g.combat.cancels[self] = (KiCancelState){0x7fff, 0xffff, 0xdeadbeef};
            }
            before = g;
            assert(ki_game_save(&g, wire, sizeof(wire)) == 94912);
            KiCpuAiNativeEngineContext context = {.boundary = {.game = &g, .self_slot = self}};
            KiCpuAiEngineResult e = ki_cpu_ai_native_engine_game(&context);
            assert(e.event == KI_CPU_AI_ENGINE_UNSUPPORTED && e.source_address == 0x8800fed4u &&
                   e.read_address == 0x8808db68u);
            assert(e.stage == (phase < 3    ? KI_CPU_AI_ENGINE_INITIAL
                               : phase == 3 ? KI_CPU_AI_ENGINE_TIMED
                                            : KI_CPU_AI_ENGINE_INTERRUPT));
            assert(!memcmp(&g.effects, &before.effects, sizeof(g.effects)) &&
                   !memcmp(&g.simulation, &before.simulation, sizeof(g.simulation)));
            if (phase < 3) {
                assert(r[4] == 27 + phase);
            }
            if (phase == 3) {
                assert(r[20] == 0xa5 && r[5] == 7); /* stop before FE28/cached timer */
            }
            if (phase == 4) {
                assert(!g.combat.cancels[self].mask && !g.combat.cancels[self].pressed &&
                       r[12] == 0x78);
            }
            exact_engine_game(self, phase, false);
            assert(ki_game_save(&g, post, sizeof(post)) == 94912);
            init(&restored);
            assert(ki_game_load(&restored, wire, 94912));
            context.boundary.game = &restored;
            KiCpuAiEngineResult replay = ki_cpu_ai_native_engine_game(&context);
            assert(replay.event == e.event && replay.stage == e.stage &&
                   replay.stage_status == e.stage_status &&
                   replay.source_address == e.source_address &&
                   replay.read_address == e.read_address && replay.local_pc == e.local_pc);
            assert(ki_game_save(&restored, replayed, sizeof(replayed)) == 94912 &&
                   !memcmp(post, replayed, 94912));
        }
    }
    for (unsigned self = 0; self < 2; ++self) {
        init(&g);
        candidate(&g, self, 31);
        g.effects.actors[31].x = g.simulation.fighters[self].x_q8 + 100 * 256;
        g.effects.actors[31].z = g.simulation.fighters[self].depth_q8 + 68608;
        uint8_t *r = g.cpu_ai_state.records[self].bytes;
        put32(r, 0x88082b4e);
        r[4] = 9;
        r[5] = 7;
        r[20] = 0xa5;
        put32(r + 8, 0x81234567);
        before = g;
        KiCpuAiNativeEngineContext context = {.boundary = {.game = &g, .self_slot = self}};
        KiCpuAiEngineResult e = ki_cpu_ai_native_engine_game(&context);
        assert(e.event == KI_CPU_AI_ENGINE_RETURN && e.stage == KI_CPU_AI_ENGINE_TIMED &&
               e.source_address == 0x8800f3ecu && r[20] == 0 && r[5] == 6);
        assert(g.cpu_ai_output[self * 4] == 0x67 && g.cpu_ai_output[self * 4 + 3] == 0x81);
        exact_engine_game(self, 3, true);
        assert(!memcmp(&g.effects, &before.effects, sizeof(g.effects)) &&
               !memcmp(&g.simulation, &before.simulation, sizeof(g.simulation)));
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    ordered_stops();
    restore_late();
    engine_phases();
    puts("private native pool binding PASS");
    return 0;
}
