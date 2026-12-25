/* Combined canonical owners only. CLI BANK V70_STREAM PALETTE_CASES CONFIG_CASES. */
#include "checkpoint_version.h"
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    OLD_BYTES = 94896,
    BYTES = 94912,
    CACHE = 94896,
    SCRATCH = 94900,
    DC20 = 94904,
    DC21 = 94908
};

static const uint32_t words[] = {0,          1,          0x7fffffff, 0x80000000,
                                 0xffffffff, 0x12345678, 0x88094b04, 0x01020304};
static const uint8_t bytes[] = {0, 1, 3, 32, 127, 128, 255, 17};

static uint32_t get(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

static void digest(uint8_t *p) {
    uint32_t h = 2166136261u;
    for (unsigned i = 16; i < BYTES; ++i) {
        h = (h ^ p[i]) * 16777619u;
    }
    put(p + 12, h);
}

static void init(KiGame *g) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
}

static void save(const KiGame *g, uint8_t *p) {
    assert(ki_game_save(g, p, BYTES) == BYTES && get(p) == 0x5347494b &&
           get(p + 4) == CHECKPOINT_VERSION && get(p + 8) == BYTES);
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[BYTES], y[BYTES];
    save(a, x);
    save(b, y);
    assert(!memcmp(x, y, sizeof x));
}

static void reject(KiGame *g, const void *p, size_t n) {
    KiGame before = *g;
    assert(!ki_game_load(g, p, n) && !memcmp(g, &before, sizeof before));
}

static void seed(KiGame *g, unsigned n) {
    g->palette_commands.source_cache_359c8 = words[n % 8];
    g->palette_commands.scratch_01 = bytes[(n + 1) % 8];
    g->palette_commands.scratch_49 = bytes[(n + 3) % 8];
    g->effect_config.dc20 = bytes[(n + 5) % 8];
    g->effect_config.dc21 = bytes[(n + 7) % 8];
}

static void codec(void) {
    KiGame a, b;
    init(&a);
    uint8_t wire[BYTES], copy[BYTES], back[BYTES];
    assert(ki_game_save(&a, NULL, 0) == BYTES);
    for (unsigned n = 0; n < 8; ++n) {
        seed(&a, n);
        KiGame before = a;
        save(&a, wire);
        assert(!memcmp(&a, &before, sizeof a));
        assert(get(wire + CACHE) == a.palette_commands.source_cache_359c8 &&
               get(wire + SCRATCH) == ((uint32_t)a.palette_commands.scratch_01 |
                                       (uint32_t)a.palette_commands.scratch_49 << 8));
        assert(get(wire + DC20) == a.effect_config.dc20 &&
               get(wire + DC21) == a.effect_config.dc21);
        assert(ki_game_load(&b, wire, sizeof wire));
        same(&a, &b);
    }
    /* Every appended byte has an explicit raw-data or reserved/range policy. */
    for (unsigned i = 0; i < 16; ++i) {
        memcpy(copy, wire, sizeof copy);
        copy[OLD_BYTES + i] ^= 0x80;
        digest(copy);
        bool raw = i < 6 || i == 8 || i == 12;
        if (raw) {
            assert(ki_game_load(&b, copy, sizeof copy));
            save(&b, back);
            assert(!memcmp(copy, back, sizeof copy));
        } else {
            reject(&b, copy, sizeof copy);
        }
    }
    for (unsigned off = DC20; off <= DC21; off += 4) {
        for (unsigned n = 0; n < 2; ++n) {
            memcpy(copy, wire, sizeof copy);
            put(copy + off, n ? 0xffffffff : 256);
            digest(copy);
            reject(&b, copy, sizeof copy);
        }
    }
    reject(&b, NULL, sizeof wire);
    reject(&b, wire, sizeof wire - 1);
    memcpy(copy, wire, sizeof copy);
    put(copy + 4, 70);
    reject(&b, copy, sizeof copy);
    memcpy(copy, wire, sizeof copy);
    put(copy + 8, BYTES - 4);
    reject(&b, copy, sizeof copy);
    memcpy(copy, wire, sizeof copy);
    copy[12] ^= 1;
    reject(&b, copy, sizeof copy);
    /* Earlier v69 reserved half remains checked, independent of the new pair. */
    memcpy(copy, wire, sizeof copy);
    put(copy + 94756, 0x10000);
    digest(copy);
    reject(&b, copy, sizeof copy);
    memset(copy, 0xa5, sizeof copy);
    assert(!ki_game_save(&a, copy, sizeof copy - 1));
    for (unsigned i = 0; i < sizeof copy; ++i) {
        assert(copy[i] == 0xa5);
    }
}

static unsigned prior(const uint8_t *bank, const char *path) {
    FILE *f = fopen(path, "rb");
    assert(f);
    uint8_t old[OLD_BYTES], wire[BYTES], back[BYTES];
    unsigned n = 0;
    while (fread(old, 1, sizeof old, f) == sizeof old) {
        assert(get(old) == 0x5347494b && get(old + 4) == 70 && get(old + 8) == OLD_BYTES);
        uint32_t h = 2166136261u;
        for (unsigned i = 16; i < sizeof old; ++i) {
            h = (h ^ old[i]) * 16777619u;
        }
        assert(h == get(old + 12));
        KiGame a, b, noise;
        init(&a);
        reject(&a, old, sizeof old);
        /* Test-only preservation adapter; production has no old-format loader. */
        memcpy(wire, old, sizeof old);
        memset(wire + OLD_BYTES, 0, BYTES - OLD_BYTES);
        put(wire + 4, CHECKPOINT_VERSION);
        put(wire + 8, BYTES);
        digest(wire);
        assert(ki_game_load(&a, wire, sizeof wire));
        save(&a, back);
        assert(!memcmp(wire, back, sizeof wire) && !memcmp(back + 16, old + 16, OLD_BYTES - 16));
        assert(!a.palette_commands.source_cache_359c8 && !a.palette_commands.scratch_01 &&
               !a.palette_commands.scratch_49 && !a.effect_config.dc20 && !a.effect_config.dc21);
        assert(ki_game_load(&b, wire, sizeof wire));
        init(&noise);
        for (unsigned tick = 0; tick < 100; ++tick) {
            if (tick == 19 || tick == 63) {
                save(&a, wire);
                assert(ki_game_load(&b, wire, sizeof wire));
            }
            KiTickInput in = {.tick = a.simulation.tick};
            assert(ki_game_step(&a, bank, &in));
            KiTickInput other = {.tick = noise.simulation.tick};
            assert(ki_game_step(&noise, bank, &other));
            assert(ki_game_step(&b, bank, &in));
            same(&a, &b);
        }
        ++n;
    }
    assert(!ferror(f) && feof(f) && fclose(f) == 0 && n == 4);
    return n;
}

static void retained(const uint8_t *bank) {
    KiGame a, b, noise;
    init(&a);
    init(&noise);
    assert(!a.palette_commands.source_cache_359c8 && !a.palette_commands.scratch_01 &&
           !a.palette_commands.scratch_49 && !a.effect_config.dc20 && !a.effect_config.dc21);
    seed(&a, 5);
    seed(&noise, 2);
    a.combat.freeze_ticks = 6;
    KiGame default_path = a;
    memset(&default_path.palette_commands, 0, sizeof default_path.palette_commands);
    memset(&default_path.effect_config, 0, sizeof default_path.effect_config);
    uint8_t wire[BYTES], default_wire[BYTES];
    save(&a, wire);
    assert(ki_game_load(&b, wire, sizeof wire));
    KiGame fields = a;
    for (unsigned tick = 0; tick < 100; ++tick) {
        if (tick == 20 || tick == 63) {
            save(&a, wire);
            assert(ki_game_load(&b, wire, sizeof wire));
        }
        KiTickInput in = {.tick = a.simulation.tick};
        assert(ki_game_step(&a, bank, &in));
        KiTickInput other = {.tick = noise.simulation.tick};
        assert(ki_game_step(&noise, bank, &other));
        assert(ki_game_step(&b, bank, &in));
        same(&a, &b);
        assert(ki_game_step(&default_path, bank, &in));
        save(&a, wire);
        save(&default_path, default_wire);
        assert(!memcmp(wire + 16, default_wire + 16, OLD_BYTES - 16));
        assert(a.palette_commands.source_cache_359c8 ==
                   fields.palette_commands.source_cache_359c8 &&
               a.palette_commands.scratch_01 == fields.palette_commands.scratch_01 &&
               a.palette_commands.scratch_49 == fields.palette_commands.scratch_49 &&
               a.effect_config.dc20 == fields.effect_config.dc20 &&
               a.effect_config.dc21 == fields.effect_config.dc21);
    }
    assert(!a.combat.freeze_ticks);
    /* Per-actor allocation/deletion cannot clear these shared owners. */
    for (unsigned full = 0; full < 2; ++full) {
        for (unsigned i = 2; i < 32; ++i) {
            a.effects.actors[i].type = full ? 1 : 0;
        }
        KiGame expected = a;
        unsigned slot = ki_effects_allocate(&a.effects);
        assert(slot == (full ? 31 : 2));
        memset(&expected.effects.actors[slot], 0, sizeof(KiEffect));
        same(&a, &expected);
        a.effects.actors[slot].type = 31;
        a.effects.actors[slot].timer = 31;
        ki_effects_tick_actors(&a.effects, bank, &a.simulation, NULL, NULL);
        assert(a.palette_commands.source_cache_359c8 ==
                   fields.palette_commands.source_cache_359c8 &&
               a.palette_commands.scratch_49 == fields.palette_commands.scratch_49 &&
               a.effect_config.dc20 == fields.effect_config.dc20 &&
               a.effect_config.dc21 == fields.effect_config.dc21);
    }
}

enum {
    PKIND,
    PGP,
    PTABLE,
    PSOURCE,
    PPRECACHE,
    PPRE01,
    PPRE49,
    PFAIL,
    PSTATUS,
    PPOSTCACHE,
    PPOST01,
    PPOST49,
    PSELECTED,
    PPC,
    PADDRESS,
    PGROUPS,
    PPUB,
    PPUBPC,
    PPUBADDRESS,
    PPUBVALUE,
    PCALLS,
    PH
};

typedef struct {
    uint32_t h[PH], call[66][8];
} PaletteCase;

typedef struct {
    KiGame *g;
    KiGame before;
    const PaletteCase *row;
    unsigned calls;
} PaletteReader;

static const uint32_t *palette_observe(PaletteReader *r, unsigned kind, uint32_t address) {
    assert(r->calls < r->row->h[PCALLS]);
    const uint32_t *o = r->row->call[r->calls++];
    assert(o[0] == kind && o[1] == address);
    KiGame expected = r->before;
    expected.palette_commands.source_cache_359c8 = o[4];
    expected.palette_commands.scratch_01 = (uint8_t)o[5];
    expected.palette_commands.scratch_49 = (uint8_t)o[6];
    assert(!memcmp(&expected, r->g, sizeof expected));
    return o;
}

static bool palette64(void *u, uint32_t address, uint64_t *out) {
    const uint32_t *o = palette_observe(u, 3, address);
    *out = o[7] ? ((uint64_t)o[2] | (uint64_t)o[3] << 32) : UINT64_C(0xf00ddeadbeefccaa);
    return o[7] != 0;
}

static bool palette32(void *u, uint32_t address, uint32_t *out) {
    PaletteReader *r = u;
    assert(r->calls < r->row->h[PCALLS]);
    unsigned role = r->row->call[r->calls][0];
    assert(role == 1 || role == 2);
    const uint32_t *o = palette_observe(r, role, address);
    *out = o[7] ? o[2] : 0xf00ddead;
    return o[7] != 0;
}

static bool palette_base(void *u, uint32_t *out) {
    const uint32_t *o = palette_observe(u, 0, 0x880359dcu);
    *out = o[7] ? o[2] : 0xf00ddead;
    return o[7] != 0;
}

static KiPaletteCommandResult palette_call(PaletteReader *r) {
    KiPaletteCommandState *s = &r->g->palette_commands;
    switch (r->row->h[PKIND]) {
    case 0:
        return ki_palette_copy_row_projection(s, r->row->h[PGP], palette64, r);
    case 1:
        return ki_palette_copy_pointer_projection(s, r->row->h[PGP], palette32, r);
    case 2:
        return ki_palette_copy_table_projection(s, r->row->h[PGP], palette_base, r, palette32, r);
    default:
        assert(r->row->h[PKIND] == 3);
        return ki_palette_gray_projection(s);
    }
}

static void palette_endpoint(const PaletteReader *r, const KiPaletteCommandResult *d) {
    const uint32_t *h = r->row->h;
    assert((unsigned)d->status == h[PSTATUS] && d->raw_gp == h[PGP] &&
           d->selected_source == h[PSELECTED] && d->source_pc == h[PPC] &&
           d->read_address == h[PADDRESS] && d->completed_groups == h[PGROUPS] &&
           (unsigned)d->last_publication == h[PPUB] && d->publication_pc == h[PPUBPC] &&
           d->publication_address == h[PPUBADDRESS] && d->publication_value == h[PPUBVALUE] &&
           r->calls == h[PCALLS]);
    KiGame expected = r->before;
    expected.palette_commands.source_cache_359c8 = h[PPOSTCACHE];
    expected.palette_commands.scratch_01 = (uint8_t)h[PPOST01];
    expected.palette_commands.scratch_49 = (uint8_t)h[PPOST49];
    same(&expected, r->g);
}

static bool config_noise_dsw(void *u, uint32_t pc, uint8_t *v) {
    (void)u;
    *v = pc == 0x8800039cu ? 3 : 0;
    return true;
}

static bool config_noise_word(void *u, uint32_t *v) {
    (void)u;
    *v = 0xffffffff;
    return true;
}

static unsigned palette_cases(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    PaletteCase c;
    unsigned n = 0;
    while (fscanf(f, "%u", &c.h[0]) == 1) {
        for (unsigned i = 1; i < PH; ++i) {
            assert(fscanf(f, "%u", &c.h[i]) == 1);
        }
        assert(c.h[PCALLS] <= 66);
        for (unsigned i = 0; i < c.h[PCALLS]; ++i) {
            for (unsigned j = 0; j < 8; ++j) {
                assert(fscanf(f, "%u", &c.call[i][j]) == 1);
            }
        }
        KiGame a, b, noise;
        init(&a);
        init(&noise);
        seed(&a, 3);
        a.palette_commands.source_cache_359c8 = c.h[PPRECACHE];
        a.palette_commands.scratch_01 = (uint8_t)c.h[PPRE01];
        a.palette_commands.scratch_49 = (uint8_t)c.h[PPRE49];
        uint8_t wire[BYTES];
        save(&a, wire);
        assert(ki_game_load(&b, wire, sizeof wire));
        PaletteReader r = {.g = &a, .before = a, .row = &c};
        KiPaletteCommandResult d = palette_call(&r);
        palette_endpoint(&r, &d);
        KiGame finished = a;
        KiEffectConfigBorrow cb = {config_noise_dsw, config_noise_word, NULL};
        assert(ki_effect_config_sample_checked(&noise.effect_config, &cb).status ==
               KI_EFFECT_CONFIG_COMPLETE);
        same(&a, &finished);
        PaletteReader rr = {.g = &b, .before = b, .row = &c};
        KiPaletteCommandResult rd = palette_call(&rr);
        palette_endpoint(&rr, &rd);
        assert(!memcmp(&d, &rd, sizeof d));
        same(&a, &b);
        save(&a, wire);
        assert(ki_game_load(&b, wire, sizeof wire));
        same(&a, &b);
        ++n;
    }
    assert(!ferror(f) && feof(f) && fclose(f) == 0 && n == 29);
    return n;
}

enum {
    CINITIAL20,
    CINITIAL21,
    CFIRST,
    CSECOND,
    CWORD,
    CFAIL,
    CSTATUS,
    CPC,
    CADDRESS,
    COUT20,
    COUT21,
    COUTWORD,
    CCALLS,
    CHW,
    CH
};

typedef struct {
    uint32_t h[CH], call[3][6];
} ConfigCase;

typedef struct {
    KiGame *g;
    KiGame before;
    const ConfigCase *row;
    unsigned calls, cursor;
} ConfigReader;

static const uint32_t *config_observe(ConfigReader *r, unsigned role, uint32_t pc,
                                      uint32_t address) {
    assert(r->calls < r->row->h[CCALLS]);
    const uint32_t *o = r->row->call[r->calls++];
    assert(o[0] == role && o[1] == pc && o[2] == address);
    KiGame expected = r->before;
    expected.effect_config.dc20 = (uint8_t)o[3];
    expected.effect_config.dc21 = (uint8_t)o[4];
    assert(!memcmp(&expected, r->g, sizeof expected));
    return o;
}

static bool config_dsw(void *u, uint32_t pc, uint8_t *v) {
    ConfigReader *r = u;
    unsigned role = pc == 0x8800039cu ? 0 : 1;
    const uint32_t *o = config_observe(r, role, pc, 0xb00000a0u);
    assert(r->cursor == role);
    if (r->row->h[CFAIL] == role) {
        *v = 0xee;
        return false;
    }
    *v = (uint8_t)o[5];
    ++r->cursor;
    return true;
}

static bool config_word(void *u, uint32_t *v) {
    ConfigReader *r = u;
    const uint32_t *o = config_observe(r, 2, 0x880003bcu, 0x88086208u);
    assert(r->cursor == 2);
    if (r->row->h[CFAIL] == 2) {
        *v = 0xdeadbeef;
        return false;
    }
    *v = o[5];
    return true;
}

static KiEffectConfigResult config_call(ConfigReader *r) {
    KiEffectConfigBorrow b = {config_dsw, config_word, r};
    return ki_effect_config_sample_checked(&r->g->effect_config, &b);
}

static void config_endpoint(const ConfigReader *r, const KiEffectConfigResult *d) {
    const uint32_t *h = r->row->h;
    assert((unsigned)d->status == h[CSTATUS] && d->source_pc == h[CPC] &&
           d->read_address == h[CADDRESS] && d->word_6208 == h[COUTWORD] && r->calls == h[CCALLS] &&
           r->cursor == h[CHW]);
    KiGame expected = r->before;
    expected.effect_config.dc20 = (uint8_t)h[COUT20];
    expected.effect_config.dc21 = (uint8_t)h[COUT21];
    same(&expected, r->g);
}

static unsigned config_cases(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    ConfigCase c;
    unsigned n = 0;
    while (fscanf(f, "%u", &c.h[0]) == 1) {
        for (unsigned i = 1; i < CH; ++i) {
            assert(fscanf(f, "%u", &c.h[i]) == 1);
        }
        assert(c.h[CCALLS] <= 3);
        for (unsigned i = 0; i < c.h[CCALLS]; ++i) {
            for (unsigned j = 0; j < 6; ++j) {
                assert(fscanf(f, "%u", &c.call[i][j]) == 1);
            }
        }
        KiGame a, b, noise;
        init(&a);
        init(&noise);
        seed(&a, 6);
        a.effect_config.dc20 = (uint8_t)c.h[CINITIAL20];
        a.effect_config.dc21 = (uint8_t)c.h[CINITIAL21];
        uint8_t wire[BYTES];
        save(&a, wire);
        assert(ki_game_load(&b, wire, sizeof wire));
        ConfigReader r = {.g = &a, .before = a, .row = &c};
        KiEffectConfigResult d = config_call(&r);
        config_endpoint(&r, &d);
        KiGame finished = a;
        KiPaletteCommandResult nd =
            ki_palette_copy_row_projection(&noise.palette_commands, 74, NULL, NULL);
        assert(nd.status == KI_PALETTE_COMMAND_STOPPED);
        same(&a, &finished);
        ConfigReader rr = {.g = &b, .before = b, .row = &c};
        KiEffectConfigResult rd = config_call(&rr);
        config_endpoint(&rr, &rd);
        assert(!memcmp(&d, &rd, sizeof d));
        same(&a, &b);
        save(&a, wire);
        assert(ki_game_load(&b, wire, sizeof wire));
        same(&a, &b);
        ++n;
    }
    assert(!ferror(f) && feof(f) && fclose(f) == 0 && n == 64);
    return n;
}

int main(int argc, char **argv) {
    assert(argc == 5);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank && fread(bank, 1, KI_FX_BYTES, f) == KI_FX_BYTES && fclose(f) == 0);
    codec();
    retained(bank);
    unsigned p = palette_cases(argv[3]), c = config_cases(argv[4]), old = prior(bank, argv[2]);
    free(bank);
    printf("presentation owners71: all16wirebytes/rawcache+01/49+DC20/DC21/transactional policies, "
           "%upalette+%uconfig source-qualified Game-backed partial/restore/interleave, %u "
           "actual70payloads/400default suffix+100freeze ticks PASS; no automatic "
           "producer/provider/reset/binder/render acceptance\n",
           p, c, old);
    return 0;
}
