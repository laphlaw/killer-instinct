/* One natural original039B4..03BE4 walk boundary projected into actual KiGame
 * owners with actual reset-produced storedstage3. Raw inputs/axes are imported;
 * no live caller or stage scheduler acceptance. Source15/3B have no native owner;
 * upper scalar canaries are native
 * only. No actor scheduler, physical sampling, VM or whole-motion acceptance.
 * CLI: pre.bin post.bin slot (two exact8MiB original RAM images). */
#include "core/game/game.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t word(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t half(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}

static int32_t signed_word(uint32_t v) {
    return v <= INT32_MAX ? (int32_t)v : -1 - (int32_t)(UINT32_MAX - v);
}

static uint8_t *load(const char *path) {
    FILE *f = fopen(path, "rb");
    assert(f);
    uint8_t *ram = malloc(0x800000);
    assert(ram);
    assert(fread(ram, 1, 0x800000, f) == 0x800000 && fgetc(f) == EOF);
    assert(!fclose(f));
    return ram;
}

static void same_wire(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n == 94912 && ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static void restore(const KiGame *a, KiGame *b) {
    uint8_t state[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, state, sizeof state);
    assert(n == 94912 && ki_game_load(b, state, n));
    same_wire(a, b);
}

static void project_pre(KiGame *g, const uint8_t *ram, unsigned p) {
    assert(ki_game_reset_players(g, p ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF,
                                 p ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO, 0));
    const uint8_t *a = ram + 0x8bc00 + p * 256;
    /* Only this captured Sabre/original stage3 standing held-direction route.
     * Keep the actual stage owner produced by reset; do not force a test stage. */
    assert(a[0] == 8 && ram[0x86238] == 3 && !(a[0x2c] & 7));
    assert(g->simulation.stage == ram[0x86238]);
    assert(a[0x24] == 2 || a[0x24] == 0xfe);
    uint32_t input = word(ram + 0x87280 + p * 4);
    assert(input & 0x300);
    KiFighter *f = &g->simulation.fighters[p];
    KiCombatState *c = &g->combat.players[p];
    f->x_q8 = signed_word(word(a + 4));
    f->depth_q8 = signed_word(word(a + 8) - 68608u);
    f->facing = a[0x24] == 2 ? 1 : -1;
    f->walk_phase_q8 = half(a + 0x38);
    f->motion_rate = half(a + 0x40);
    f->push_notice = UINT32_C(0xa1b2c300) | a[0x3a];
    f->walk_frame = (uint16_t)(0xa500u | a[0x14]);
    f->motion_axis_x = signed_word(word(a + 0x74));
    f->motion_axis_z = signed_word(word(a + 0x78));
    c->frame = UINT32_C(0xb1c2d300) | a[0x14];
    c->flags = a[0x2c];
    g->combat.base_group[p] = a[0x1c];
    c->group = word(a + 0x34);
    c->script = word(a + 0x20);
    c->timer_q8 = signed_word(word(a + 0x18));
    g->simulation.axis_x = signed_word(word(ram + 0x87b4c));
    g->simulation.axis_z = signed_word(word(ram + 0x87b50));
    g->combat.input.held[p] = (uint16_t)input;
    g->combat.input.pressed[p] = (uint16_t)(input >> 16);
    g->combat.input.released[p] = half(ram + 0x87288 + p * 4);
    /* Unread actual owners deliberately remain independent native canaries. */
    g->combat.input.cursor = 57;
    g->combat.input.count = 256;
    for (unsigned j = 0; j < 2; ++j) {
        for (unsigned i = 0; i < 256; ++i) {
            g->combat.input.samples[j][i] = 0x80000000u + j * 0x10000u + i;
        }
    }
    g->combat.ai_actors[p] = (KiActorAiState){197, 83, {11, 23, 37}};
    memset(&g->cpu_ai_state, 0xa5, sizeof g->cpu_ai_state);
    memset(g->cpu_ai_output, 0x9b, sizeof g->cpu_ai_output);
    g->cpu_ai_globals.selection_latch[3] = 231;
    g->combat.commands[p].action_tick = 0xbeef;
    g->simulation.tick = 113;
}

static void project_post(KiGame *g, const uint8_t *ram, unsigned p) {
    const uint8_t *a = ram + 0x8bc00 + p * 256;
    KiFighter *f = &g->simulation.fighters[p];
    KiCombatState *c = &g->combat.players[p];
    f->x_q8 = signed_word(word(a + 4));
    f->depth_q8 = signed_word(word(a + 8) - 68608u);
    f->motion_axis_x = signed_word(word(a + 0x74));
    f->motion_axis_z = signed_word(word(a + 0x78));
    f->walk_phase_q8 = half(a + 0x38);
    f->push_notice = (f->push_notice & ~UINT32_C(0xff)) | a[0x3a];
    f->walk_frame = (uint16_t)((f->walk_frame & 0xff00u) | a[0x14]);
    c->frame = (c->frame & ~0xffu) | a[0x14];
    g->combat.base_group[p] = a[0x1c];
    c->group = word(a + 0x34);
    c->script = word(a + 0x20);
}

static void checked(KiGame *g, const KiGame *expected, unsigned p) {
    KiRawMotionResult r = ki_combat_walk_raw_state(&g->combat, &g->simulation, p);
    assert(r.status == KI_RAW_MOTION_WALK_DONE && r.missing_frame == 0);
    assert(!memcmp(g, expected, sizeof *g));
    same_wire(g, expected);
}

int main(int argc, char **argv) {
    assert(argc == 4 && strlen(argv[3]) == 1 && (argv[3][0] == '0' || argv[3][0] == '1'));
    unsigned p = (unsigned)(argv[3][0] - '0');
    uint8_t *pre = load(argv[1]), *post = load(argv[2]);
    const uint8_t *a = pre + 0x8bc00 + p * 256, *z = post + 0x8bc00 + p * 256;
    /* Verify the single reached standing direction boundary's represented
     * terminal stores without deriving expected phase/world/frame arithmetic. */
    assert(z[0x1c] == 1 && word(z + 0x34) == 1 && word(z + 0x20) == 0);
    assert(!memcmp(pre + 0x87280, post + 0x87280, 16));
    assert(!memcmp(pre + 0x87b4c, post + 0x87b4c, 8));
    assert(a[0x24] == z[0x24] && a[0x2c] == z[0x2c]);
    assert(half(a + 0x40) == half(z + 0x40) && word(a + 0x18) == word(z + 0x18));
    KiGame g, expected, restored, other, post_restored;
    project_pre(&g, pre, p);
    memcpy(&expected, &g, sizeof expected);
    project_post(&expected, post, p);
    restore(&g, &restored); /* Actual pre-boundary native codec owners. */
    checked(&g, &expected, p);
    project_pre(&other, pre, p);
    checked(&other, &expected, p);
    checked(&restored, &expected, p); /* No reseeding after restore/interleave. */
    restore(&g, &post_restored);
    assert(!memcmp(&g, &post_restored, sizeof g));
    printf("WALK_ORIGINAL_PAIR slot%u sourceStage%u nativeStage%u_RESET_OWNER "
           "world04:%08x->%08x world08:%08x->%08x phase38:%04x->%04x "
           "frame14:%02x->%02x source15:%02x->%02x_UNOWNED "
           "source3B:%02x->%02x_UNOWNED whole_native_canaries_codec_restore passed\n",
           p, pre[0x86238], g.simulation.stage, (unsigned)word(a + 4), (unsigned)word(z + 4),
           (unsigned)word(a + 8), (unsigned)word(z + 8), (unsigned)half(a + 0x38),
           (unsigned)half(z + 0x38), (unsigned)a[0x14], (unsigned)z[0x14], (unsigned)a[0x15],
           (unsigned)z[0x15], (unsigned)a[0x3b], (unsigned)z[0x3b]);
    free(pre);
    free(post);
    return 0;
}
