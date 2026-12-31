#include "core/audio/character_sound.h"
#include "core/audio/character_sound_data.h"
#include "runtime/arcade_sound.h"
#include "core/simulation/simulation.h"
#include <stddef.h>
#include <limits.h>
_Static_assert(sizeof(KiAudioEntry) == 6 && offsetof(KiAudioEntry, count) == 4,
               "existing entry layout");
_Static_assert(sizeof(KiAudioRange) == 4 && offsetof(KiAudioRange, count) == 2,
               "existing range layout");
static KiCharacterSoundDataView view = {ki_audio_entries, 539, ki_audio_commands,      823,
                                        ki_audio_ranges,  11,  ki_audio_source_tables, 11};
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
    if (e.ok) {
        assert(ki_character_sound_data_read32(&view, address, out));
        assert(*out == e.value);
    } else {
        *out = 0xf00dcafeu;
    }
    return e.ok != 0;
}

static bool read16(void *u, uint32_t address, uint16_t *out) {
    Context *c = u;
    Event e = next(c, 2, address);
    if (e.ok) {
        assert(ki_character_sound_data_read16(&view, address, out));
        assert(*out == e.value);
    } else {
        *out = 0xeeffu;
    }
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

typedef struct {
    uint32_t value;
    unsigned draws, events;
    KiSoundEvent output;
} Presentation;

static uint32_t variant(void *u) {
    Presentation *p = u;
    ++p->draws;
    return p->value;
}

static void present(void *u, const KiSoundEvent *event) {
    Presentation *p = u;
    ++p->events;
    p->output = *event;
}

/* Compare the compact runtime path on complete original rows only.
 * Stopped cases inject missing reads into the checked provider. */
static void runtime_sound(const Case *c, KiCharacterSoundResult result) {
    if (result.status == KI_CHARACTER_SOUND_STOPPED) {
        return;
    }
    KiSoundEvent event = {77, 1234, c->f[1], ki_character_native(c->f[0]), c->f[2], 0, 5};
    assert(event.character < KI_CHARACTER_COUNT);
    for (unsigned muted = 0; muted < 2; ++muted) {
        Presentation p = {.value = c->f[15]};
        KiArcadeSound audio = {variant, &p, muted ? NULL : present, &p};
        arcade_sound(&audio, &event);
        assert(p.draws == result.successful_draws);
        assert(p.events == (!muted && result.status == KI_CHARACTER_SOUND_SELECTED));
        if (p.events) {
            assert(p.output.direct && p.output.value == result.selected_command);
            assert(p.output.tick == event.tick && p.output.source == event.source &&
                   p.output.character == event.character && p.output.side == event.side &&
                   p.output.suppression == event.suppression);
            arcade_sound(&audio, &p.output);
            assert(p.events == 2 && p.draws == 1 && p.output.value == result.selected_command);
        }
    }
}

static void one(unsigned i) {
    Context c = context(i), pre = c;
    KiCharacterSoundResult result = execute(&c);
    compare(result, c.c);
    runtime_sound(c.c, result);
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

static KiAudioEntry bad_entries[539];
static uint16_t bad_commands[823];
static KiAudioRange bad_ranges[11];
static KiAudioSourceTable bad_sources[11];

static KiCharacterSoundDataView bad_view(void) {
    memcpy(bad_entries, ki_audio_entries, sizeof bad_entries);
    memcpy(bad_commands, ki_audio_commands, sizeof bad_commands);
    memcpy(bad_ranges, ki_audio_ranges, sizeof bad_ranges);
    memcpy(bad_sources, ki_audio_source_tables, sizeof bad_sources);
    return (KiCharacterSoundDataView){bad_entries, 539, bad_commands, 823,
                                      bad_ranges,  11,  bad_sources,  11};
}

static void invalid(KiCharacterSoundDataView *v) {
    uint32_t w = 0xf00dcafeu;
    uint16_t h = 0xeeffu;
    assert(!ki_character_sound_data_valid(v));
    assert(!ki_character_sound_data_read32(v, 0x88033d78u, &w) && w == 0xf00dcafeu);
    assert(!ki_character_sound_data_read16(v, 0x8804c88au, &h) && h == 0xeeffu);
}

static void cells_and_bad_views(const char *path) {
    assert(ki_character_sound_data_valid(&view));
    assert(ki_audio_stage_mountain_temple[0] == 1 && ki_audio_stage_mountain_temple[1] == 2 &&
           ki_audio_stage_mountain_temple[2] == 2 && ki_audio_stage_mountain_temple[3] == 3);
    FILE *f = fopen(path, "r");
    assert(f);
    unsigned width, address, value, n = 0;
    while (fscanf(f, "%x%x%x", &width, &address, &value) == 3) {
        if (width == 4) {
            uint32_t w = 0;
            assert(ki_character_sound_data_read32(&view, address, &w) && w == value);
        } else {
            uint16_t h = 0;
            assert(width == 2 && ki_character_sound_data_read16(&view, address, &h) && h == value);
        }
        ++n;
    }
    assert(feof(f) && fclose(f) == 0 && n == 1923);
    const uint32_t absent[] = {0,           0xffffffffu, 0x88033d70u, 0x88033da0u,
                               0x8804c88bu, 0x88052e40u, 0x8807e710u};
    for (unsigned i = 0; i < sizeof absent / sizeof absent[0]; ++i) {
        uint16_t h = 0xeeffu;
        uint32_t w = 0xf00dcafeu;
        assert(!ki_character_sound_data_read16(&view, absent[i], &h) && h == 0xeeffu);
        assert(!ki_character_sound_data_read32(&view, absent[i], &w) && w == 0xf00dcafeu);
    }
    uint16_t h = 0xeeffu;
    uint32_t w = 0xf00dcafeu;
    assert(!ki_character_sound_data_read16(NULL, 0x8804c88au, &h) && h == 0xeeffu);
    assert(!ki_character_sound_data_read32(NULL, 0x88033d78u, &w) && w == 0xf00dcafeu);
    assert(!ki_character_sound_data_read16(&view, 0x8804c88au, NULL));
    assert(!ki_character_sound_data_read32(&view, 0x88033d78u, NULL));
    KiCharacterSoundDataView v = bad_view();
    invalid(NULL);
    v.entries = NULL;
    invalid(&v);
    v = bad_view();
    v.commands = NULL;
    invalid(&v);
    v = bad_view();
    v.ranges = NULL;
    invalid(&v);
    v = bad_view();
    v.sources = NULL;
    invalid(&v);
    v = bad_view();
    v.source_count = 12;
    invalid(&v);
    v = bad_view();
    v.range_count = 10;
    invalid(&v);
    v = bad_view();
    v.entry_count = SIZE_MAX;
    invalid(&v);
    v = bad_view();
    v.command_count = SIZE_MAX;
    invalid(&v);
    v = bad_view();
    bad_ranges[1].start = 0;
    invalid(&v);
    v = bad_view();
    bad_ranges[0].count = 65535;
    invalid(&v);
    v = bad_view();
    bad_entries[0].offset = 65535;
    invalid(&v);
    v = bad_view();
    bad_entries[0].count = 0;
    invalid(&v);
    v = bad_view();
    bad_entries[0].count = 0x8000;
    invalid(&v);
    v = bad_view();
    bad_sources[1].original_id = bad_sources[0].original_id;
    invalid(&v);
    v = bad_view();
    bad_sources[0].original_id = 0;
    invalid(&v);
    v = bad_view();
    bad_sources[0].terminator_value = 1;
    invalid(&v);
    v = bad_view();
    bad_sources[0].start |= 1;
    invalid(&v);
    v = bad_view();
    bad_sources[0].start = 0xfffffff0u;
    bad_sources[0].terminator = 0xfffffffeu;
    invalid(&v);
    v = bad_view();
    bad_sources[1].start = bad_sources[0].start;
    bad_sources[1].terminator = bad_sources[1].start + (ki_audio_source_tables[1].terminator -
                                                        ki_audio_source_tables[1].start);
    invalid(&v);
    v = bad_view();
    bad_sources[0].start = 0x88033d74u;
    bad_sources[0].terminator = bad_sources[0].start + (ki_audio_source_tables[0].terminator -
                                                        ki_audio_source_tables[0].start);
    invalid(&v);
    /* A malformed independent view cannot poison the immutable valid one. */
    assert(ki_character_sound_data_valid(&view));
}

int main(int argc, char **argv) {
    assert(argc == 3);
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
    for (unsigned i = 0; i < 3322; ++i) {
        one(i);
    }
    cells_and_bad_views(argv[2]);
    missing();
    interleave();
    puts("character sound data: 1923 cells +3322 retained selector cases, "
         "metadata/order/partial/restore/CPP-ready PASS");
    return 0;
}
