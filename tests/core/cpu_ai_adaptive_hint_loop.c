/* Natural original boundary witnesses, CONDITIONED native leaf/phase replay.
 * The55row helper replay supplies observed60/98 and does not reproduce the
 * intervening world, actor/AI updates, other consumers or native Count. */
#include "core/game/game.h"
#include "core/ai/cpu_ai_data.h"
#include "core/ai/cpu_ai_policy.h"
#include "core/combat/combat.c"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t old, count, result;
} AdaptiveDraw;

typedef struct {
    uint32_t state;
    const AdaptiveDraw *draws;
    unsigned count, index;
    const KiCpuAiVmActor *accepted_self;
    const KiCpuAiVmRecord *accepted_record;
} AdaptiveRandom;

typedef struct {
    KiCpuAiState state;
    KiCpuAiHint hint;
    uint32_t random, cancel, height;
    uint8_t character, producer_character;
} AdaptiveSnapshot;

typedef struct {
    uint32_t clock, hint, delay, cancel, height, current, timer, cursor;
} AdaptiveTick;

static void adaptive_path(char *out, size_t size, const char *dir, const char *name) {
    int n = snprintf(out, size, "%s/%s", dir, name);
    assert(n > 0 && (size_t)n < size);
}

static void adaptive_bytes(FILE *file, uint32_t address, void *value, size_t count) {
    assert(address >= 0x88000000u && (uint64_t)(address - 0x88000000u) + count <= 0x800000u);
    assert(!fseek(file, (long)(address - 0x88000000u), SEEK_SET));
    assert(fread(value, 1, count, file) == count);
}

static uint32_t adaptive_word(FILE *file, uint32_t address) {
    uint8_t b[4];
    adaptive_bytes(file, address, b, sizeof b);
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static AdaptiveSnapshot adaptive_snapshot(const char *dir, const char *name) {
    char path[4096];
    adaptive_path(path, sizeof path, dir, name);
    FILE *file = fopen(path, "rb");
    assert(file);
    assert(!fseek(file, 0, SEEK_END) && ftell(file) == 0x800000);
    AdaptiveSnapshot s = {0};
    adaptive_bytes(file, 0x88089cc8u, &s.state, sizeof s.state);
    adaptive_bytes(file, 0x8808bdd6u, &s.hint, sizeof s.hint);
    adaptive_bytes(file, 0x8808bd00u, &s.character, 1);
    adaptive_bytes(file, 0x8808bc00u, &s.producer_character, 1);
    s.random = adaptive_word(file, 0x88087268u);
    s.cancel = adaptive_word(file, 0x8808bd60u);
    s.height = adaptive_word(file, 0x8808bd98u);
    assert(!fclose(file));
    return s;
}

static unsigned adaptive_counts(const char *dir, AdaptiveDraw *producer, AdaptiveDraw select[128]) {
    char path[4096];
    adaptive_path(path, sizeof path, dir, "counts.txt");
    FILE *file = fopen(path, "r");
    assert(file);
    char kind[16];
    unsigned count = 0;
    bool seen = false;
    while (fscanf(file, "%15s", kind) == 1) {
        AdaptiveDraw draw;
        assert(fscanf(file, "%" SCNx32 " %" SCNx32 " %" SCNx32, &draw.old, &draw.count,
                      &draw.result) == 3);
        if (!strcmp(kind, "producer")) {
            assert(!seen && !count);
            *producer = draw;
            seen = true;
        } else {
            assert(!strcmp(kind, "select") && seen && count < 128);
            select[count++] = draw;
        }
    }
    assert(seen && count && !ferror(file) && !fclose(file));
    return count;
}

static unsigned adaptive_ticks(const char *dir, AdaptiveTick ticks[128]) {
    char path[4096];
    adaptive_path(path, sizeof path, dir, "loop.txt");
    FILE *file = fopen(path, "r");
    assert(file);
    unsigned count = 0;
    AdaptiveTick row;
    while (fscanf(file, "%" SCNx32, &row.clock) == 1) {
        assert(count < 128 && fscanf(file,
                                     "%" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32
                                     " %" SCNx32 " %" SCNx32,
                                     &row.hint, &row.delay, &row.cancel, &row.height, &row.current,
                                     &row.timer, &row.cursor) == 7);
        ticks[count++] = row;
    }
    assert(!ferror(file) && !fclose(file));
    return count;
}

static bool adaptive_random(void *context, uint32_t *value) {
    AdaptiveRandom *r = context;
    if (r->index >= r->count) {
        return false; /* Extra request stops, never fake0/retry. */
    }
    const AdaptiveDraw *draw = &r->draws[r->index];
    assert(r->state == draw->old);
    if (r->accepted_self) {
        assert(r->accepted_self->cooldown == 250 && r->accepted_record);
        assert(r->accepted_record->bytes[0x18] == 38 && !r->accepted_record->bytes[0x19] &&
               r->accepted_record->bytes[0x1a] == 38);
        assert(r->accepted_record->bytes[5] == 0xa6);
    }
    *value = ki_cpu_ai_random_advance(&r->state, draw->count);
    assert(*value == draw->result);
    ++r->index;
    return true;
}

static void adaptive_exact_state(const KiCpuAiState *actual, const KiCpuAiState *expected,
                                 const char *phase) {
    if (memcmp(actual, expected, sizeof *actual)) {
        const uint8_t *a = (const uint8_t *)actual, *b = (const uint8_t *)expected;
        for (size_t i = 0; i < sizeof *actual; ++i) {
            if (a[i] != b[i]) {
                fprintf(stderr, "adaptive %s first source owner880%05" PRIx32 ":%02x!=%02x\n",
                        phase, (uint32_t)(0x89cc8u + i), a[i], b[i]);
                break;
            }
        }
        assert(0 && "complete canonical2368 owner mismatch");
    }
}

static uint32_t adaptive_cursor(const KiCpuAiVmRecord *record) {
    const uint8_t *p = record->bytes;
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    AdaptiveDraw producer, selection[128];
    unsigned selected_draws = adaptive_counts(argv[2], &producer, selection);
    AdaptiveSnapshot pre = adaptive_snapshot(argv[1], "producer-pre.bin");
    AdaptiveSnapshot post = adaptive_snapshot(argv[1], "producer-post.bin");
    AdaptiveSnapshot expiry = adaptive_snapshot(argv[1], "expiry-pre.bin");
    AdaptiveSnapshot consumed = adaptive_snapshot(argv[1], "expiry-consumed.bin");
    AdaptiveSnapshot accepted = adaptive_snapshot(argv[1], "expiry-accepted.bin");
    assert(sizeof pre.state == 2368 && pre.character == 8 && producer.old == pre.random &&
           producer.result == post.random);
    assert(pre.producer_character == 2 &&
           ki_character_native(pre.producer_character) == KI_CHARACTER_COMBO &&
           ki_character_native(pre.character) == KI_CHARACTER_SABREWULF);
    assert(pre.state.hints.chance[38] == 70 && pre.state.hints.delay[38] == 46);
    AdaptiveRandom random = {.state = pre.random, .draws = &producer, .count = 1};
    KiCombatAiHintHooks hooks = {.shared = &pre.state.hints,
                                 .random_checked = adaptive_random,
                                 .random_context = &random,
                                 .action_checked = ki_cpu_ai_hint_action_to_checked,
                                 .opcode60_checked = ki_cpu_ai_hint_opcode60_checked,
                                 .read_byte = ki_cpu_ai_data_read_byte};
    assert(ki_combat_ai_hints_ready(&hooks, true));
    assert(script_byte(0, 0x88048d2eu) == 0 && script_byte(0, 0x88048d2fu) == 60);
    uint8_t operand = 0;
    assert(hint_script_byte(&hooks, 0x88048d30u, &operand) && operand == 38);
    KiCpuAiHintOpcode60Result produced =
        ki_cpu_ai_hint_opcode60_checked(&pre.state.hints, &pre.hint, 0x88048d2eu, hint_script_byte,
                                        &hooks, adaptive_random, &random);
    assert(produced.status == KI_CPU_AI_HINT_OPCODE60_COMPLETE && produced.published &&
           produced.category == 38 && produced.source_address == 0x880067a4u &&
           !produced.read_address && random.index == 1);
    adaptive_exact_state(&pre.state, &post.state, "producer79B4_to67A4");
    assert(!memcmp(&pre.hint, &post.hint, sizeof pre.hint) && random.state == post.random);
    assert(post.hint.category == 38 && post.hint.delay == 46 && !post.hint.cooldown);
    assert(post.state.hints.chance[38] == 97 && post.state.hints.delay[38] == 41);
    printf("ADAPTIVE_PRODUCER originalPC48D2E category38 Count=%08" PRIx32 " result=%08" PRIx32
           " full2368_hint_rng_exact checked\n",
           producer.count, random.state);

    AdaptiveTick ticks[128];
    unsigned count = adaptive_ticks(argv[2], ticks), holds = 0;
    assert(count == 55 && ticks[0].clock == 0x78 && ticks[count - 1].clock == 0xae);
    KiCpuAiHint hint = post.hint;
    KiCpuAiHintDecision decision = {0};
    uint32_t cancellation = 0;
    for (unsigned i = 0; i < count; ++i) {
        const AdaptiveTick *row = &ticks[i];
        assert(row->clock == 0x78u + i && row->hint == hint.category && row->delay == hint.delay);
        cancellation = row->cancel;
        KiCpuAiHint before = hint;
        decision = ki_cpu_ai_hint_tick(&hint, &cancellation, row->height);
        if (before.delay == 1 && row->height && !(row->cancel & 0x8000u)) {
            assert(!decision.replace && hint.delay == 1 && hint.category == 38);
            ++holds;
        }
        if (i + 1 < count) {
            assert(!decision.replace && cancellation == row->cancel);
            assert(hint.category == ticks[i + 1].hint && hint.delay == ticks[i + 1].delay);
        } else {
            assert(decision.replace && decision.category == 38 && !cancellation && !hint.category &&
                   !hint.delay);
            assert(row->timer == 0xa6 && row->cursor == 0x88082b98u && row->current == 1);
        }
    }
    assert(holds == 9 && expiry.hint.category == 38 && expiry.hint.delay == 1 &&
           !expiry.hint.cooldown);
    assert(expiry.state.records[1].bytes[5] == 0xa6 &&
           adaptive_cursor(&expiry.state.records[1]) == 0x88082b98u);
    assert(ticks[count - 1].cancel == expiry.cancel && ticks[count - 1].height == expiry.height &&
           ticks[count - 1].current == expiry.state.records[1].bytes[0x1a] &&
           consumed.random == expiry.random);
    assert(hint.category == consumed.hint.category && hint.delay == consumed.hint.delay &&
           cancellation == consumed.cancel);
    /* Pure tick includes the later accepted D8FA effect. The actual interrupt
     * adapter deliberately defers publishing it until policy_accept atF380. */
    assert(hint.cooldown == 250 && !consumed.hint.cooldown && accepted.hint.cooldown == 250);
    adaptive_exact_state(&consumed.state, &expiry.state, "expiryF02C_toF380_no_record_advance");
    printf("ADAPTIVE_TICK conditioned_observed60_98 calls=%u airborne_D7_1_holds=%u "
           "expiry_timerA6_cursor82B98 F380_D8_deferred\n",
           count, holds);

    /* Reinitialize at the natural consumed boundary. Intervening world/AI/RNG
     * effects between producer and expiry are supplied, not replayed here. */
    KiCpuAiVmActor self = {.character = consumed.character, .cooldown = consumed.hint.cooldown};
    random = (AdaptiveRandom){.state = consumed.random,
                              .draws = selection,
                              .count = selected_draws,
                              .accepted_self = &self,
                              .accepted_record = &consumed.state.records[1]};
    KiCpuAiSelectorContext selector = {.record = &consumed.state.records[1],
                                       .shared = &consumed.state.selector,
                                       .read_byte = ki_cpu_ai_data_read_byte,
                                       .random_checked = adaptive_random,
                                       .random_context = &random};
    KiCpuAiPolicyResult result = ki_cpu_ai_policy_accept(&selector, &self, decision.category, 250);
    assert(result.status == KI_CPU_AI_POLICY_ACCEPTED && result.category == 38 &&
           result.cooldown == 250 && result.script_address == 0x88082afeu &&
           result.source_address == 0x8800f390u);
    consumed.hint.cooldown = self.cooldown; /* Accepted typed-view publication. */
    adaptive_exact_state(&consumed.state, &accepted.state, "acceptF380_toF390");
    assert(!memcmp(&consumed.hint, &accepted.hint, sizeof consumed.hint) &&
           random.state == accepted.random);
    assert(random.index == selected_draws && consumed.state.records[1].bytes[5] == 0xa6 &&
           adaptive_cursor(&consumed.state.records[1]) == 0x88082afeu);
    printf("ADAPTIVE_ACCEPT category38 cooldownFA original_Count_draws=%u "
           "full2368_hint_cursor_rng_exact timerA6_retained\n",
           random.index);
    puts("ADAPTIVE_HINT_LOOP natural_original_witnesses conditioned_native_phases "
         "no_intervening_world_replay no_Count_provider AI_inactive");
    return 0;
}
