/* Source-boundary tests. Optional original pre/post RAM pairs are test-only;
 * the production leaves neither load RAM nor establish session chronology. */
#include "core/ai/cpu_ai_difficulty.h"
#include "core/ai/cpu_ai_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    KiCpuAiDifficultyState state;
    KiCpuAiDifficultyContext context;
    uint8_t progression, setting, p1, p2;
    uint32_t addresses[3], fail_address;
    unsigned reads, probe;
} Fixture;

static bool read_byte(void *opaque, uint32_t address, uint8_t *out) {
    Fixture *f = opaque;
    assert(f->reads < 3u);
    f->addresses[f->reads++] = address;
    if (f->probe == 1u) {
        /* Lower bound precedes old-adjustment load. Upper precedes clamp store. */
        if (f->reads == 1u) {
            f->state.adjustment = 20;
        }
        if (f->reads == 2u) {
            assert(f->state.adjustment == 20u);
        }
        if (f->reads == 3u) {
            assert(f->state.adjustment == 15u);
        }
    } else if (f->probe == 2u && f->reads == 3u) {
        /* Base read precedes first-bout reset and adjustment reread. */
        assert(f->state.adjustment == 15u);
        f->state.adjustment = 2;
    }
    if (address == f->fail_address) {
        return false;
    }
    return ki_cpu_ai_data_read_byte(NULL, address, out);
}

static void initialize(Fixture *f) {
    memset(f, 0, sizeof(*f));
    f->state = (KiCpuAiDifficultyState){77, 0, 0x12345678u};
    f->progression = 1;
    f->setting = 2;
    f->p1 = 1;
    f->context = (KiCpuAiDifficultyContext){
        &f->state, &f->progression, &f->setting, &f->p1, &f->p2, read_byte, f};
}

static void derived(Fixture *f, uint8_t level, uint8_t adjustment, uint32_t actor) {
    uint8_t progression = f->progression, setting = f->setting, p1 = f->p1, p2 = f->p2;
    KiCpuAiDifficultyResult r = ki_cpu_ai_difficulty_derive(&f->context);
    assert(r.status == KI_CPU_AI_DIFFICULTY_INITIALIZER_REQUIRED);
    assert(r.source_address == 0x8800e188u && !r.read_address);
    assert(f->state.effective_level == level && f->state.adjustment == adjustment);
    assert(f->state.special_actor == actor && f->reads == 3u);
    uint32_t row = 0x8800055cu + (uint32_t)(setting < 5u ? setting : 4u) * 16u;
    assert(f->addresses[0] == row + 14u && f->addresses[1] == row + 15u);
    assert(f->addresses[2] == row + (progression < 15u ? progression : 15u));
    assert(f->progression == progression && f->setting == setting && f->p1 == p1 && f->p2 == p2);
}

static void operator_validation(void) {
    static const uint32_t values[] = {
        0,   1,        2,           3,           4,           5,           6,          255,
        256, 0x10004u, 0x01000000u, 0x7fffffffu, 0x80000000u, 0xfffffffeu, 0xffffffffu};
    for (unsigned i = 0; i < sizeof(values) / sizeof(*values); ++i) {
        struct {
            uint32_t before, setting, after;
        } owner = {0x18374625u, values[i], 0xfecdb798u};

        uint32_t expected = i < 5 ? values[i] : 2;
        ki_cpu_ai_difficulty_validate_operator(&owner.setting);
        assert(owner.setting == expected && owner.before == 0x18374625u &&
               owner.after == 0xfecdb798u);
    }
    /* An invalid fullword with a valid lowbyte must become medium before a
     * subsequent derive. Without validation, its lowbyte selects row0. */
    uint32_t setting = 0x01000000u;
    Fixture f;
    initialize(&f);
    f.progression = 0;
    f.setting = (uint8_t)setting;
    derived(&f, 7, 0, 0x12345678u);
    ki_cpu_ai_difficulty_validate_operator(&setting);
    initialize(&f);
    f.progression = 0;
    f.setting = (uint8_t)setting;
    derived(&f, 13, 0, 0x12345678u);
    /* Rawlow5 derive caps to extra-hard; validator instead stores medium2. */
    setting = 5;
    initialize(&f);
    f.progression = 0;
    f.setting = (uint8_t)setting;
    derived(&f, 30, 0, 0x12345678u);
    ki_cpu_ai_difficulty_validate_operator(&setting);
    initialize(&f);
    f.progression = 0;
    f.setting = (uint8_t)setting;
    derived(&f, 13, 0, 0x12345678u);
}

static void operator_corpus(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    uint32_t raw, expected;
    unsigned cases = 0;
    while (fscanf(file, "%x %x", &raw, &expected) == 2) {
        struct {
            uint32_t before, setting, after;
        } owner = {0x51426738u, raw, 0xa1f0c3d2u};

        ki_cpu_ai_difficulty_validate_operator(&owner.setting);
        assert(owner.setting == expected && owner.before == 0x51426738u &&
               owner.after == 0xa1f0c3d2u);
        ++cases;
    }
    assert(feof(file) && !ferror(file) && !fclose(file) && cases);
    printf("original operator instruction corpus %u cases PASS\n", cases);
}

static void progression_boundaries(void) {
    uint32_t mode = 1, progression = 9;
    uint8_t entry = 255;
    KiCpuAiDifficultyResult r =
        ki_cpu_ai_difficulty_advance_progression(&mode, &progression, &entry);
    assert(r.status == KI_CPU_AI_DIFFICULTY_PROGRESSION_CONTINUE &&
           r.source_address == 0x88022eb8u);
    assert(!r.read_address && mode == 1 && progression == 10 && !entry);
    entry = 128;
    r = ki_cpu_ai_difficulty_advance_progression(&mode, &progression, &entry);
    assert(r.status == KI_CPU_AI_DIFFICULTY_PROGRESSION_TERMINAL &&
           r.source_address == 0x8802be1cu);
    assert(!r.read_address && progression == 10 && !entry);
    const uint32_t other_modes[] = {0, 2, 0x1000001u, UINT32_MAX};
    for (unsigned i = 0; i < sizeof(other_modes) / sizeof(*other_modes); ++i) {
        mode = other_modes[i];
        entry = 255;
        r = ki_cpu_ai_difficulty_advance_progression(&mode, NULL, &entry);
        assert(r.status == KI_CPU_AI_DIFFICULTY_PROGRESSION_CONTINUE && !entry &&
               r.source_address == 0x88022eb8u && !r.read_address && mode == other_modes[i]);
    }
    const uint32_t before[] = {UINT32_MAX, 0x7fffffffu, 0x80000000u, 0xfffffffeu};
    const uint32_t after[] = {0, 0x80000000u, 0x80000001u, UINT32_MAX};
    mode = 1;
    for (unsigned i = 0; i < sizeof(before) / sizeof(*before); ++i) {
        progression = before[i];
        entry = 77;
        r = ki_cpu_ai_difficulty_advance_progression(&mode, &progression, &entry);
        assert(r.status == KI_CPU_AI_DIFFICULTY_PROGRESSION_CONTINUE && progression == after[i] &&
               !entry);
    }
    entry = 99;
    progression = 8;
    r = ki_cpu_ai_difficulty_advance_progression(NULL, &progression, &entry);
    assert(r.status == KI_CPU_AI_DIFFICULTY_UNSUPPORTED_CONTEXT &&
           r.source_address == 0x88022e78u && r.read_address == 0x8808f3acu && entry == 99 &&
           progression == 8);
    r = ki_cpu_ai_difficulty_advance_progression(&mode, &progression, NULL);
    assert(r.status == KI_CPU_AI_DIFFICULTY_UNSUPPORTED_CONTEXT &&
           r.source_address == 0x88022e80u && r.read_address == 0x8808f3e2u && progression == 8);
    r = ki_cpu_ai_difficulty_advance_progression(&mode, NULL, &entry);
    assert(r.status == KI_CPU_AI_DIFFICULTY_UNSUPPORTED_CONTEXT &&
           r.source_address == 0x88022e94u && r.read_address == 0x8808f3e4u && !entry);
}

static void progression_corpus(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    uint32_t mode, progression, entry, target, expected, cleared;
    unsigned cases = 0;
    while (fscanf(file, "%x %x %x %x %x %x", &mode, &progression, &entry, &target, &expected,
                  &cleared) == 6) {
        struct {
            uint32_t before, mode, progression, after;
            uint8_t entry, guard;
        } owner = {0xa5b6c7d8u, mode, progression, 0x12348765u, (uint8_t)entry, 0xee};

        KiCpuAiDifficultyResult r =
            ki_cpu_ai_difficulty_advance_progression(&owner.mode, &owner.progression, &owner.entry);
        assert(r.source_address == target && !r.read_address &&
               r.status == (target == 0x88022eb8u ? KI_CPU_AI_DIFFICULTY_PROGRESSION_CONTINUE
                                                  : KI_CPU_AI_DIFFICULTY_PROGRESSION_TERMINAL));
        assert(owner.mode == mode && owner.progression == expected && owner.entry == cleared &&
               owner.before == 0xa5b6c7d8u && owner.after == 0x12348765u && owner.guard == 0xee);
        ++cases;
    }
    assert(feof(file) && !ferror(file) && !fclose(file) && cases);
    printf("original progression instruction corpus %u cases PASS\n", cases);
}

static void derive_boundaries(void) {
    Fixture f;
    const uint8_t lower[] = {236, 238, 241, 246, 251};
    const uint8_t upper[] = {10, 12, 15, 15, 15};
    const uint8_t first[] = {7, 10, 13, 18, 30};
    const uint8_t second[] = {11, 15, 18, 25, 35};
    for (unsigned row = 0; row < 5u; ++row) {
        initialize(&f);
        f.setting = (uint8_t)row;
        f.state.adjustment = 128;
        int32_t level = (int32_t)second[row] + (int32_t)lower[row] - 256;
        derived(&f, (uint8_t)(level > 0 ? level : 1), lower[row], 0x12345678u);
        initialize(&f);
        f.setting = (uint8_t)row;
        f.state.adjustment = 127;
        derived(&f, (uint8_t)(second[row] + upper[row]), upper[row], 0x12345678u);
        initialize(&f);
        f.setting = (uint8_t)row;
        f.progression = 0;
        f.state.adjustment = 127;
        derived(&f, first[row], 0, 0x12345678u);
    }
    initialize(&f);
    f.setting = 0;
    f.state.adjustment = 245;
    derived(&f, 1, 245, 0x12345678u); /* Exactly zero sum is raised to1. */
    initialize(&f);
    f.setting = 0;
    f.state.adjustment = 246;
    derived(&f, 1, 246, 0x12345678u);
    initialize(&f);
    f.progression = 9;
    f.state.adjustment = 9;
    f.context.cpu_p1 = f.context.cpu_p2 = NULL;
    derived(&f, 50, 9, 0x12345678u); /* Sum59 does not require flags or clear pointer. */
    initialize(&f);
    f.progression = 9;
    f.state.adjustment = 10;
    derived(&f, 50, 10, 0x8808bd00u);
    initialize(&f);
    f.progression = 9;
    f.state.adjustment = 10;
    f.p2 = 128;
    f.context.cpu_p1 = NULL;
    derived(&f, 50, 10, 0x8808bc00u);
    initialize(&f);
    f.progression = 9;
    f.state.adjustment = 10;
    f.p1 = 0;
    derived(&f, 50, 10, 0x12345678u);
    initialize(&f);
    f.progression = 14;
    derived(&f, 50, 0, 0x8808bd00u); /* Unsigned241. */
    initialize(&f);
    f.progression = 15;
    derived(&f, 15, 0, 0x12345678u);
    initialize(&f);
    f.progression = 255;
    f.state.adjustment = 15;
    derived(&f, 30, 15, 0x12345678u);
    initialize(&f);
    f.setting = 255;
    f.progression = 0;
    f.state.adjustment = 251;
    derived(&f, 30, 0, 0x12345678u); /* RawlowFF cap4, not separate word validation. */
    initialize(&f);
    f.probe = 1;
    derived(&f, 33, 15, 0x12345678u);
    initialize(&f);
    f.state.adjustment = 15;
    f.probe = 2;
    derived(&f, 20, 2, 0x12345678u); /* Reload after callback. */
    initialize(&f);
    f.progression = 0;
    f.state.adjustment = 15;
    f.probe = 2;
    derived(&f, 13, 0, 0x12345678u); /* First-bout clear AFTER callback. */
}

static void failure(Fixture *f, uint32_t source, uint32_t address, KiCpuAiDifficultyStatus status,
                    uint8_t adjustment) {
    KiCpuAiDifficultyResult r = ki_cpu_ai_difficulty_derive(&f->context);
    assert(r.status == status && r.source_address == source && r.read_address == address);
    assert(f->state.effective_level == 77u && f->state.special_actor == 0x12345678u);
    assert(f->state.adjustment == adjustment);
}

static void derive_failures(void) {
    Fixture f;
    initialize(&f);
    f.context.progression_low = NULL;
    failure(&f, 0x8800053cu, 0x8808f3e4u, KI_CPU_AI_DIFFICULTY_UNSUPPORTED_CONTEXT, 0);
    assert(!f.reads);
    initialize(&f);
    f.context.operator_low = NULL;
    failure(&f, 0x880005b0u, 0x8803a168u, KI_CPU_AI_DIFFICULTY_UNSUPPORTED_CONTEXT, 0);
    assert(!f.reads);
    const uint32_t sources[] = {0x880005d8u, 0x880005f0u, 0x88000614u};
    const uint32_t addresses[] = {0x8800058au, 0x8800058bu, 0x8800057cu};
    for (unsigned i = 0; i < 3u; ++i) {
        initialize(&f);
        f.progression = 0;
        f.state.adjustment = 127;
        f.fail_address = addresses[i];
        failure(&f, sources[i], addresses[i], KI_CPU_AI_DIFFICULTY_UNSUPPORTED_READ,
                i == 2u ? 15 : 127);
        assert(f.reads == i + 1u); /* Base failure retains clamp, not first-bout clear. */
    }
    initialize(&f);
    f.context.read_byte = NULL;
    failure(&f, sources[0], addresses[0], KI_CPU_AI_DIFFICULTY_UNSUPPORTED_READ, 0);
    initialize(&f);
    f.progression = 14;
    f.state.adjustment = 127;
    f.context.cpu_p2 = NULL;
    failure(&f, 0x88000650u, 0x8808f5f7u, KI_CPU_AI_DIFFICULTY_UNSUPPORTED_CONTEXT, 15);
    initialize(&f);
    f.progression = 14;
    f.context.cpu_p1 = NULL;
    failure(&f, 0x88000668u, 0x8808f5f3u, KI_CPU_AI_DIFFICULTY_UNSUPPORTED_CONTEXT, 0);
}

static int32_t signed_byte(uint8_t v) {
    return v < 128u ? (int32_t)v : (int32_t)v - 256;
}

static void result_boundaries(void) {
    Fixture f;
    const uint32_t results[] = {0, 1, 2, UINT32_MAX};
    const uint8_t adjustments[] = {0, 127, 128, 251};
    for (unsigned r = 0; r < 4u; ++r) {
        for (unsigned flags = 0; flags < 4u; ++flags) {
            for (unsigned a = 0; a < 4u; ++a) {
                for (unsigned p = 8; p <= 9u; ++p) {
                    initialize(&f);
                    f.p1 = (uint8_t)(flags & 1u);
                    f.p2 = (uint8_t)((flags >> 1) * 128u);
                    f.progression = (uint8_t)p;
                    f.state.adjustment = adjustments[a];
                    unsigned loser = results[r] == 1u ? f.p2 : f.p1;
                    unsigned winner = results[r] == 1u ? f.p1 : f.p2;
                    int32_t expected = signed_byte(adjustments[a]);
                    if (loser) {
                        expected += 5;
                        if (expected < 0) {
                            expected = 0;
                        }
                    } else if (winner) {
                        expected -= p < 9u ? 4 : 1;
                    } else {
                        f.context.progression_low = NULL;
                    }
                    if (loser) {
                        f.context.progression_low = NULL;
                    }
                    KiCpuAiDifficultyResult answer =
                        ki_cpu_ai_difficulty_adjust_result(&f.context, results[r]);
                    KiCpuAiDifficultyState slots = {.adjustment = adjustments[a]};
                    KiCpuAiDifficultyResult physical =
                        ki_cpu_ai_difficulty_adjust_slots(&slots, (uint8_t)p, flags, results[r]);
                    assert(physical.status == answer.status &&
                           slots.adjustment == (uint8_t)expected);
                    assert(answer.status == KI_CPU_AI_DIFFICULTY_RESET_REQUIRED &&
                           answer.source_address == 0x88000294u);
                    assert(!answer.read_address && f.state.adjustment == (uint8_t)expected);
                    assert(f.state.effective_level == 77u && f.state.special_actor == 0x12345678u &&
                           !f.reads);
                }
            }
        }
    }
    initialize(&f);
    f.p1 = 0;
    f.p2 = 1;
    f.context.progression_low = NULL;
    assert(ki_cpu_ai_difficulty_adjust_result(&f.context, 1).status ==
           KI_CPU_AI_DIFFICULTY_RESET_REQUIRED);
    assert(f.state.adjustment == 5u);
    assert(ki_cpu_ai_difficulty_adjust_result(&f.context, 1).status ==
           KI_CPU_AI_DIFFICULTY_RESET_REQUIRED);
    assert(f.state.adjustment == 10u); /* No invented once-only guard. */
    const uint32_t sources[] = {0x880070bcu, 0x880070c0u, 0x880070ecu};
    const uint32_t addresses[] = {0x8808f5f3u, 0x8808f5f7u, 0x8808f3e4u};
    for (unsigned i = 0; i < 3u; ++i) {
        initialize(&f);
        f.state.adjustment = 128;
        if (i == 0u) {
            f.context.cpu_p1 = NULL;
        }
        if (i == 1u) {
            f.context.cpu_p2 = NULL;
        }
        if (i == 2u) {
            f.context.progression_low = NULL;
        }
        KiCpuAiDifficultyResult answer = ki_cpu_ai_difficulty_adjust_result(&f.context, 1);
        assert(answer.status == KI_CPU_AI_DIFFICULTY_UNSUPPORTED_CONTEXT);
        assert(answer.source_address == sources[i] && answer.read_address == addresses[i]);
        assert(f.state.adjustment == 128u && f.state.effective_level == 77u);
    }
}

static uint8_t *load(const char *path) {
    FILE *file = fopen(path, "rb");
    assert(file);
    uint8_t *bytes = malloc(8388608u);
    assert(bytes);
    assert(fread(bytes, 1, 8388608u, file) == 8388608u && fgetc(file) == EOF);
    assert(!fclose(file));
    return bytes;
}

static uint32_t word(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

static void original_pair(const char *mode, const char *pre_path, const char *post_path,
                          uint32_t a1) {
    uint8_t *pre = load(pre_path), *post = load(post_path);
    Fixture f;
    initialize(&f);
    f.state = (KiCpuAiDifficultyState){pre[0x8dc2c], pre[0x8dc2e], word(pre + 0x88578)};
    f.context.progression_low = pre + 0x8f3e4;
    f.context.operator_low = pre + 0x3a168;
    f.context.cpu_p1 = pre + 0x8f5f3;
    f.context.cpu_p2 = pre + 0x8f5f7;
    f.context.read_byte = ki_cpu_ai_data_read_byte;
    f.context.read_context = NULL;
    bool derive = !strcmp(mode, "derive");
    assert(derive || !strcmp(mode, "result"));
    KiCpuAiDifficultyResult r = derive ? ki_cpu_ai_difficulty_derive(&f.context)
                                       : ki_cpu_ai_difficulty_adjust_result(&f.context, a1);
    assert(r.status == (derive ? KI_CPU_AI_DIFFICULTY_INITIALIZER_REQUIRED
                               : KI_CPU_AI_DIFFICULTY_RESET_REQUIRED));
    assert(f.state.effective_level == post[0x8dc2c] && f.state.adjustment == post[0x8dc2e]);
    assert(f.state.special_actor == word(post + 0x88578));
    if (!derive) {
        /* The original result leaf changes no RAM outside its one byte owner. */
        for (unsigned i = 0; i < 8388608u; ++i) {
            if (i != 0x8dc2eu) {
                assert(pre[i] == post[i]);
            }
        }
    }
    free(pre);
    free(post);
    printf("original %s difficulty owner projection PASS\n", mode);
}

int main(int argc, char **argv) {
    operator_validation();
    progression_boundaries();
    derive_boundaries();
    derive_failures();
    result_boundaries();
    puts("difficulty source boundaries PASS (result raw-A1/byte wrap/order/partial stops)");
    if (argc == 3) {
        if (!strcmp(argv[1], "operator")) {
            operator_corpus(argv[2]);
        } else {
            assert(!strcmp(argv[1], "progression"));
            progression_corpus(argv[2]);
        }
    } else if (argc != 1) {
        assert(argc == 4 || argc == 5);
        assert(strcmp(argv[1], "result") || argc == 5);
        uint32_t a1 = argc == 5 ? (uint32_t)strtoul(argv[4], NULL, 0) : 0;
        original_pair(argv[1], argv[2], argv[3], a1);
    }
    return 0;
}
