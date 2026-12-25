#include "core/audio/character_sound.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define CASES 3333
#define EVENTS 256

typedef struct {
    uint32_t width, address, value, ok;
} Event;

typedef struct {
    uint32_t f[17];
    Event e[EVENTS];
} Case;

static Case cases[CASES];

typedef struct {
    const Case *c;
    unsigned next, requests;
    uint32_t shared, expected_shared, count;
    bool mix;
} Context;

static const Case *null_case;
static unsigned null_next;

static Event next(Context *c, unsigned width, uint32_t address) {
    assert(c->next < c->c->f[16]);
    assert(c->shared == c->expected_shared);
    Event e = c->c->e[c->next++];
    assert(e.width == width && e.address == address);
    return e;
}

static bool read32(void *u, uint32_t address, uint32_t *out) {
    Context *c = u;
    Event e = next(c, 4, address);
    *out = e.ok ? e.value : 0xf00dcafeu;
    return e.ok != 0;
}

static bool read16(void *u, uint32_t address, uint16_t *out) {
    Context *c = u;
    Event e = next(c, 2, address);
    *out = e.ok ? (uint16_t)e.value : 0xeeffu;
    return e.ok != 0;
}

static bool random_checked(void *u, uint32_t *out) {
    Context *c = u;
    Event e = next(c, 0, 0);
    ++c->requests;
    if (!e.ok) {
        *out = 0xf00dcafeu;
        return false;
    }
    if (c->mix) {
        *out = ki_cpu_ai_random_advance(&c->shared, c->count);
        assert(*out == e.value);
    } else {
        c->shared = e.value; /* Explicit supplied helper-result provider. */
        *out = e.value;
    }
    c->expected_shared = c->shared;
    return true;
}

static void compare(KiCharacterSoundResult r, const Case *c) {
    assert((uint32_t)r.status == c->f[4]);
    assert((uint32_t)r.stop == c->f[5]);
    assert(r.source_pc == c->f[6]);
    assert(r.read_address == c->f[7]);
    assert(r.row_cursor == c->f[8]);
    assert(r.read_width == c->f[9]);
    assert(r.completed_reads == c->f[10]);
    assert(r.successful_draws == c->f[11]);
    assert((uint32_t)r.count == c->f[12]);
    assert(r.selected_command == c->f[13]);
}

static Context context(unsigned i) {
    Context c = {0};
    c.c = &cases[i];
    c.shared = c.expected_shared = c.c->f[14];
    if (i >= CASES - 3) {
        static const uint32_t counts[3] = {0, 0x12345678u, 0x80000000u};
        c.mix = true;
        c.count = counts[i - (CASES - 3)];
    }
    return c;
}

static KiCharacterSoundResult execute(Context *c) {
    assert(c->c->f[1] <= 0xffffu);
    return ki_character_sound_select_checked((uint8_t)c->c->f[0], (uint16_t)c->c->f[1], c->c->f[2],
                                             read32, read16, c, random_checked, c);
}

static void one(unsigned i) {
    Context c = context(i), pre = c;
    compare(execute(&c), c.c);
    assert(c.next == c.c->f[16] && c.shared == c.c->f[15]);
    assert(c.requests <= 1);
    /* Restore every caller-owned provider field, not just the shared word. */
    c = pre;
    compare(execute(&c), c.c);
    assert(c.next == c.c->f[16] && c.shared == c.c->f[15]);
}

static bool odd_root(void *u, uint32_t address, uint32_t *out) {
    (void)u;
    assert(address == 0x88033d74u);
    *out = 0x88047307u;
    return true;
}

static bool null32(void *u, uint32_t address, uint32_t *out) {
    assert(!u);
    assert(null_next < null_case->f[16]);
    Event e = null_case->e[null_next++];
    assert(e.width == 4 && e.address == address && e.ok);
    *out = e.value;
    return true;
}

static bool null16(void *u, uint32_t address, uint16_t *out) {
    assert(!u);
    assert(null_next < null_case->f[16]);
    Event e = null_case->e[null_next++];
    assert(e.width == 2 && e.address == address && e.ok);
    *out = (uint16_t)e.value;
    return true;
}

static bool null_random(void *u, uint32_t *out) {
    assert(!u);
    assert(null_next < null_case->f[16]);
    Event e = null_case->e[null_next++];
    assert(e.width == 0 && e.ok);
    *out = e.value;
    return true;
}

static void missing(void) {
    KiCharacterSoundResult r =
        ki_character_sound_select_checked(255, 0, 0xffffffffu, NULL, NULL, NULL, NULL, NULL);
    assert(r.status == KI_CHARACTER_SOUND_SILENT && r.source_pc == 0x88003f5cu);
    assert(!r.stop && !r.read_width && !r.row_cursor && !r.completed_reads && !r.successful_draws);
    r = ki_character_sound_select_checked(1, 1, 0, NULL, NULL, NULL, NULL, NULL);
    assert(r.status == KI_CHARACTER_SOUND_STOPPED && r.stop == KI_CHARACTER_SOUND_DATA);
    assert(r.source_pc == 0x88003d94u && r.read_address == 0x88033d74u);
    assert(!r.completed_reads && !r.successful_draws && !r.selected_command);
    Context c = context(CASES - 3);
    r = ki_character_sound_select_checked(1, 1, 0, read32, NULL, &c, random_checked, &c);
    assert(r.stop == KI_CHARACTER_SOUND_DATA && r.source_pc == 0x88003d98u);
    assert(r.completed_reads == 1 && !r.successful_draws && c.next == 1 && !c.requests);
    c = context(CASES - 3);
    r = ki_character_sound_select_checked(1, 1, 0, read32, read16, &c, NULL, NULL);
    assert(r.stop == KI_CHARACTER_SOUND_RANDOM && r.source_pc == 0x88003ddcu);
    assert(!r.successful_draws && !c.requests && c.shared == c.c->f[14]);
    assert(c.c->e[c.next].width == 0); /* No matched count read or fake-zero continuation. */
    r = ki_character_sound_select_checked(1, 1, 0, odd_root, NULL, NULL, NULL, NULL);
    assert(r.stop == KI_CHARACTER_SOUND_ALIGNMENT && r.source_pc == 0x88003d98u);
    assert(r.read_address == 0x88047307u && r.completed_reads == 1 && !r.successful_draws);
    null_case = &cases[0];
    null_next = 0;
    r = ki_character_sound_select_checked((uint8_t)null_case->f[0], null_case->f[1],
                                          null_case->f[2], null32, null16, NULL, null_random, NULL);
    compare(r, null_case);
    assert(null_next == null_case->f[16]);
}

static void interleave(void) {
    Context a = context(0), b = context(CASES - 1), pa = a, pb = b;
    compare(execute(&a), a.c);
    compare(execute(&b), b.c);
    assert(a.shared == a.c->f[15] && b.shared == b.c->f[15]);
    a = pa;
    b = pb;
    compare(execute(&b), b.c);
    compare(execute(&a), a.c);
    assert(a.shared == a.c->f[15] && b.shared == b.c->f[15]);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "r");
    assert(f);
    for (unsigned i = 0; i < CASES; ++i) {
        for (unsigned j = 0; j < 17; ++j) {
            assert(fscanf(f, "%x", &cases[i].f[j]) == 1);
        }
        assert(cases[i].f[16] <= EVENTS);
        for (unsigned j = 0; j < cases[i].f[16]; ++j) {
            Event *e = &cases[i].e[j];
            assert(fscanf(f, "%x%x%x%x", &e->width, &e->address, &e->value, &e->ok) == 4);
        }
    }
    unsigned tail;
    assert(fscanf(f, "%x", &tail) == EOF);
    fclose(f);
    for (unsigned i = 0; i < CASES; ++i) {
        one(i);
    }
    missing();
    interleave();
    puts("character sound: 3333 cases, "
         "signed/readorder/count1/partial/poison/NULL/sharedmix/restore/interleave PASS");
    return 0;
}
