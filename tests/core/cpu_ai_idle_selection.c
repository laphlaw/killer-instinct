/* Standalone source-conditioned6744 selection. No VM binding or native clock. */
#include "core/simulation/animation.h"
#include "core/combat/combat.c"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    KiSimulation simulation;
    unsigned slot, calls, committed, reads, fail_read, fail_random;
    unsigned switch_character, next_character, high_byte_bits;
    unsigned override_character, character_word;
    uint32_t word, shared, roots[12], addresses[4];
    unsigned widths[4];
} Context;

static bool draw(void *context, uint32_t *value) {
    Context *c = context;
    assert(c->calls == 0 && c->reads == 0);
    ++c->calls;
    if (c->fail_random) {
        *value = 0xdeadbeefu;
        return false;
    }
    if (c->switch_character) {
        c->simulation.fighters[c->slot].character = c->next_character;
    }
    *value = c->word;
    c->shared = c->word;
    ++c->committed;
    return true;
}

/* Actual compiled immutable banks, plus source-pinned root metadata and the
 * actual supplied actor identity. No full original RAM is loaded by this test. */
static bool read_value(void *context, uint32_t address, unsigned width, uint32_t *value) {
    Context *c = context;
    assert(c->calls == 1 && c->committed == 1 && c->reads < 4);
    c->addresses[c->reads] = address;
    c->widths[c->reads] = width;
    ++c->reads;
    if (c->fail_read == c->reads) {
        *value = 0xfedcba98u;
        return false;
    }
    if (address == 0x8808bc00u + c->slot * 256u) {
        assert(width == 1);
        *value = c->override_character
                     ? c->character_word
                     : ki_character_original(c->simulation.fighters[c->slot].character);
        if (c->high_byte_bits) {
            *value |= 0x12340000u;
        }
        return true;
    }
    if (address > 0x88033a5cu && address <= 0x88033a88u) {
        assert(width == 4 && !(address & 3));
        *value = c->roots[(address - 0x88033a5cu) / 4u];
        return true;
    }
    assert(width == 1 || width == 4);
    KiCombatAiHintHooks hooks = {0};
    uint32_t result = 0;
    for (unsigned i = 0; i < width; ++i) {
        uint8_t byte;
        if (!hint_script_byte(&hooks, address + i, &byte)) {
            *value = 0xfedcba98u;
            return false;
        }
        result |= (uint32_t)byte << (8 * i);
    }
    if (width == 1 && c->high_byte_bits) {
        result |= 0x12340000u;
    }
    *value = result;
    return true;
}

static Context make(unsigned slot, unsigned native, uint32_t word, const uint32_t roots[12]) {
    Context c = {.slot = slot, .word = word, .shared = 0x87654321u};
    c.simulation.fighters[slot].character = native;
    c.simulation.fighters[1 - slot].character = KI_CHARACTER_EYEDOL;
    memcpy(c.roots, roots, sizeof c.roots);
    return c;
}

static KiAnimationIdleSelection select_idle(Context *c) {
    return ki_animation_idle_select_checked(c->slot, draw, c, read_value, c);
}

static void fixture(const char *directory, uint32_t roots[12]) {
    char path[4096];
    assert(snprintf(path, sizeof path, "%s/roots.txt", directory) > 0);
    FILE *f = fopen(path, "r");
    assert(f);
    unsigned native, original, root, count, root_rows = 0;
    while (fscanf(f, "%x %x %x %x", &native, &original, &root, &count) == 4) {
        assert(native < KI_CHARACTER_COUNT && original == ki_character_original(native));
        assert(original && original <= 11 && !roots[original]);
        roots[original] = root;
        ++root_rows;
        KiCombatAiHintHooks hooks = {0};
        uint8_t value;
        assert(hint_script_byte(&hooks, root, &value) && value == count);
    }
    assert(feof(f) && root_rows == 11);
    fclose(f);
    assert(snprintf(path, sizeof path, "%s/corpus.txt", directory) > 0);
    f = fopen(path, "r");
    assert(f);
    unsigned slot, word, index, script, addresses[4], widths[4], rows = 0;
    while (fscanf(f, "%x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x", &slot, &native, &original,
                  &word, &root, &count, &index, &script, &addresses[0], &widths[0], &addresses[1],
                  &widths[1], &addresses[2], &widths[2], &addresses[3], &widths[3]) == 16) {
        assert(slot < 2 && native < KI_CHARACTER_COUNT &&
               original == ki_character_original(native));
        Context c = make(slot, native, word, roots);
        KiSimulation before = c.simulation;
        KiAnimationIdleSelection r = select_idle(&c);
        assert(r.status == KI_ANIMATION_IDLE_SELECTED && r.source_address == 0 &&
               r.data_address == 0);
        assert(ki_animation_idle_variant(native, word) == index);
        assert(r.random_word == word && r.root == root && r.script == script && r.index == index);
        assert(r.next_source_pc == 0x880067a8u && c.calls == 1 && c.committed == 1 &&
               c.shared == word && c.reads == 4);
        assert(!memcmp(c.addresses, addresses, sizeof addresses) &&
               !memcmp(c.widths, widths, sizeof widths));
        assert(!memcmp(&before, &c.simulation, sizeof before));
        ++rows;
    }
    assert(feof(f) && rows == 5808);
    fclose(f);
    printf("original source cases=%u compiled roots=%u\n", rows, root_rows);
}

static void diagnostics(const uint32_t roots[12]) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        Context c = make(slot, KI_CHARACTER_CINDER, 0, roots);
        KiAnimationIdleSelection r = select_idle(&c);
        assert(r.status == KI_ANIMATION_IDLE_SELECTED && r.index == 0 && r.random_word == 0);
        c = make(slot, KI_CHARACTER_CINDER, 0xffffffffu, roots);
        r = select_idle(&c);
        assert(r.status == KI_ANIMATION_IDLE_SELECTED && r.index == 2 &&
               r.random_word == 0xffffffffu);
        c = make(slot, KI_CHARACTER_JAGO, 0, roots);
        r = select_idle(&c);
        uint32_t duplicate = r.script;
        c = make(slot, KI_CHARACTER_JAGO, 4, roots);
        r = select_idle(&c);
        assert(r.index == 1 && r.script == duplicate);

        c = make(slot, KI_CHARACTER_COUNT, 8, roots);
        c.switch_character = 1;
        c.next_character = KI_CHARACTER_CINDER;
        r = select_idle(&c);
        assert(r.status == KI_ANIMATION_IDLE_SELECTED && r.index == 2);
        c = make(slot, KI_CHARACTER_CINDER, 8, roots);
        c.switch_character = 1;
        c.next_character = KI_CHARACTER_COUNT;
        r = select_idle(&c);
        assert(r.status == KI_ANIMATION_IDLE_UNSUPPORTED_CHARACTER &&
               r.source_address == 0x8800674cu && c.reads == 1 && c.committed == 1);
        c = make(slot, KI_CHARACTER_CINDER, 8, roots);
        c.high_byte_bits = 1;
        r = select_idle(&c);
        assert(r.status == KI_ANIMATION_IDLE_SELECTED && r.index == 2);
        const unsigned unsupported[] = {0, 12, 255};
        for (unsigned i = 0; i < sizeof unsupported / sizeof unsupported[0]; ++i) {
            c = make(slot, KI_CHARACTER_CINDER, 8, roots);
            c.override_character = 1;
            c.character_word = unsupported[i];
            r = select_idle(&c);
            assert(r.status == KI_ANIMATION_IDLE_UNSUPPORTED_CHARACTER &&
                   r.source_address == 0x8800674cu && r.data_address == 0x8808bc00u + slot * 256u &&
                   c.calls == 1 && c.committed == 1 && c.reads == 1 && !r.root && !r.script &&
                   !r.next_source_pc);
        }

        c = make(slot, KI_CHARACTER_CINDER, 0, roots);
        c.fail_random = 1;
        KiSimulation before = c.simulation;
        r = select_idle(&c);
        assert(r.status == KI_ANIMATION_IDLE_UNSUPPORTED_RANDOM &&
               r.source_address == 0x88006744u && !r.data_address && !r.random_word && !r.root &&
               !r.script && !r.next_source_pc && c.calls == 1 && !c.reads && !c.committed &&
               c.shared == 0x87654321u);
        assert(!memcmp(&before, &c.simulation, sizeof before));
        c = make(slot, KI_CHARACTER_CINDER, 8, roots);
        r = ki_animation_idle_select_checked(slot, NULL, &c, read_value, &c);
        assert(r.status == KI_ANIMATION_IDLE_UNSUPPORTED_RANDOM &&
               r.source_address == 0x88006744u && !c.calls && !c.reads);
        r = ki_animation_idle_select_checked(slot, draw, &c, NULL, &c);
        assert(r.status == KI_ANIMATION_IDLE_UNSUPPORTED_READ && r.source_address == 0x8800674cu &&
               r.data_address == 0x8808bc00u + slot * 256u && r.random_word == 8 && c.calls == 1 &&
               !c.reads);

        const uint32_t pcs[] = {0x8800674c, 0x88006760, 0x88006764, 0x88006778};
        for (unsigned fail = 1; fail <= 4; ++fail) {
            c = make(slot, KI_CHARACTER_CINDER, 8, roots);
            c.fail_read = fail;
            r = select_idle(&c);
            assert(r.status == KI_ANIMATION_IDLE_UNSUPPORTED_READ &&
                   r.source_address == pcs[fail - 1]);
            assert(r.data_address == c.addresses[fail - 1] && c.reads == fail && c.calls == 1 &&
                   c.committed == 1 && c.shared == 8 && r.random_word == 8 && !r.script &&
                   !r.index && !r.next_source_pc);
            assert(r.root == (fail <= 2 ? 0 : roots[7]));
        }
        c = make(slot, KI_CHARACTER_CINDER, 8, roots);
        c.roots[7] = 0xdead0000u;
        r = select_idle(&c);
        assert(r.status == KI_ANIMATION_IDLE_UNSUPPORTED_READ && r.source_address == 0x88006764u &&
               r.data_address == 0xdead0000u && r.root == 0xdead0000u && c.reads == 3 &&
               c.committed == 1);
    }
    Context c = make(0, 0, 0, roots);
    KiAnimationIdleSelection r = ki_animation_idle_select_checked(2, draw, &c, read_value, &c);
    assert(r.status == KI_ANIMATION_IDLE_BAD_CONTEXT && !r.source_address && !c.calls && !c.reads);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    uint32_t roots[12] = {0};
    fixture(argv[1], roots);
    diagnostics(roots);
    puts("checked idle selection PASS (caller cleanup, VM and Count unbound)");
    return 0;
}
