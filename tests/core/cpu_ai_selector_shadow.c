/* Shadow comparison, no gameplay change: native forced_control/forced_direction
 * versus the original02880 selector evaluated through ki_game_working_input_gates.
 * Arguments: effects bank, then deterministic "held1 held2" input files (ordinary
 * reset, characters0/1, stage as reset). Gates are read pre-actor (after the
 * prepare-phase axis refresh, as original00854 precedes the actors); the second
 * slot's same-tick writes by the first actor are not modelled and are counted
 * as phase-uncertain ticks. Frozen ticks are reported separately because native
 * prepare returns before refreshing its forced fields. Exit status is0 unless
 * the harness itself fails; divergences are findings, not test failures. */
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { KEEP, ZERO, LEFT, RIGHT, MISSING, KINDS };

static const char *const names[KINDS] = {"KEEP", "ZERO", "LEFT", "RIGHT", "MISSING"};

static unsigned original_kind(const KiWorkingInputSelection *s) {
    if (s->disposition == KI_WORKING_MISSING) {
        return MISSING;
    }
    if (s->disposition == KI_WORKING_KEEP) {
        return KEEP;
    }
    return s->replacement_word == 0x100u ? LEFT : s->replacement_word == 0x200u ? RIGHT : ZERO;
}

static unsigned native_kind(const KiFighter *f) {
    if (!f->forced_control) {
        return KEEP;
    }
    return f->forced_direction < 0 ? LEFT : f->forced_direction > 0 ? RIGHT : ZERO;
}

static uint8_t *read_file(const char *path, size_t *size) {
    FILE *file = fopen(path, "rb");
    assert(file);
    assert(!fseek(file, 0, SEEK_END));
    long n = ftell(file);
    assert(n > 0);
    rewind(file);
    uint8_t *data = malloc((size_t)n);
    assert(data && fread(data, 1, (size_t)n, file) == (size_t)n);
    fclose(file);
    *size = (size_t)n;
    return data;
}

int main(int argc, char **argv) {
    assert(argc >= 3);
    size_t bank_size;
    uint8_t *bank = read_file(argv[1], &bank_size);
    unsigned total[KINDS][KINDS] = {{0}}, frozen = 0, uncertain = 0, ticks_all = 0;
    for (int arg = 2; arg < argc; ++arg) {
        FILE *input = fopen(argv[arg], "r");
        assert(input);
        static KiGame game, pre;
        assert(ki_game_reset_players(&game, 0, 1, 0));
        unsigned counts[KINDS][KINDS] = {{0}}, shown = 0, h0, h1, tick = 0;
        while (fscanf(input, "%u %u", &h0, &h1) == 2) {
            pre = game;
            ki_simulation_axis(&pre.simulation); /* Prepare-phase00854 refresh. */
            KiWorkingInputSelection sel[2];
            for (unsigned p = 0; p < 2; ++p) {
                KiWorkingInputGates g = ki_game_working_input_gates(&pre, p);
                sel[p] = ki_combat_input_select_raw(&g, p);
            }
            KiTickInput in = {.tick = tick, .held = {(uint16_t)h0, (uint16_t)h1}};
            assert(ki_game_step(&game, bank, &in));
            if (game.simulation.freeze_actors) {
                ++frozen;
                ++tick;
                continue;
            }
            /* Owners the first actor can write before the second slot's02880. */
            bool moved = game.cpu_ai_state.reserved[8] != pre.cpu_ai_state.reserved[8] ||
                         game.combat.finish_committed != pre.combat.finish_committed ||
                         game.combat.finishing.result_ticks != pre.combat.finishing.result_ticks ||
                         game.combat.round_6229 != pre.combat.round_6229 ||
                         game.combat.round_loser != pre.combat.round_loser ||
                         game.combat.boss_death_ticks != pre.combat.boss_death_ticks;
            for (unsigned p = 0; p < 2; ++p) {
                unsigned o = original_kind(&sel[p]);
                unsigned n = native_kind(&game.simulation.fighters[p]);
                if (p == 1 && moved && o != n) {
                    ++uncertain;
                    continue;
                }
                ++counts[o][n];
                if (o != n && shown < 6) {
                    ++shown;
                    printf("  %s t%u p%u original %s@%08x%s native %s | round %u 6229 %u loser %u "
                           "finish %u result %u 9f10 %u life %u danger %u dist %d facing %d\n",
                           argv[arg], tick, p, names[o], sel[p].decision_address,
                           o == MISSING ? "(missing)" : "", names[n],
                           (unsigned)(uint8_t)pre.combat.round_ticks, pre.combat.round_6229,
                           pre.combat.round_loser, (unsigned)(uint8_t)pre.combat.finish_committed,
                           pre.combat.finishing.result_ticks, pre.cpu_ai_state.reserved[8],
                           pre.combat.vitals[p].life_q8, pre.combat.vitals[p].danger,
                           pre.simulation.separation_distance_q8,
                           pre.simulation.fighters[p].facing);
                }
            }
            ++tick;
        }
        fclose(input);
        ticks_all += tick;
        unsigned agree = 0, differ = 0;
        for (unsigned o = 0; o < KINDS; ++o) {
            for (unsigned n = 0; n < KINDS; ++n) {
                total[o][n] += counts[o][n];
                if (o == n) {
                    agree += counts[o][n];
                } else {
                    differ += counts[o][n];
                }
            }
        }
        printf("%s: %u ticks, %u slot decisions agree, %u differ\n", argv[arg], tick, agree,
               differ);
    }
    printf("SHADOW ticks=%u frozen=%u p2_phase_uncertain=%u\n", ticks_all, frozen, uncertain);
    for (unsigned o = 0; o < KINDS; ++o) {
        for (unsigned n = 0; n < KINDS; ++n) {
            if (total[o][n]) {
                printf("  original %-7s native %-5s %u\n", names[o], names[n], total[o][n]);
            }
        }
    }
    free(bank);
    return 0;
}
