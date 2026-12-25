/* Inactive working-input selector/lifetime against original instruction words.
 * argv[1] is tools/verify/working_input_oracle.py output from the retained image.
 * Finish rows are CONDITIONED end-of-tick values; actor-entry freeze is the
 * prior row's end byte, as established by the working-input owner audit. */
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static KiGame game, before;

static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(value >> (8u * i));
    }
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void initialize(void) {
    assert(ki_game_reset_players(&game, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
    for (unsigned player = 0; player < 2; ++player) {
        for (unsigned i = 0; i < 256; ++i) {
            game.combat.input.samples[player][i] = 0x5aa50000u ^ (i * 977u) ^ player;
        }
        game.combat.input.released[player] = (uint16_t)(0x1234u + player);
    }
    game.combat.input.cursor = 17;
    game.combat.input.count = 256;
    memset(game.cpu_ai_output, 0xc3, sizeof game.cpu_ai_output);
}

static void expect_unchanged(void) {
    assert(!memcmp(&game, &before, sizeof game));
}

/* Exact represented +8 effect; history/rings/cursor unchanged otherwise. */
static void expect_admit(unsigned player, uint32_t word, uint32_t aux, bool replaced,
                         uint32_t stored, bool cleared, const KiWorkingInputToken *token) {
    assert(token->phase == KI_WORKING_PHASE_ADMITTED && token->saved_word == word);
    uint32_t now = replaced ? stored : word;
    assert(get32(game.cpu_ai_output + player * 4) == now);
    assert(get32(game.cpu_ai_output + (player ^ 1u) * 4) ==
           get32(before.cpu_ai_output + (player ^ 1u) * 4));
    unsigned represented = player ? 2u : 4u;
    for (unsigned i = 0; i < represented; ++i) {
        uint8_t source = (uint8_t)(aux >> (8u * i));
        assert(game.cpu_ai_output[8 + player * 4 + i] == (cleared ? 0 : source));
    }
    assert(!replaced || game.combat.input.held[player] == (uint16_t)stored);
    assert(!replaced || game.combat.input.pressed[player] == (uint16_t)(stored >> 16));
    assert(game.combat.input.released[player] ==
           (cleared ? 0 : before.combat.input.released[player]));
    assert(!memcmp(game.combat.input.samples, before.combat.input.samples,
                   sizeof game.combat.input.samples));
    assert(game.combat.input.cursor == before.combat.input.cursor &&
           game.combat.input.count == before.combat.input.count);
}

static unsigned rng_state = 0x851cu;

static unsigned next_rng(void) {
    rng_state = rng_state * 1103515245u + 12345u;
    return rng_state >> 8;
}

static void selector_line(char *line, unsigned *cases, unsigned *direction_cases) {
    unsigned gp, f[12], word, aux, stop, replaced, stored, cleared, saved, count;
    long distance, facing;
    int used = 0;
    int n =
        sscanf(line, "S %u %u %u %u %u %u %ld %u %u %u %u %u %ld %u %u %u %u %u %u %u %u%n", &gp,
               &f[0], &f[1], &f[2], &f[3], &f[4], &distance, &f[6], &f[7], &f[8], &f[9], &f[10],
               &facing, &word, &aux, &stop, &replaced, &stored, &cleared, &saved, &count, &used);
    assert(n == 21 && gp < 2 && count <= 12 && stop == 0x88002994u && saved == word);
    unsigned reads[12];
    char *cursor = line + used;
    for (unsigned i = 0; i < count; ++i) {
        reads[i] = (unsigned)strtoul(cursor, &cursor, 10);
    }
    KiWorkingInputGates gates = {.present = (1u << KI_WORKING_GATE_COUNT) - 1u,
                                 .finishing_type = (uint8_t)f[0],
                                 .match_clock = f[1],
                                 .life = (uint16_t)f[2],
                                 .danger = (uint8_t)f[3],
                                 .boss_death_ticks = (uint16_t)f[4],
                                 .distance = (int32_t)distance,
                                 .finish_committed = (uint8_t)f[6],
                                 .result_ticks = (uint8_t)f[7],
                                 .round_ticks = (uint8_t)f[8],
                                 .counter_6229 = (uint8_t)f[9],
                                 .round_loser = (uint8_t)f[10],
                                 .facing = (int8_t)facing};
    KiWorkingInputSelection s = ki_combat_input_select_raw(&gates, gp);
    assert(s.disposition == (replaced ? KI_WORKING_REPLACE : KI_WORKING_KEEP));
    assert(!replaced || s.replacement_word == stored);
    assert(cleared == (replaced && !stored));
    assert(s.read_count == count);
    for (unsigned i = 0; i < count; ++i) {
        assert(s.reads[i] == reads[i]);
    }
    if (replaced && stored) {
        ++*direction_cases;
    }

    initialize();
    put32(game.cpu_ai_output + gp * 4, word);
    for (unsigned i = 0; i < (gp ? 2u : 4u); ++i) {
        game.cpu_ai_output[8 + gp * 4 + i] = (uint8_t)(aux >> (8u * i));
    }
    game.combat.input.held[gp] = (uint16_t)word;
    game.combat.input.pressed[gp] = (uint16_t)(word >> 16);
    before = game;
    KiWorkingInputToken token =
        ki_combat_input_admit_raw(&game.combat.input, game.cpu_ai_output, gp, &gates);
    expect_admit(gp, word, aux, replaced, stored, cleared, &token);
    KiWorkingInputToken copy = token;
    if (next_rng() & 1u) {
        assert(ki_combat_input_freeze_gate_raw(&token, 1) == KI_WORKING_PHASE_FROZEN);
        expect_admit(gp, word, aux, replaced, stored, cleared, &copy); /* No restore. */
    } else {
        assert(ki_combat_input_freeze_gate_raw(&token, 0) == KI_WORKING_PHASE_BODY);
        ki_combat_input_exit_normal_raw(&game.combat.input, game.cpu_ai_output, &token);
        assert(token.phase == KI_WORKING_PHASE_RESTORED);
        assert(get32(game.cpu_ai_output + gp * 4) == word);
        assert(game.combat.input.held[gp] == (uint16_t)word &&
               game.combat.input.pressed[gp] == (uint16_t)(word >> 16));
        for (unsigned i = 0; i < (gp ? 2u : 4u); ++i) { /* Restore omits +8. */
            assert(game.cpu_ai_output[8 + gp * 4 + i] ==
                   (cleared ? 0 : (uint8_t)(aux >> (8u * i))));
        }
    }

    /* Removing a reached read stops there with no write; unreached reads do not matter. */
    unsigned missing_index = next_rng() % count;
    KiWorkingInputGates partial = gates;
    partial.present &= ~(1u << reads[missing_index]);
    unsigned first = missing_index;
    for (unsigned i = 0; i < missing_index; ++i) {
        if (reads[i] == reads[missing_index]) { /* 61f4 can be read twice. */
            first = i;
            break;
        }
    }
    initialize();
    before = game;
    token = ki_combat_input_admit_raw(&game.combat.input, game.cpu_ai_output, gp, &partial);
    assert(token.phase == KI_WORKING_PHASE_NONE &&
           token.selection.disposition == KI_WORKING_MISSING &&
           token.selection.missing == (KiWorkingGateField)reads[first] &&
           token.selection.read_count == first + 1);
    expect_unchanged();
    uint32_t unread = gates.present;
    for (unsigned i = 0; i < count; ++i) {
        unread &= ~(1u << reads[i]);
    }
    if (unread) {
        partial = gates;
        partial.present &= ~unread;
        KiWorkingInputSelection same = ki_combat_input_select_raw(&partial, gp);
        assert(same.disposition == s.disposition && same.replacement_word == s.replacement_word &&
               same.read_count == count);
    }
    ++*cases;
}

static void finish_rows(void) {
    /* p2-bar1-finish ticks206..209 retained9f10=0,9f2c=0,84f8 nonzero,8520=43.
     * actor54/E4 are not retained; every combination reaches zero replacement. */
    static const struct {
        uint32_t history, saved, working;
        uint8_t entry_freeze;
    } rows[] = {{1, 1, 1, 0}, {1, 1, 0, 1}, {0x10001, 0x10001, 0x10001, 0}};

    for (unsigned life = 0; life < 2; ++life) {
        for (unsigned danger = 0; danger < 2; ++danger) {
            initialize();
            for (unsigned row = 0; row < 3; ++row) {
                put32(game.cpu_ai_output + 4, rows[row].history); /* History published first. */
                game.combat.input.held[1] = (uint16_t)rows[row].history;
                game.combat.input.pressed[1] = (uint16_t)(rows[row].history >> 16);
                KiWorkingInputGates gates = {.present = (1u << KI_WORKING_GATE_COUNT) - 1u,
                                             .match_clock = 0x00090531u,
                                             .life = (uint16_t)(life * 0x3c00u),
                                             .danger = (uint8_t)danger,
                                             .finish_committed = 43,
                                             .distance = 16651};
                KiWorkingInputToken token =
                    ki_combat_input_admit_raw(&game.combat.input, game.cpu_ai_output, 1, &gates);
                assert(token.selection.disposition == KI_WORKING_REPLACE &&
                       token.selection.replacement_word == 0);
                assert(token.saved_word == rows[row].saved);
                if (ki_combat_input_freeze_gate_raw(&token, rows[row].entry_freeze) ==
                    KI_WORKING_PHASE_BODY) {
                    ki_combat_input_exit_normal_raw(&game.combat.input, game.cpu_ai_output, &token);
                }
                assert(get32(game.cpu_ai_output + 4) == rows[row].working);
            }
        }
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *file = fopen(argv[1], "r");
    assert(file);
    static char line[512];
    unsigned cases = 0, direction_cases = 0, freezes = 0, exits = 0;
    while (fgets(line, sizeof line, file)) {
        if (line[0] == 'S') {
            selector_line(line, &cases, &direction_cases);
        } else if (line[0] == 'F') {
            unsigned freeze, target;
            assert(sscanf(line, "F %u %u", &freeze, &target) == 2);
            KiWorkingInputToken token = {.phase = KI_WORKING_PHASE_ADMITTED};
            KiWorkingPhase phase = ki_combat_input_freeze_gate_raw(&token, (uint8_t)freeze);
            assert(phase ==
                   (target == 0x880021c8u ? KI_WORKING_PHASE_FROZEN : KI_WORKING_PHASE_BODY));
            assert(target == 0x880021c8u || target == 0x88002a7cu);
            ++freezes;
        } else if (line[0] == 'R') {
            unsigned gp, saved, stored, value;
            assert(sscanf(line, "R %u %u %u %u", &gp, &saved, &stored, &value) == 4);
            assert(stored == (gp < 2)); /* Pool actors never reach the native exit. */
            if (gp < 2) {
                initialize();
                KiWorkingInputToken token = {
                    .phase = KI_WORKING_PHASE_BODY, .player = gp, .saved_word = saved};
                ki_combat_input_exit_normal_raw(&game.combat.input, game.cpu_ai_output, &token);
                assert(get32(game.cpu_ai_output + gp * 4) == value);
            }
            ++exits;
        }
    }
    fclose(file);
    assert(cases >= 1000 && direction_cases && freezes == 4 && exits == 4);
    finish_rows();
    printf("working lifetime: %u original selector cases (%u direction), %u freeze, %u exit,"
           " 12 conditioned finish ticks\n",
           cases, direction_cases, freezes, exits);
    return 0;
}
