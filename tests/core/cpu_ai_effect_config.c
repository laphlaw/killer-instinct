/* Original-word00398..003CC fixture; standalone owner only, no Game/codec. */
#include "core/effects/effect_config.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum {
    INITIAL20,
    INITIAL21,
    FIRST,
    SECOND,
    WORD,
    FAIL,
    STATUS,
    PC,
    ADDRESS,
    OUT20,
    OUT21,
    OUTWORD,
    CALLS,
    HW_COMPLETED,
    HEADER
};

typedef struct {
    uint32_t h[HEADER], call[3][6];
} Case;

typedef struct {
    KiEffectConfig *state;
    const Case *row;
    unsigned calls, cursor;
    uint8_t samples[2];
} Reader;

static void owners(const KiEffectConfig *s, const Case *r) {
    assert(s->dc20 == r->h[OUT20] && s->dc21 == r->h[OUT21]);
}

static const uint32_t *observe(Reader *r, unsigned role, uint32_t pc, uint32_t address) {
    assert(r->calls < r->row->h[CALLS]);
    const uint32_t *event = r->row->call[r->calls++];
    assert(event[0] == role && event[1] == pc && event[2] == address);
    assert(r->state->dc20 == event[3] && r->state->dc21 == event[4]);
    return event;
}

static bool dsw(void *u, uint32_t pc, uint8_t *out) {
    Reader *r = u;
    unsigned role = pc == 0x8800039cu ? 0 : 1;
    assert(pc == 0x8800039cu || pc == 0x880003b4u);
    const uint32_t *event = observe(r, role, pc, 0xb00000a0u);
    assert(r->cursor == role && r->samples[r->cursor] == event[5]);
    if (r->row->h[FAIL] == role) {
        *out = 0xadu;
        return false;
    }
    *out = r->samples[r->cursor++];
    return true;
}

static bool word6208(void *u, uint32_t *out) {
    Reader *r = u;
    const uint32_t *event = observe(r, 2, 0x880003bcu, 0x88086208u);
    assert(r->cursor == 2);
    if (r->row->h[FAIL] == 2) {
        *out = 0xf00d1234u;
        return false;
    }
    *out = event[5];
    return true;
}

static Reader reader(KiEffectConfig *s, const Case *r) {
    Reader x = {.state = s, .row = r, .samples = {(uint8_t)r->h[FIRST], (uint8_t)r->h[SECOND]}};
    return x;
}

static KiEffectConfig preimage(const Case *r) {
    return (KiEffectConfig){(uint8_t)r->h[INITIAL20], (uint8_t)r->h[INITIAL21]};
}

static KiEffectConfigResult call(Reader *r) {
    KiEffectConfigBorrow b = {dsw, word6208, r};
    return ki_effect_config_sample_checked(r->state, &b);
}

static void result(const KiEffectConfigResult *x, const Case *r) {
    assert((unsigned)x->status == r->h[STATUS] && x->source_pc == r->h[PC] &&
           x->read_address == r->h[ADDRESS] && x->word_6208 == r->h[OUTWORD]);
}

static void family(const Case *g, const Case *noise) {
    for (unsigned fail = 0; fail < 4; ++fail) {
        struct {
            uint64_t before;
            KiEffectConfig state;
            uint64_t after;
        } guarded = {UINT64_C(0x0123456789abcdef), preimage(&g[fail]),
                     UINT64_C(0xfedcba9876543210)};

        Reader r = reader(&guarded.state, &g[fail]);
        KiEffectConfigResult x = call(&r);
        result(&x, &g[fail]);
        owners(&guarded.state, &g[fail]);
        assert(r.calls == g[fail].h[CALLS] && r.cursor == g[fail].h[HW_COMPLETED]);
        assert(guarded.before == UINT64_C(0x0123456789abcdef) &&
               guarded.after == UINT64_C(0xfedcba9876543210));
        KiEffectConfig stopped = guarded.state;
        unsigned cursor = r.cursor;
        KiEffectConfig other = preimage(noise);
        Reader nr = reader(&other, noise);
        KiEffectConfigResult nx = call(&nr);
        result(&nx, noise);
        owners(&other, noise);
        assert(!memcmp(&stopped, &guarded.state, sizeof stopped) && r.cursor == cursor);
        /* Restore both owner bytes and external input cursor, then rebind.
         * This is a standalone copied checkpoint; no Game codec/resume API. */
        guarded.state = preimage(&g[3]);
        Reader rebound = reader(&guarded.state, &g[3]);
        x = call(&rebound);
        result(&x, &g[3]);
        owners(&guarded.state, &g[3]);
        assert(rebound.calls == 3 && rebound.cursor == 2);
        owners(&other, noise);
    }
}

static bool null_dsw(void *u, uint32_t pc, uint8_t *out) {
    assert(!u);
    assert(pc == 0x8800039cu || pc == 0x880003b4u);
    *out = pc == 0x8800039cu ? 3 : 0x20;
    return true;
}

static bool null_word(void *u, uint32_t *out) {
    assert(!u);
    *out = 0x80000000u;
    return true;
}

static void missing_and_admission(const Case *g) {
    KiEffectConfig s = preimage(g), saved = s;
    Reader r = reader(&s, &g[3]);
    KiEffectConfigBorrow b = {dsw, word6208, &r};
    KiEffectConfigResult x = ki_effect_config_sample_checked(NULL, &b);
    assert(x.status == KI_EFFECT_CONFIG_BAD_CONTEXT && x.source_pc == 0x88000398u &&
           !x.read_address && !x.word_6208 && !r.calls && !r.cursor &&
           !memcmp(&s, &saved, sizeof s));
    x = ki_effect_config_sample_checked(&s, NULL);
    result(&x, &g[0]);
    owners(&s, &g[0]);
    assert(!r.calls && !r.cursor);
    b.read_dsw_byte = NULL;
    x = ki_effect_config_sample_checked(&s, &b);
    result(&x, &g[0]);
    owners(&s, &g[0]);
    assert(!r.calls && !r.cursor);
    s = preimage(g);
    r = reader(&s, &g[3]);
    b = (KiEffectConfigBorrow){dsw, NULL, &r};
    x = ki_effect_config_sample_checked(&s, &b);
    result(&x, &g[2]);
    owners(&s, &g[2]);
    assert(r.calls == 2 && r.cursor == 2);
    /* NULL opaque context is valid, independent of missing callbacks. */
    s = (KiEffectConfig){127, 128};
    b = (KiEffectConfigBorrow){null_dsw, null_word, NULL};
    x = ki_effect_config_sample_checked(&s, &b);
    assert(x.status == KI_EFFECT_CONFIG_COMPLETE && x.source_pc == 0x880003ccu && !x.read_address &&
           x.word_6208 == 0x80000000u && s.dc20 == 3 && !s.dc21);
}

static bool read_case(FILE *f, Case *r) {
    if (fscanf(f, "%u", &r->h[0]) != 1) {
        return false;
    }
    for (unsigned i = 1; i < HEADER; ++i) {
        assert(fscanf(f, "%u", &r->h[i]) == 1);
    }
    assert(r->h[CALLS] <= 3 && r->h[FAIL] <= 3);
    for (unsigned i = 0; i < r->h[CALLS]; ++i) {
        for (unsigned j = 0; j < 6; ++j) {
            assert(fscanf(f, "%u", &r->call[i][j]) == 1);
        }
    }
    return true;
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "r");
    assert(f);
    Case g[4], noise = {0};
    unsigned families = 0;
    while (read_case(f, &g[0])) {
        for (unsigned i = 1; i < 4; ++i) {
            assert(read_case(f, &g[i]));
        }
        for (unsigned i = 0; i < 4; ++i) {
            assert(g[i].h[FAIL] == i);
        }
        if (!families) {
            noise = g[3];
        }
        family(g, &noise);
        missing_and_admission(g);
        ++families;
    }
    assert(!ferror(f) && feof(f) && fclose(f) == 0 && families == 544);
    printf("effect config: %u original-word cases/13words, independent checkedDSW+mandatory6208, "
           "exact partial publications/rawpreimages/poison+NULL reads, %u standalone "
           "restored+rebound/interleaved boundaries PASS; no Game/codec/provider/default/session "
           "claim\n",
           families * 4, families * 4);
    return 0;
}
