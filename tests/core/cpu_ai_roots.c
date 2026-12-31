/* Compare every indexed choice with its original counted list, preserving
 * duplicates and low script targets. This checks selection, not feasibility
 * of the caller or execution of the selected script. */
#include "core/ai/cpu_ai_data.h"
#include "core/ai/cpu_ai_selector.h"
#include "core/ai/cpu_ai_controls.h"
#include "core/combat/combat.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

static unsigned char ram[0x800000];

static uint32_t original(uint32_t address, unsigned width) {
    uint32_t offset = address - 0x88000000u;
    assert(offset <= sizeof ram - width);
    uint32_t value = 0;
    for (unsigned i = 0; i < width; ++i) {
        value |= (uint32_t)ram[offset + i] << (8 * i);
    }
    return value;
}

typedef struct {
    unsigned count, index, calls;
} Choice;

static uint32_t choose(void *opaque) {
    Choice *c = opaque;
    assert(c->calls++ == 0);
    /* Include high bits while still selecting the requested occurrence. */
    return c->count * 0x1000000u + c->index;
}

/* Walk both predicate edges. Reselection retains the current character
 * rather than mixing all eleven roots into a character's graph. */
static uint16_t seen[sizeof ram];
static uint16_t categories[41], windows[41];
static uint16_t owners[40], offsets[256], actions[256];
static unsigned records, extent, per_root[12], low_edges[4];

static uint16_t buttons[256], directions[256], chosen[64];
static unsigned setups, draws, sites;

static void control_setup(unsigned id, uint32_t pc, unsigned opcode) {
    /* F7C0 setup through F900. Test each original record and each
     * possible start of the non-wrapping F914 scan, including FF. */
    unsigned direction = original(pc + 1, 1), duration = original(pc + 2, 1);
    unsigned arg = original(pc + 3, 1), bit = 1u << (id - 1);
    bool attacks = opcode == 1 || opcode == 4 || opcode == 39;
    unsigned mask = attacks ? arg : 0;
    unsigned trials = mask ? 16 : opcode == 26 ? 256 : 1;
    ++sites;
    directions[direction] |= bit;
    if (attacks) {
        if (!buttons[arg]) {
            printf("button %u %u %08x\n", arg, id, pc);
        }
        buttons[arg] |= bit;
    }
    for (unsigned side = 0; side < 2; side++) {
        for (unsigned start = 0; start < trials; start++) {
            Choice choice = {.index = start};
            KiCpuAiVmRecord record = {0};
            for (unsigned i = 0; i < 4; i++) {
                record.bytes[i] = (uint8_t)(pc >> (8 * i));
            }
            record.bytes[4] = (uint8_t)opcode;
            KiCpuAiVmActor actor = {.facing = side ? 0xfe : 2};
            KiCpuAiControlsContext ctx = {.record = &record,
                                          .self = &actor,
                                          .read_byte = ki_cpu_ai_data_read_byte,
                                          .random = choose,
                                          .random_context = &choice};
            KiCpuAiControlsResult result = ki_cpu_ai_controls_setup(&ctx);
            assert(result.status == KI_CPU_AI_CONTROLS_READY);
            uint32_t held = (direction & 12u) << 4;
            if (direction & 3u) {
                held |= ((direction & 2u) != 0) != side ? 256u : 512u;
            }
            if (mask == 255) {
                held |= 1;
            }
            unsigned pressed = 0;
            if (mask) {
                unsigned pos = start;
                do {
                    assert(pos < 256);
                    pressed = original(0x8800f914u + pos++, 1) & (mask == 255 ? 1 : mask);
                } while (!pressed);
                assert(pressed < 64 && !(pressed & (pressed - 1)));
                chosen[pressed] |= bit;
            }
            assert(choice.calls == (mask || opcode == 26));
            draws += choice.calls;
            assert(record.bytes[5] ==
                   (opcode == 26 ? (uint8_t)((duration & start) + 2) : duration));
            assert(record.bytes[14] == arg &&
                   actor.cooldown == ((opcode == 11 || opcode == 15) ? arg : 0));
            uint8_t raw[14] = {0};
            memcpy(raw + 4 * side, record.bytes + 8, 4);
            KiCommandHistory history = {.cursor = 255};
            ki_combat_history_publish_raw(&history, raw);
            assert(history.samples[side][255] == (held | (pressed << 16)));
            assert(history.held[side] == held && history.pressed[side] == pressed &&
                   !history.released[side]);
            assert(!history.samples[1 - side][255] && !history.cursor && history.count == 1);
            ++setups;
        }
    }
}

static unsigned tested, waits, cursors, tables;
static uint32_t permission_lists[12][24];
static unsigned capacities[12];

static void load_permissions(void) {
    for (unsigned id = 1; id <= 11; ++id) {
        uint32_t table = original(0x88033d44u + 4 * id, 4);
        assert(original(table, 4) == table);
        unsigned span = original(table + 4, 4) - table;
        assert(!(span & 3) && span >= 15 * 4 && span <= 23 * 4);
        capacities[id] = span / 4;
        for (unsigned i = 0; i < capacities[id]; i++) {
            permission_lists[id][i] = original(table + 4 * i, 4);
            ++tables;
        }
    }
    assert(tables == 209);
}

static void check_permissions(unsigned id, uint32_t pc, unsigned opcode, uint8_t action) {
    ++cursors;
    for (unsigned index = 0; index < capacities[id]; index++) {
        uint32_t list = permission_lists[id][index];
        bool listed = false;
        for (unsigned i = 0;; i++) {
            assert(i < 256);
            unsigned value = original(list + i, 1);
            if (!value) {
                break;
            }
            if (value == action) {
                listed = true;
            }
        }
        /* Bit 6 retains a gate across reaction. Bit 7 inverts the
         * membership test. Gate zero bypasses even the self-pointer. */
        for (unsigned flags = 0; flags <= 192; flags += 64) {
            unsigned gate = flags | index;
            bool allow = !gate || (listed != !!(gate & 128));
            for (unsigned retry = 169; retry <= 170; retry++) {
                KiCpuAiVmRecord record = {0};
                for (unsigned b = 0; b < 4; b++) {
                    record.bytes[b] = (uint8_t)(pc >> (8 * b));
                }
                record.bytes[4] = (uint8_t)opcode;
                record.bytes[5] = 9;
                record.bytes[0x19] = (uint8_t)retry;
                KiCpuAiVmActor actors[2] = {
                    {.character = (uint8_t)id, .action_mask = 63, .command_gate = (uint8_t)gate},
                    {0}};
                KiCpuAiVmDirectContext ctx = {
                    .actors = actors, .record = &record, .read_byte = ki_cpu_ai_data_read_byte};
                KiCpuAiVmResult result = ki_cpu_ai_vm_direct(&ctx);
                bool wait = !allow && retry == 169;
                assert(result.status == (wait ? KI_CPU_AI_VM_WAIT : KI_CPU_AI_VM_QUEUED));
                assert(actors[0].queued_action == (wait ? 0 : action));
                assert(record.bytes[0x19] == (wait ? 170 : 0) && record.bytes[5] == (wait ? 9 : 0));
                uint32_t cursor = pc + (wait ? 0u : 2u);
                for (unsigned b = 0; b < 4; b++) {
                    assert(record.bytes[b] == (uint8_t)(cursor >> (8 * b)));
                }
                ++tested;
                waits += wait;
            }
        }
    }
}

static void walk(unsigned id, uint32_t pc) {
    if (pc < 0x88000000u) {
        assert(pc >= 1 && pc <= 3);
        ++low_edges[pc];
        return;
    }
    unsigned index = pc - 0x88000000u, bit = 1u << (id - 1);
    assert(index < sizeof ram);
    if (seen[index] & bit) {
        return;
    }
    unsigned op = original(pc, 1);
    assert(op <= 39);
    unsigned width = 0;
    bool branch = false;
    switch (op) {
    case 0:
        width = 1;
        break;
    case 5:
    case 6:
    case 12:
    case 13:
    case 16:
    case 36:
        width = 2;
        break;
    case 1:
    case 4:
    case 7:
    case 8:
    case 9:
    case 10:
    case 11:
    case 15:
    case 25:
    case 26:
    case 35:
    case 37:
    case 38:
    case 39:
        width = 4;
        break;
    default:
        branch = true;
        width = ((pc + (op == 2 || op == 3 ? 10u : 8u)) & ~3u) - pc;
    }
    if (!seen[index]) {
        ++records;
        extent += width;
        for (unsigned j = 0; j < width; ++j) {
            uint8_t value;
            assert(ki_cpu_ai_data_read_byte(NULL, pc + j, &value));
            assert(value == original(pc + j, 1));
        }
    }
    seen[index] |= bit;
    ++per_root[id];
    if (!owners[op]) {
        printf("witness %u %u %08x\n", op, id, pc);
    }
    owners[op] |= bit;
    if (!op) {
        /* F29C and F368 can inspect the byte after a terminal opcode,
         * including the shared category 40 program. */
        uint8_t following;
        if (!ki_cpu_ai_data_read_byte(NULL, pc + 1, &following)) {
            fprintf(stderr, "missing terminal lookahead %08x\n", pc + 1);
            assert(false);
        }
        assert(following == original(pc + 1, 1));
        return;
    }
    unsigned arg = original(pc + 1, 1);
    if (op == 1 || op == 4 || (op >= 8 && op <= 11) || op == 15 || op == 26 ||
        (op >= 37 && op <= 39)) {
        control_setup(id, pc, op);
    }
    if (op == 2 || op == 3) {
        offsets[arg] |= bit;
    }
    if (op == 6 || op == 12) {
        check_permissions(id, pc, op, (uint8_t)arg);
        actions[arg] |= bit;
    }
    if (op == 7) {
        unsigned next = original(pc + 2, 1);
        assert(next == 5);
        windows[next] |= bit;
    }
    if (op == 13) {
        assert(arg == 3 || arg == 5 || arg == 18 || arg == 19);
        categories[arg] |= bit;
        if (arg == 40) {
            walk(id, 0x88034f34u);
        } else {
            unsigned root = original(0x88033d9cu + 4 * id, 4);
            unsigned list = original(root + 4 * arg, 4);
            for (unsigned i = 0; i < original(list, 2); ++i) {
                walk(id, original(list + 4 + 4 * i, 4));
            }
        }
        return;
    }
    if (branch) {
        walk(id, original(pc + width - 4, 4));
    }
    if (op != 23 && op != 30) {
        walk(id, pc + width);
    }
}

static void report(const char *name, const uint16_t *values, unsigned count) {
    printf("%s", name);
    for (unsigned i = 0; i < count; ++i) {
        if (values[i]) {
            printf(" %u=%03x", i, values[i]);
        }
    }
    puts("");
}

/* F5E8 publishes an address, not a copy of the selected score. On the
 * next eligible call EC84 ages the shared table before ED30 reads it.
 * Exercise that ordering on every indexed selection with all four hit combinations. */
static void feedback(const KiCpuAiSelectorState *state, unsigned category, unsigned index) {
    KiCpuAiSelectorState expected = {0};
    bool adaptive = category >= 3 && category != 40;
    unsigned offset = category * 32 + 2 * index;
    if (adaptive) {
        assert(index < 16 && offset + 1 < 0x660);
        uint32_t address = 0x88089f18u + offset;
        for (unsigned j = 0; j < 4; ++j) {
            expected.bytes[0x668 + j] = (uint8_t)(address >> (8 * j));
        }
        expected.bytes[0x66c] = 170;
        expected.bytes[offset + 1] = 0x1c;
    }
    assert(!memcmp(&expected, state, sizeof expected));
    if (!adaptive) {
        return;
    }
    for (unsigned flags = 0; flags < 4; ++flags) {
        KiCpuAiSelectorState current = *state;
        current.bytes[0x66e] = 63;
        current.bytes[offset] = 0xff;
        current.bytes[offset + 1] = 0x10;
        KiCpuAiSelectorState after = current;
        after.bytes[0x66e] = 64;
        after.bytes[0x66c] = 169;
        /* The signed score ages from -1 to 0 before feedback. */
        after.bytes[offset] = (uint8_t)((flags & 2 ? 8 : 0) - (flags & 1 ? 8 : 0));
        if (flags) {
            memset(after.bytes + 0x668, 0, 4);
        }
        assert(ki_cpu_ai_selector_maintain(&current, flags & 1 ? 0x20 : 0, flags & 2 ? 0x20 : 0)
                   .status == KI_CPU_AI_SELECTOR_OK);
        assert(!memcmp(&current, &after, sizeof after));
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "rb");
    assert(f && fread(ram, 1, sizeof ram, f) == sizeof ram);
    assert(fgetc(f) == EOF && !ferror(f) && !fclose(f));
    load_permissions();
    unsigned total = 0, low = 0;
    for (unsigned id = 1; id <= 11; ++id) {
        uint32_t root = original(0x88033d9cu + 4 * id, 4);
        for (unsigned category = 1; category <= 40; ++category) {
            bool common = category == 40;
            uint32_t list = common ? 0 : original(root + 4 * category, 4);
            unsigned count = common ? 1 : original(list, 2);
            assert(count && count <= 16);
            for (unsigned i = 0; i < count; ++i) {
                KiCpuAiVmRecord record = {0};
                KiCpuAiSelectorState state = {0};
                Choice choice = {count, i, 0};
                KiCpuAiSelectorContext ctx = {.record = &record,
                                              .shared = &state,
                                              .original_character = id,
                                              .category = category,
                                              .read_byte = ki_cpu_ai_data_read_byte,
                                              .random = choose,
                                              .random_context = &choice};
                KiCpuAiSelectorResult result = ki_cpu_ai_select(&ctx);
                uint32_t expected = common ? 0x88034f34u : original(list + 4 + 4 * i, 4);
                assert(result.status == KI_CPU_AI_SELECTOR_OK && result.script_address == expected);
                assert(record.bytes[0x18] == category && !record.bytes[0x19] &&
                       record.bytes[0x1a] == category);
                assert(choice.calls == !common);
                feedback(&state, category, i);
                walk(id, expected);
                if (!common) {
                    ++total;
                    low += expected < 0x88000000u;
                    if (category >= 3) {
                        assert(state.bytes[category * 32 + 2 * i + 1] == 0x1c);
                    }
                }
            }
        }
    }
    assert(total == 1269 && low == 3);
    printf("11 roots, 429 list references, %u occurrences, %u low targets, shared bypass passed\n",
           total, low);
    printf("records=%u bytes=%u low=%u/%u/%u\n", records, extent, low_edges[1], low_edges[2],
           low_edges[3]);
    for (unsigned id = 1; id <= 11; ++id) {
        printf(" %u=%u", id, per_root[id]);
    }
    puts("");
    report("ops", owners, 40);
    report("categories", categories, 41);
    report("windows", windows, 41);
    report("offsets", offsets, 256);
    report("actions", actions, 256);
    report("buttons", buttons, 256);
    report("directions", directions, 256);
    report("chosen", chosen, 64);
    printf("control sites=%u setups=%u draws=%u\n", sites, setups, draws);
    assert(cursors == 326 && tested == 50200 && waits == 12373);
    printf("permissions fields=%u cursors=%u tested=%u waits=%u\n", tables, cursors, tested, waits);
    assert(sites == 1391 && setups == 19612 && draws == 17696);
    for (unsigned i = 0; i < 64; ++i) {
        bool single = i && !(i & (i - 1));
        assert(chosen[i] == (single ? 0x7ff : 0));
        assert(buttons[i] == ((single || !i) ? 0x7ff : 0));
    }
    assert(buttons[255] == 4);
    assert(records == 4007 && extent == 14007);
    for (unsigned i = 0; i < 256; ++i) {
        if (offsets[i]) {
            assert(i == 0x2c || i == 0x55 || i == 0x5f || i == 0x95 || i == 0xbb);
        }
    }
    assert(owners[24] == (1u << 10) && owners[27] == (1u << 1));
    assert(owners[39] == 0x7ff);
    for (unsigned i = 0; i < 40; ++i) {
        bool absent = i == 19 || i == 20 || i == 22 || i == 25 || i == 33 || i == 34;
        assert((owners[i] == 0) == absent);
    }
    assert(low_edges[1] == 2 && low_edges[2] == 1 && low_edges[3] == 2);
    return 0;
}
