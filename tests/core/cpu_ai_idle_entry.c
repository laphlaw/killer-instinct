/* Standalone admitted066F8..067A8 cleanup, original-word PRE/RNG/POST
 * adapters and actual compiled banks. No source VM/default caller/Count. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <stdio.h>

static uint32_t word(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t half(const uint8_t *p) {
    return (uint16_t)(p[0] | (unsigned)p[1] << 8);
}

static int32_t signed_half(uint16_t v) {
    return v < 32768 ? (int32_t)v : (int32_t)v - 65536;
}

static int32_t signed_word(uint32_t v) {
    return v <= INT32_MAX ? (int32_t)v : -1 - (int32_t)~v;
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n == 94912 && ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static void restore(KiGame *out, const KiGame *g) {
    uint8_t bytes[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(g, bytes, sizeof bytes);
    assert(n && ki_game_load(out, bytes, n));
    same(out, g);
}

/* TEST-ONLY source boundary projection of named fields. Unrepresented actor
 * bytes stay in the retained oracle, not a product buffer or native reader. */
static void project(KiGame *g, unsigned p, const uint8_t *raw) {
    KiFighter *f = &g->simulation.fighters[p];
    KiCombatState *s = &g->combat.players[p];
    KiActorCommands *c = &g->combat.commands[p];
    KiGuardState *guard = &g->combat.guards[p];
    f->gravity = signed_half(half(raw + 0x3c));
    f->velocity_x_q8 = signed_half(half(raw + 0x28));
    f->motion_rate = half(raw + 0x40);
    f->script_rate = half(raw + 0x42);
    f->action_mask = half(raw + 0x50);
    f->command_mask = half(raw + 0x52);
    f->reaction_landing = (raw[0x2e] & 1) != 0;
    f->guard_interrupt = (raw[0x2e] & 2) != 0;
    f->recovery_protection = raw[0xa5];
    s->script = word(raw + 0x20);
    s->timer_q8 = signed_word(word(raw + 0x18));
    s->frame = raw[0x14];
    s->flags = raw[0x2c];
    s->group = word(raw + 0x34);
    s->hurt = raw[0x8b];
    s->command_gate = raw[0xa8];
    s->glow = raw[0x94];
    guard->selection = raw[0x88];
    guard->guard_class = raw[0x89];
    guard->block_script = word(raw + 0xb0);
    g->combat.base_rate[p] = word(raw + 0x4c);
    g->combat.base_group[p] = raw[0x1c];
    g->combat.cancels[p].mask = half(raw + 0x60);
    g->combat.cancels[p].pressed = half(raw + 0x62);
    g->combat.cancels[p].script = word(raw + 0x64);
    c->previous_reaction = raw[0x2d];
    c->attack_class = raw[0x8a];
    c->pending = raw[0xa9];
    c->priority = raw[0xaa];
    c->pending_metadata = raw[0xab];
    c->attack = raw[0xc0];
    c->defense = raw[0xcc];
    c->combo = raw[0xb8];
    c->links = raw[0xb9];
    c->absorb_enabled = raw[0xba];
    c->charge_count = raw[0xbb];
    c->render_flags = raw[0x95];
    c->resource_hidden = raw[0x96];
    c->glow_phase = raw[0x97];
}

static void semantic_canaries(KiGame *g, unsigned p) {
    KiCombatState *s = &g->combat.players[p];
    KiFighter *f = &g->simulation.fighters[p];
    s->active = 1;
    s->reaction = 3;
    s->air = 1;
    s->hit_life = 43;
    s->age = 29;
    s->action = 7;
    s->pending_attacks = 17;
    g->combat.guards[p].active = 1;
    g->combat.guards[p].block_group = 77;
    g->combat.guards[p].source = 7;
    g->combat.guards[p].held_source = 8;
    g->combat.guards[p].kind = 3;
    g->combat.guards[p].ticks = 9;
    f->combat_lock = true;
    f->action_visual = true;
    f->motion_controls = false;
    f->crouching = true;
    f->airborne = true;
    f->reaction_lock = true;
    f->action_group = 31;
    f->action_frame = 19;
    f->action_glow = 7;
    f->action_timer_q8 = 345;
    g->animation[p].rng_state = 0x98765432u;
}

typedef struct {
    KiGame *game;
    const KiGame *before_rng;
    unsigned slot, calls, successes, reads, fail_random, fail_read;
    unsigned mutate_character, mutate_rate, override_original;
    uint32_t word, shared, original, roots[12], addresses[4];
    unsigned widths[4];
} Run;

static bool draw(void *context, uint32_t *out) {
    Run *r = context;
    assert(!r->calls && !r->reads);
    ++r->calls;
    same(r->game, r->before_rng);
    if (r->fail_random) {
        *out = 0xdeadbeefu;
        return false;
    }
    ++r->successes;
    *out = r->word;
    r->shared = r->word;
    if (r->mutate_character) {
        r->game->simulation.fighters[r->slot].character = KI_CHARACTER_CINDER;
        r->game->hud.players[r->slot].character = KI_CHARACTER_CINDER;
    }
    if (r->mutate_rate) {
        r->game->combat.base_rate[r->slot] = 0xdeadbeefu;
    }
    return true;
}

static bool read_value(void *context, uint32_t address, unsigned width, uint32_t *out) {
    Run *r = context;
    assert(r->calls == 1 && r->successes == 1 && r->reads < 4);
    r->addresses[r->reads] = address;
    r->widths[r->reads++] = width;
    if (r->reads == r->fail_read) {
        *out = 0xfedcba98u;
        return false;
    }
    if (address == 0x8808bc00u + r->slot * 256u) {
        assert(width == 1);
        *out = r->override_original
                   ? r->original
                   : ki_character_original(r->game->simulation.fighters[r->slot].character);
        return true;
    }
    if (address > 0x88033a5cu && address <= 0x88033a88u) {
        assert(width == 4 && !(address & 3));
        *out = r->roots[(address - 0x88033a5cu) / 4];
        return true;
    }
    assert(width == 1 || width == 4);
    KiCombatAiHintHooks hooks = {0};
    uint32_t result = 0;
    for (unsigned i = 0; i < width; ++i) {
        uint8_t byte;
        if (!hint_script_byte(&hooks, address + i, &byte)) {
            *out = 0xfedcba98u;
            return false;
        }
        result |= (uint32_t)byte << (8 * i);
    }
    *out = result;
    return true;
}

static KiCombatIdleContext dependencies(Run *r) {
    return (KiCombatIdleContext){.base_rate_4c_available = true,
                                 .random = draw,
                                 .random_context = r,
                                 .read = read_value,
                                 .read_context = r};
}

static FILE *open_fixture(const char *dir, const char *name) {
    char path[4096];
    assert(snprintf(path, sizeof path, "%s/%s", dir, name) > 0);
    FILE *f = fopen(path, "rb");
    assert(f);
    return f;
}

static void roots_read(const char *dir, uint32_t roots[12]) {
    FILE *f = open_fixture(dir, "roots.txt");
    unsigned n, o, root, count, rows = 0;
    while (fscanf(f, "%x %x %x %x", &n, &o, &root, &count) == 4) {
        assert(n < KI_CHARACTER_COUNT && ki_character_original(n) == o && o && o < 12 && !roots[o]);
        roots[o] = root;
        KiCombatAiHintHooks hooks = {0};
        uint8_t byte;
        assert(hint_script_byte(&hooks, root, &byte) && byte == count);
        ++rows;
    }
    assert(feof(f) && fclose(f) == 0 && rows == 11);
}

static unsigned original_cases(const char *dir, uint32_t roots[12], uint8_t first[3][256]) {
    roots_read(dir, roots);
    FILE *table = open_fixture(dir, "corpus.txt"), *pre = open_fixture(dir, "pre.bin");
    FILE *rng = open_fixture(dir, "before-rng.bin"), *post = open_fixture(dir, "post.bin");
    KiGame base;
    assert(ki_game_reset_players(&base, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    unsigned row[16], rows = 0;
    while (fscanf(table, "%x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x", &row[0], &row[1],
                  &row[2], &row[3], &row[4], &row[5], &row[6], &row[7], &row[8], &row[9], &row[10],
                  &row[11], &row[12], &row[13], &row[14], &row[15]) == 16) {
        uint8_t raw[3][256];
        assert(fread(raw[0], 1, 256, pre) == 256);
        assert(fread(raw[1], 1, 256, rng) == 256 && fread(raw[2], 1, 256, post) == 256);
        if (!rows) {
            memcpy(first, raw, sizeof raw);
        }
        unsigned p = row[0], native = row[1];
        assert(p < 2 && native < KI_CHARACTER_COUNT);
        KiGame g = base;
        g.simulation.fighters[p].character = native;
        g.hud.players[p].character = native;
        semantic_canaries(&g, p);
        project(&g, p, raw[0]);
        KiGame during = g, expected = g;
        project(&during, p, raw[1]);
        project(&expected, p, raw[2]);
        Run r = {
            .game = &g, .before_rng = &during, .slot = p, .word = row[3], .shared = 0x87654321u};
        memcpy(r.roots, roots, sizeof r.roots);
        KiCombatIdleContext context = dependencies(&r);
        KiCombatIdleResult out =
            ki_combat_idle_enter_raw_state(&g.combat, &g.simulation, p, &context);
        assert(out.status == KI_COMBAT_IDLE_SELECTED && !out.source_address);
        assert(out.selection.status == KI_ANIMATION_IDLE_SELECTED &&
               out.selection.random_word == row[3]);
        assert(out.selection.root == row[4] && out.selection.index == row[6] &&
               out.selection.script == row[7]);
        assert(out.selection.next_source_pc == 0x880067a8u && r.calls == 1 && r.successes == 1 &&
               r.reads == 4);
        for (unsigned i = 0; i < 4; ++i) {
            assert(r.addresses[i] == row[8 + i * 2] && r.widths[i] == row[9 + i * 2]);
        }
        assert(r.shared == row[3]);
        same(&g, &expected);
        if (!(rows % 967)) {
            KiGame restored;
            restore(&restored, &g);
            same(&restored, &expected);
        }
        ++rows;
    }
    assert(feof(table) && rows == 5808 && fclose(table) == 0);
    assert(fgetc(pre) == EOF && fgetc(rng) == EOF && fgetc(post) == EOF);
    assert(!ferror(pre) && !ferror(rng) && !ferror(post));
    assert(fclose(pre) == 0 && fclose(rng) == 0 && fclose(post) == 0);
    return rows;
}

static void setup(KiGame *g, KiGame *during, KiGame *after, unsigned p, const uint8_t raw[3][256]) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    g->simulation.fighters[p].character = KI_CHARACTER_COMBO;
    g->hud.players[p].character = KI_CHARACTER_COMBO;
    semantic_canaries(g, p);
    project(g, p, raw[0]);
    *during = *g;
    *after = *g;
    project(during, p, raw[1]);
    project(after, p, raw[2]);
}

static void retry_rejected(KiGame *g, Run *r, KiCombatIdleContext *context, uint32_t source) {
    KiGame before = *g, restored;
    unsigned calls = r->calls, reads = r->reads;
    uint32_t shared = r->shared;
    KiCombatIdleResult again =
        ki_combat_idle_enter_raw_state(&g->combat, &g->simulation, r->slot, context);
    assert(again.status == KI_COMBAT_IDLE_STOPPED && again.source_address == source);
    assert(again.selection.status == KI_ANIMATION_IDLE_BAD_CONTEXT &&
           !again.selection.next_source_pc);
    same(g, &before);
    assert(r->calls == calls && r->reads == reads && r->shared == shared);
    restore(&restored, g);
    r->game = &restored;
    again =
        ki_combat_idle_enter_raw_state(&restored.combat, &restored.simulation, r->slot, context);
    assert(again.status == KI_COMBAT_IDLE_STOPPED && again.source_address == source);
    assert(again.selection.status == KI_ANIMATION_IDLE_BAD_CONTEXT);
    same(&restored, &before);
    assert(r->calls == calls && r->reads == reads && r->shared == shared);
    r->game = g;
}

static void failures(const uint32_t roots[12], const uint8_t raw[3][256]) {
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned failure = 0; failure < 10; ++failure) {
            KiGame g, during, after;
            setup(&g, &during, &after, p, raw);
            Run r = {
                .game = &g, .before_rng = &during, .slot = p, .word = 8, .shared = 0x87654321u};
            memcpy(r.roots, roots, sizeof r.roots);
            KiCombatIdleContext ctx = dependencies(&r);
            uint32_t pc = 0;
            KiCombatIdleStatus status;
            KiGame expected = g;
            if (failure == 0) {
                g.simulation.fighters[p].gravity = p ? -32769 : 32768;
                expected = g;
                pc = 0x880066fcu;
                status = KI_COMBAT_IDLE_UNSUPPORTED_OWNER;
            } else if (failure == 1) {
                ctx.base_rate_4c_available = false;
                expected.simulation.fighters[p].gravity = during.simulation.fighters[p].gravity;
                expected.simulation.fighters[p].action_mask =
                    expected.simulation.fighters[p].command_mask = 255;
                pc = 0x8800670cu;
                status = KI_COMBAT_IDLE_MISSING_BASE_RATE;
            } else if (failure == 2) {
                g.simulation.fighters[p].velocity_x_q8 = p ? 32768 : -32769;
                expected = during;
                expected.simulation.fighters[p].velocity_x_q8 =
                    g.simulation.fighters[p].velocity_x_q8;
                expected.simulation.fighters[p].motion_rate = g.simulation.fighters[p].motion_rate;
                expected.simulation.fighters[p].script_rate = g.simulation.fighters[p].script_rate;
                pc = 0x88006740u;
                status = KI_COMBAT_IDLE_UNSUPPORTED_OWNER;
            } else {
                expected = during;
                if (failure == 3) {
                    r.fail_random = 1;
                    pc = 0x88006744u;
                    status = KI_COMBAT_IDLE_UNSUPPORTED_RANDOM;
                } else if (failure == 4) {
                    ctx.random = NULL;
                    pc = 0x88006744u;
                    status = KI_COMBAT_IDLE_UNSUPPORTED_RANDOM;
                } else if (failure == 9) {
                    ctx.read = NULL;
                    pc = 0x8800674cu;
                    status = KI_COMBAT_IDLE_UNSUPPORTED_DATA;
                } else {
                    const uint32_t pcs[] = {0x8800674cu, 0x88006760u, 0x88006764u, 0x88006778u};
                    r.fail_read = failure - 4;
                    pc = pcs[r.fail_read - 1];
                    status = KI_COMBAT_IDLE_UNSUPPORTED_DATA;
                }
            }
            expected.combat.players[p].error = pc;
            KiCombatIdleResult out =
                ki_combat_idle_enter_raw_state(&g.combat, &g.simulation, p, &ctx);
            assert(out.status == status && out.source_address == pc &&
                   !out.selection.next_source_pc);
            assert(out.selection.status == (failure < 3   ? KI_ANIMATION_IDLE_BAD_CONTEXT
                                            : failure < 5 ? KI_ANIMATION_IDLE_UNSUPPORTED_RANDOM
                                                          : KI_ANIMATION_IDLE_UNSUPPORTED_READ));
            same(&g, &expected);
            assert(r.calls == (failure < 3 || failure == 4 ? 0u : 1u));
            assert(r.successes == (failure >= 5 ? 1u : 0u));
            assert(r.reads == (failure >= 5 && failure <= 8 ? failure - 4 : 0u));
            assert(r.shared == (failure >= 5 ? 8u : 0x87654321u));
            retry_rejected(&g, &r, &ctx, pc);
        }
    }
    for (unsigned p = 0; p < 2; ++p) {
        KiGame g, during, after;
        setup(&g, &during, &after, p, raw);
        g.combat.players[p].error = 0x880079bcu;
        KiGame before = g;
        Run r = {.game = &g, .before_rng = &during, .slot = p};
        KiCombatIdleContext ctx = dependencies(&r);
        KiCombatIdleResult out = ki_combat_idle_enter_raw_state(&g.combat, &g.simulation, p, &ctx);
        assert(out.status == KI_COMBAT_IDLE_STOPPED && out.source_address == 0x880079bcu);
        assert(out.selection.status == KI_ANIMATION_IDLE_BAD_CONTEXT && !r.calls && !r.reads);
        same(&g, &before);
        const KiCombatIdleResult bad[] = {
            ki_combat_idle_enter_raw_state(NULL, &g.simulation, p, &ctx),
            ki_combat_idle_enter_raw_state(&g.combat, NULL, p, &ctx),
            ki_combat_idle_enter_raw_state(&g.combat, &g.simulation, 2, &ctx),
            ki_combat_idle_enter_raw_state(&g.combat, &g.simulation, p, NULL)};
        for (unsigned i = 0; i < 4; ++i) {
            assert(bad[i].status == KI_COMBAT_IDLE_BAD_CONTEXT && !bad[i].source_address &&
                   bad[i].selection.status == KI_ANIMATION_IDLE_BAD_CONTEXT &&
                   !bad[i].selection.next_source_pc);
        }
        same(&g, &before);
        assert(!r.calls && !r.reads);
    }
}

static void callback_owners(const uint32_t roots[12], const uint8_t raw[3][256]) {
    for (unsigned p = 0; p < 2; ++p) {
        KiGame g, during, after, noise;
        setup(&g, &during, &after, p, raw);
        Run r = {.game = &g,
                 .before_rng = &during,
                 .slot = p,
                 .word = 8,
                 .shared = 0x12345678u,
                 .mutate_character = 1,
                 .mutate_rate = 1};
        memcpy(r.roots, roots, sizeof r.roots);
        KiCombatIdleContext ctx = dependencies(&r);
        KiCombatIdleResult out = ki_combat_idle_enter_raw_state(&g.combat, &g.simulation, p, &ctx);
        after.simulation.fighters[p].character = KI_CHARACTER_CINDER;
        after.hud.players[p].character = KI_CHARACTER_CINDER;
        after.combat.base_rate[p] = 0xdeadbeefu;
        assert(out.status == KI_COMBAT_IDLE_SELECTED && out.selection.index == 2 && r.calls == 1 &&
               r.reads == 4);
        assert(out.selection.root == roots[ki_character_original(KI_CHARACTER_CINDER)]);
        same(&g, &after);
        assert(r.shared == 8);
        KiGame restored;
        restore(&restored, &g);
        same(&restored, &after);
        setup(&noise, &during, &after, 1 - p, raw);
        Run other = {.game = &noise, .before_rng = &during, .slot = 1 - p, .word = 0};
        memcpy(other.roots, roots, sizeof other.roots);
        KiCombatIdleContext otherctx = dependencies(&other);
        assert(ki_combat_idle_enter_raw_state(&noise.combat, &noise.simulation, 1 - p, &otherctx)
                   .status == KI_COMBAT_IDLE_SELECTED);
        same(&g, &restored);
        assert(r.shared == 8 && other.shared == 0);
        /* Unsupported actor byte is observed only after its successful draw. */
        setup(&g, &during, &after, p, raw);
        r = (Run){.game = &g,
                  .before_rng = &during,
                  .slot = p,
                  .word = 0,
                  .override_original = 1,
                  .original = 0};
        memcpy(r.roots, roots, sizeof r.roots);
        ctx = dependencies(&r);
        out = ki_combat_idle_enter_raw_state(&g.combat, &g.simulation, p, &ctx);
        assert(out.status == KI_COMBAT_IDLE_UNSUPPORTED_DATA && out.source_address == 0x8800674cu);
        assert(out.selection.status == KI_ANIMATION_IDLE_UNSUPPORTED_CHARACTER && r.calls == 1 &&
               r.reads == 1);
        during.combat.players[p].error = 0x8800674cu;
        same(&g, &during);
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    uint32_t roots[12] = {0};
    uint8_t raw[3][256];
    unsigned rows = original_cases(argv[1], roots, raw);
    failures(roots, raw);
    callback_owners(roots, raw);
    printf("PASS checked idle entry: %u original cases, partial/retry/codec/interleave, "
           "localcursor only\n",
           rows);
    return 0;
}
