/* CONDITIONED_FIRST_CONSUMER: full real native pre-AI snapshots come from
 * input-only actual Mac commands. FE68/control-record entry is explicit; this
 * does not claim a naturally selected original AI classification or constructor.
 * Source expectations execute the existing exact69-word original oracle. */
#include "checkpoint_version.h"
#include "core/ai/cpu_ai_native.c"
#include "core/stages.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    KiGame *game;
    unsigned count;
    uint32_t reads[400];
    bool strict;
} ProjectileLog;

static bool projectile_read(void *context, unsigned index, uint8_t offset, unsigned width,
                            uint32_t *value) {
    ProjectileLog *log = context;
    assert(log->count < 400);
    log->reads[log->count++] = 0x8808bc00u + index * 256u + offset;
    return log->strict ? engine_read_object_field(log->game, index, offset, width, value)
                       : engine_arcade_object_field(log->game, index, offset, width, value);
}

static KiCpuAiObjectsResult projectile_scan(KiGame *g, unsigned self, ProjectileLog *log,
                                            bool strict) {
    *log = (ProjectileLog){.game = g, .strict = strict};
    KiCpuAiObjectsContext c = {.record = &g->cpu_ai_state.records[self],
                               .opponent_size = &g->cpu_ai_globals.opponent_size,
                               .self_slot = self,
                               .read_field = projectile_read,
                               .read_context = log};
    return ki_cpu_ai_objects_scan(&c);
}

static void projectile_load(KiGame *g, const char *path) {
    FILE *f = fopen(path, "rb");
    assert(f);
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    assert(fread(wire, 1, 94912, f) == 94912 && fgetc(f) == EOF && !fclose(f));
    /* Recorded as version 71. Version 72 only reinterpreted fields 74/78 of
     * projected-stage saves, so a flat-stage snapshot loads unchanged under the
     * current header. The payload digest is still checked. */
    assert(wire[4] == 71 && !wire[5] && !wire[6] && !wire[7]);
    wire[4] = CHECKPOINT_VERSION;
    assert(ki_game_load(g, wire, 94912) && g->simulation.stage == KI1_STAGE_MOUNTAIN_TEMPLE);
}

static unsigned projectile_live(const KiGame *g) {
    for (unsigned i = 2; i < 32; ++i) {
        if (g->effects.actors[i].type == 18 && g->effects.actors[i].owner == 0) {
            return i;
        }
    }
    assert(0 && "real producer fixture lacks human projectile");
    return 0;
}

static void projectile_put(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

static void projectile_corpus(KiGame *g, const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    unsigned stage, self, radius, size, cases = 0;
    while (fscanf(f, "%u%u%u%u", &stage, &self, &radius, &size) == 4) {
        g->simulation.stage = stage;
        assert(self == 1 && radius == g->cpu_ai_state.records[self].bytes[14] &&
               size == g->cpu_ai_globals.opponent_size);
        /* Supplied source fields must match the actual native owners under this
         * declared stage projection, before comparing any scanner outcome. */
        for (unsigned p = 0; p < 2; ++p) {
            for (unsigned off = 0; off < 3; ++off) {
                uint32_t expected, value = 0;
                unsigned offsets[] = {0x68, 4, 8};
                assert(fscanf(f, "%u", &expected) == 1 &&
                       engine_arcade_object_field(g, p, (uint8_t)offsets[off], 4, &value) &&
                       value == expected);
            }
        }
        for (unsigned i = 2; i < 32; ++i) {
            uint32_t fields[8];
            for (unsigned k = 0; k < 8; ++k) {
                assert(fscanf(f, "%u", fields + k) == 1);
            }
            const KiEffect *e = &g->effects.actors[i];
            assert(fields[0] == e->type && fields[1] == e->kind && fields[2] == e->owner);
            if (e->type == 18) {
                unsigned offsets[] = {0x68, 0x24, 0x8a, 4, 8};
                for (unsigned k = 0; k < 5; ++k) {
                    uint32_t value = 0;
                    assert(engine_arcade_object_field(g, i, (uint8_t)offsets[k],
                                                      k == 1 || k == 2 ? 1 : 4, &value) &&
                           value == fields[3 + k]);
                }
            }
        }
        uint32_t expected[4], reads[400];
        unsigned count;
        for (unsigned i = 0; i < 4; ++i) {
            assert(fscanf(f, "%u", expected + i) == 1);
        }
        assert(fscanf(f, "%u", &count) == 1 && count <= 400);
        for (unsigned i = 0; i < count; ++i) {
            assert(fscanf(f, "%u", reads + i) == 1);
        }
        KiGame before = *g;
        ProjectileLog log;
        KiCpuAiObjectsResult r = projectile_scan(g, self, &log, false);
        assert(r.status == KI_CPU_AI_OBJECTS_OK && r.source_address == 0x8800ff74 &&
               !r.read_address && r.nearest == expected[0] && r.second == expected[1] &&
               r.marker == expected[2] && r.radius_squared == expected[3]);
        assert(log.count == count && !memcmp(log.reads, reads, count * sizeof *reads) &&
               !memcmp(g, &before, sizeof before));
        ++cases;
    }
    assert(feof(f) && cases == 2 && !fclose(f));
}

static void projectile_guards(KiGame *g) {
    unsigned at = projectile_live(g);
    g->simulation.stage = 3;
    KiGame actual = *g, before = *g;
    ProjectileLog log;
    KiCpuAiObjectsResult strict = projectile_scan(g, 1, &log, true);
    assert(strict.status == KI_CPU_AI_OBJECTS_UNSUPPORTED_READ &&
           strict.source_address == 0x8800fed4 && strict.read_address == 0x8808bc68u + at * 256 &&
           !memcmp(g, &before, sizeof before));
    KiCpuAiObjectsResult complete = projectile_scan(g, 1, &log, false);
    assert(complete.status == KI_CPU_AI_OBJECTS_OK &&
           complete.nearest != KI_CPU_AI_OBJECT_SENTINEL);
    g->effects.actors[at].attack_class = 12;
    KiCpuAiObjectsResult marked = projectile_scan(g, 1, &log, false);
    assert(marked.status == KI_CPU_AI_OBJECTS_OK && marked.marker == 12 &&
           marked.nearest == complete.nearest);
    *g = actual;
    for (unsigned kind = 20; kind <= 21; ++kind) {
        *g = actual;
        g->effects.actors[at].kind = (uint8_t)kind;
        g->effects.actors[at].character = 255;
        g->effects.actors[at].facing = 0;
        before = *g;
        KiCpuAiObjectsResult r = projectile_scan(g, 1, &log, false);
        assert(r.status == KI_CPU_AI_OBJECTS_OK && r.nearest == KI_CPU_AI_OBJECT_SENTINEL &&
               !memcmp(g, &before, sizeof before));
    }
    *g = actual;
    g->effects.actors[at].owner = 1;
    g->effects.actors[at].character = 255;
    g->effects.actors[at].facing = 0;
    assert(projectile_scan(g, 1, &log, false).status ==
           KI_CPU_AI_OBJECTS_OK); /* own skips geometry */
    *g = actual;
    g->effects.actors[at].character = 255;
    before = *g;
    KiCpuAiObjectsResult r = projectile_scan(g, 1, &log, false);
    assert(r.source_address == 0x8800fed4 && r.read_address == 0x8808bc68u + at * 256 &&
           !memcmp(g, &before, sizeof before));
    *g = actual;
    g->effects.actors[at].type = 256;
    r = projectile_scan(g, 1, &log, false);
    assert(r.source_address == 0x8800fea0 && r.read_address == 0x8808bc00u + at * 256);
    *g = actual;
    g->effects.actors[at].facing = 0;
    before = *g;
    r = projectile_scan(g, 1, &log, false);
    assert(r.source_address == 0x8800fee0 && r.read_address == 0x8808bc24u + at * 256 &&
           !memcmp(g, &before, sizeof before));
    assert(log.reads[log.count - 3] == 0x8808bc68u + at * 256 &&
           log.reads[log.count - 2] == 0x8808bd68 &&
           log.reads[log.count - 1] == 0x8808bc24u + at * 256);
    /* Explicit synthetic late-support hole after the real first object. It is a
     * guard test, not a second natural producer: prior partial metrics must survive. */
    *g = actual;
    g->effects.actors[31] = g->effects.actors[at];
    g->effects.actors[31].facing = 0;
    before = *g;
    r = projectile_scan(g, 1, &log, false);
    assert(r.source_address == 0x8800fee0 && r.read_address == 0x8808db24 &&
           r.nearest == complete.nearest && r.second == complete.second &&
           r.marker == complete.marker && r.radius_squared == complete.radius_squared &&
           !memcmp(g, &before, sizeof before));
    *g = actual;
    uint32_t v = 0xdeadbeef;
    assert(!engine_arcade_object_field(NULL, at, 0, 1, &v) && v == 0xdeadbeef);
    assert(!engine_arcade_object_field(g, 32, 0, 1, &v) && v == 0xdeadbeef);
    assert(!engine_arcade_object_field(g, at, 0x68, 2, &v) && v == 0xdeadbeef);
    assert(!engine_arcade_object_field(g, at, 0x62, 1, &v) && v == 0xdeadbeef);
    assert(!engine_arcade_object_field(g, at, 0, 1, NULL));
    for (unsigned stage = KI1_STAGE_CASTLE_ROOFTOP; stage <= KI1_STAGE_DESERT_ROOFTOP; ++stage) {
        g->simulation.stage = stage;
        assert(engine_arcade_object_field(g, at, 4, 4, &v) &&
               v == 0u - (uint32_t)g->effects.actors[at].x);
        assert(engine_arcade_object_field(g, at, 8, 4, &v) &&
               v == 68608u - (uint32_t)g->effects.actors[at].z);
    }
    g->effects.actors[at].x = INT32_MIN;
    g->effects.actors[at].z = INT32_MAX;
    assert(engine_arcade_object_field(g, at, 4, 4, &v) && v == 0x80000000u);
    assert(engine_arcade_object_field(g, at, 8, 4, &v) && v == 68608u - 0x7fffffffu);
    *g = actual;
    g->effects.actors[at].sx = INT32_MIN;
    assert(engine_arcade_object_field(g, at, 0x68, 4, &v) && v == 0x80000000u);
    g->effects.actors[at].facing = -1;
    assert(engine_arcade_object_field(g, at, 0x24, 1, &v) && v == 254);
    *g = actual;
}

static void projectile_engine(KiGame *g) {
    /* Force the existing timed9 entry with cached controls, keeping the real
     * pool/geometry. Control envelope is conditioned, not a captured AI route. */
    g->simulation.stage = 3;
    for (unsigned p = 0; p < 2; ++p) {
        g->combat.players[p].flags = 0;
        g->combat.ai_actors[p].hint.cooldown = 2;
    }
    uint8_t *r = g->cpu_ai_state.records[1].bytes;
    projectile_put(r, 0x88082b4e);
    r[4] = 9;
    r[5] = 7;
    r[20] = 0xa5;
    projectile_put(r + 8, 0x81234567);
    KiGame before = *g, legacy = *g;
    KiCpuAiNativeEngineContext context = {.boundary = {.game = &legacy, .self_slot = 1},
                                          .world_axis_x = 256};
    KiCpuAiEngineResult old = ki_cpu_ai_native_engine_game(&context);
    assert(old.event == KI_CPU_AI_ENGINE_UNSUPPORTED && old.source_address == 0x8800fed4 &&
           old.read_address == 0x8808bc68u + projectile_live(g) * 256);
    assert(legacy.cpu_ai_state.records[1].bytes[5] == 7 &&
           legacy.cpu_ai_state.records[1].bytes[20] == 0xa5 &&
           !memcmp(&legacy.effects, &before.effects, sizeof before.effects));
    context.boundary.game = g;
    KiCpuAiEngineResult got = ki_cpu_ai_native_engine_arcade(&context, NULL, NULL, NULL, NULL);
    assert(got.event == KI_CPU_AI_ENGINE_RETURN && got.stage == KI_CPU_AI_ENGINE_TIMED &&
           got.source_address == 0x8800f3ec && r[5] == 6 && r[20] == 0);
    assert(g->cpu_ai_output[4] == 0x67 && g->cpu_ai_output[7] == 0x81 &&
           !memcmp(&g->effects, &before.effects, sizeof before.effects));
    uint8_t wire[KI_GAME_STATE_CAPACITY], post[KI_GAME_STATE_CAPACITY],
        again[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(&before, wire, sizeof wire) == 94912 &&
           ki_game_save(g, post, sizeof post) == 94912);
    KiGame restored;
    assert(ki_game_load(&restored, wire, 94912));
    context.boundary.game = &restored;
    KiCpuAiEngineResult replay = ki_cpu_ai_native_engine_arcade(&context, NULL, NULL, NULL, NULL);
    assert(!memcmp(&replay, &got, sizeof got) &&
           ki_game_save(&restored, again, sizeof again) == 94912 && !memcmp(post, again, 94912));
}

int main(int argc, char **argv) {
    assert(argc == 5);
    for (unsigned i = 1; i < 5; i += 2) {
        KiGame g;
        projectile_load(&g, argv[i]);
        projectile_corpus(&g, argv[i + 1]);
        projectile_guards(&g);
        projectile_engine(&g);
    }
    puts("NATIVE_PROJECTILES_PASS real_command_preimages conditioned_FE68 source69 readorder "
         "guards strictAPI timed9 codec");
    return 0;
}
