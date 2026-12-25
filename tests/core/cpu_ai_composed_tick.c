/* Composed inactive CPU tick (AI-07.42), test harness only. Argument: effects bank.
 * Per tick, in original 008b8 order: physical08234 sampling of every slot into
 * the canonical7280 span, then the original engine for enabled CPU slots 0→1
 * (ki_cpu_ai_native_engine_bind inputs) overwriting their word/release, then
 * ki_game_step_raw publishes the span and runs actors with the 02880 lifetime.
 * CONDITIONED: AI state is the AI-06.19 reset projection with hints/difficulty
 * at the natural first-bout level13/adjustment0, and the RNG uses the original
 * mix with a synthetic Count stride (native Count source AI-04.11 is open).
 * Asserts order/verbatim publication and reports engine events; it does not
 * accept original CPU behavior. */
#include "core/ai/cpu_ai_lifecycle.h"
#include "core/ai/cpu_ai_native.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *bank;

static uint8_t *read_file(const char *path) {
    FILE *file = fopen(path, "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long n = ftell(file);
    assert(n > 0);
    rewind(file);
    uint8_t *data = malloc((size_t)n);
    assert(data && fread(data, 1, (size_t)n, file) == (size_t)n);
    fclose(file);
    return data;
}

static void put32(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(v >> (8u * i));
    }
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

typedef struct {
    uint32_t state, count;
    unsigned draws;
} Conditioned;

static uint32_t conditioned_random(void *opaque) {
    Conditioned *r = opaque;
    r->count += 0x00012345u; /* CONDITIONED synthetic Count stride. */
    ++r->draws;
    return ki_cpu_ai_random_advance(&r->state, r->count);
}

typedef struct {
    unsigned ticks, calls, events[4], unbound, actor_starts[2], word_changes;
    unsigned first_unsupported_tick;
    uint32_t first_unsupported_address;
} Report;

static void run(unsigned cpu_mask, unsigned ticks, Report *report) {
    static KiGame g;
    assert(ki_game_reset_players(&g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, cpu_mask));
    ki_cpu_ai_state_reset_projection(&g.cpu_ai_state);
    ki_cpu_ai_hints_initialize(&g.cpu_ai_state.hints, 13);
    g.cpu_ai_globals.difficulty.effective_level = 13;
    g.cpu_ai_globals.difficulty.adjustment = 0;
    memset(g.cpu_ai_output, 0, sizeof g.cpu_ai_output);
    Conditioned rng = {.state = 0x13579bdfu, .count = 0x40000000u};
    bool stopped[2] = {false, false};
    memset(report, 0, sizeof *report);
    unsigned prior_active[2] = {0, 0};
    uint32_t prior_cpu_word = 0;
    for (unsigned t = 0; t < ticks; ++t) {
        /* 08234: every slot from its physical port (humans idle here). */
        uint8_t span[14] = {0};
        for (unsigned p = 0; p < 2; ++p) {
            uint16_t old = (uint16_t)get32(g.cpu_ai_output + p * 4), now = 0;
            put32(span + p * 4, now | (uint32_t)(uint16_t)(now & ~old) << 16);
            uint16_t release = (uint16_t)(old & ~now);
            span[8 + p * 4] = (uint8_t)release;
            span[9 + p * 4] = (uint8_t)(release >> 8);
        }
        memcpy(g.cpu_ai_output, span, sizeof span);
        /* 008e8..00910: enabled CPU slots 0 then 1 on the shared owners. */
        for (unsigned slot = 0; slot < 2; ++slot) {
            if (!(cpu_mask & (1u << slot)) || stopped[slot]) {
                continue;
            }
            KiCpuAiNativeEngineContext ctx = {.boundary = {.game = &g,
                                                           .random = conditioned_random,
                                                           .random_context = &rng,
                                                           .self_slot = slot}};
            if (!ki_cpu_ai_native_engine_bind(&g, &ctx)) {
                ++report->unbound;
                continue;
            }
            KiCpuAiEngineResult r = ki_cpu_ai_native_engine_game(&ctx);
            ++report->calls;
            assert((unsigned)r.event < 4);
            ++report->events[r.event];
            /* Page0: the first call's T9=0 policy read (f29c/f368) is supplied. */
            assert(!(r.event == KI_CPU_AI_ENGINE_UNSUPPORTED &&
                     (r.source_address == 0x8800f29cu || r.source_address == 0x8800f368u)));
            if (r.event == KI_CPU_AI_ENGINE_UNSUPPORTED) {
                stopped[slot] = true;
                if (!report->first_unsupported_tick) {
                    report->first_unsupported_tick = t + 1;
                    report->first_unsupported_address = r.source_address;
                }
            }
        }
        uint8_t published[14];
        memcpy(published, g.cpu_ai_output, sizeof published);
        if ((cpu_mask & 2) && get32(published + 4) != prior_cpu_word) {
            ++report->word_changes;
            prior_cpu_word = get32(published + 4);
        }
        assert(ki_game_step_raw(&g, bank, g.simulation.tick, g.cpu_ai_output, NULL, NULL, NULL,
                                NULL, NULL));
        unsigned at = (g.combat.input.cursor + 255u) & 255u;
        for (unsigned p = 0; p < 2; ++p) {
            /* History holds the post-AI word verbatim (published before 02880). */
            assert(g.combat.input.samples[p][at] == get32(published + p * 4));
            if (g.combat.players[p].active && !prior_active[p]) {
                ++report->actor_starts[p];
            }
            prior_active[p] = g.combat.players[p].active;
        }
        ++report->ticks;
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    bank = read_file(argv[1]);
    static const unsigned masks[] = {2, 1, 3};
    for (unsigned i = 0; i < 3; ++i) {
        Report r;
        run(masks[i], 600, &r);
        assert(r.calls && r.events[KI_CPU_AI_ENGINE_RETURN]);
        /* AI-07.43: canonical +2C binding removes the former TJ FB30 stop;
         * all enabled slots now receive every call in this bounded fixture. */
        assert(!r.unbound && !r.events[KI_CPU_AI_ENGINE_UNSUPPORTED]);
        assert(r.calls == (masks[i] == 3 ? 1200u : 600u));
        if (masks[i] == 2) {
            assert(!r.events[KI_CPU_AI_ENGINE_UNSUPPORTED] && r.word_changes);
        }
        printf("COMPOSED cpu_mask=%u ticks=%u calls=%u unbound=%u return=%u wait=%u queued=%u "
               "unsupported=%u first_unsupported_tick=%u@%08x cpu_word_changes=%u "
               "actor_starts=%u/%u\n",
               masks[i], r.ticks, r.calls, r.unbound, r.events[KI_CPU_AI_ENGINE_RETURN],
               r.events[KI_CPU_AI_ENGINE_RETURN_WAIT], r.events[KI_CPU_AI_ENGINE_RETURN_QUEUED],
               r.events[KI_CPU_AI_ENGINE_UNSUPPORTED], r.first_unsupported_tick,
               r.first_unsupported_address, r.word_changes, r.actor_starts[0], r.actor_starts[1]);
    }
    free(bank);
    return 0;
}
