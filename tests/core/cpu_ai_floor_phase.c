/* Original-word corpus and actual actor phase; not natural whole-game parity. */
#include "core/game/game.h"
#include "core/ai/cpu_ai_data.h"
#include "core/combat/combat.c"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    KiGame *game;
    unsigned player, observed;
    uint16_t before;
} Probe;

static uint32_t random_draw(void *context) {
    (void)context;
    assert(0 && "unexpected draw");
    return 0;
}

static void order(void *context, unsigned player, unsigned front) {
    Probe *q = context;
    (void)front;
    assert(player == q->player && q->game->combat.floor_refresh[player] == 20);
    ++q->observed;
}

static void afterimage(void *context, const KiSimulation *simulation, unsigned player) {
    Probe *q = context;
    (void)simulation;
    assert(player == q->player && q->game->combat.floor_refresh[player] == q->before);
    assert(q->game->combat.commands[player].invulnerability == 7);
    ++q->observed;
}

static void initialize(KiGame *g, unsigned p) {
    assert(ki_game_reset_players(g, p ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF,
                                 p ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO, 0));
    ki_cpu_ai_hints_initialize(&g->cpu_ai_state.hints, 50);
    g->simulation.fighters[p].script_rate = 208; /* Explicit source625D=0 rate. */
    g->simulation.fighters[p].motion_controls = false;
    g->combat.players[p].active = 0;
}

static KiCombatHooks hooks(KiGame *g, unsigned p, Probe *q, KiCombatAiHintHooks *ai,
                           KiCombatRawActorHooks *raw) {
    *q = (Probe){.game = g, .player = p};
    *ai = (KiCombatAiHintHooks){.shared = &g->cpu_ai_state.hints,
                                .random = random_draw,
                                .action = ki_cpu_ai_hint_action_to,
                                .opcode60 = ki_cpu_ai_hint_opcode60,
                                .read_byte = ki_cpu_ai_data_read_byte};
    *raw = (KiCombatRawActorHooks){.slots = 1u << p, .frame_clock = 0x3210};
    return (KiCombatHooks){.context = q, .order = order, .ai_hints = ai, .raw_actors = raw};
}

static void corpus(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    unsigned p, raw, stage, dec, next, target, helper, count = 0;
    int height;
    while (fscanf(file, "%u %u %d %u %u %u %x %u", &p, &raw, &height, &stage, &dec, &next, &target,
                  &helper) == 8) {
        KiGame g;
        initialize(&g, p);
        g.simulation.stage = stage;
        g.combat.floor_refresh[p] = (uint16_t)raw;
        Probe q;
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks selected;
        KiCombatHooks h = hooks(&g, p, &q, &ai, &selected);
        g.combat.commands[p].afterimage = 3;
        g.combat.commands[p].invulnerability = 7;
        q.before = (uint16_t)raw;
        h.afterimage = afterimage;
        KiInput input[2] = {{0}};
        KiCombatActorContext actor = {.runtime = &g.combat, .hooks = &h, .input = input};
        actor_before(&actor, &g.simulation, p);
        assert(q.observed == 1 && g.combat.floor_refresh[p] == dec);
        assert(g.combat.commands[p].invulnerability == 6);
        /* Import the original postphysics98 boundary; negative98 is not clamped. */
        g.simulation.fighters[p].shadow_height_q8 = height;
        KiRawActorPhaseResult r =
            ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input[p], 0x3210);
        assert(r.status == KI_RAW_ACTOR_UNSUPPORTED && r.source_address == 0x8800384cu &&
               r.vm_calls == 1 && r.vm_error == 0x88006678u);
        assert(g.combat.floor_refresh[p] == next);
        assert((target == 0x8800330cu) == (height == 0) && helper == (height == 0 && dec == 0));
        assert(g.combat.commands[p].afterimage == 2 && q.observed == 1);
        ++count;
    }
    assert(feof(file) && !ferror(file) && count == 96);
    fclose(file);
}

static void jump_gate(unsigned p) {
    for (unsigned reason = 0; reason < 4; ++reason) {
        KiGame g;
        initialize(&g, p);
        Probe q;
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks selected;
        KiCombatHooks h = hooks(&g, p, &q, &ai, &selected);
        g.combat.floor_refresh[p] = 0xffff;
        g.combat.input.held[p] = 0x40;
        g.combat.input.pressed[p] = 0x40;
        if (reason == 1) {
            g.combat.input.held[p] = 0; /* Pressed-only Up bypasses46. */
        }
        if (reason == 2) {
            g.simulation.fighters[p].action_mask &= (uint16_t)~0x40u;
        }
        if (reason == 3) {
            g.combat.round_ticks = 33;
        }
        KiInput input = {.up = true, .pressed_up = true};
        KiRawActorPhaseResult r =
            ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input, 0x3210);
        if (!reason && !p) {
            assert(r.status == KI_RAW_ACTOR_COMPLETE && r.source_address == 0x88003854u &&
                   r.vm_calls == 1);
        } else if (!reason) {
            assert(r.status == KI_RAW_ACTOR_UNSUPPORTED && r.source_address == 0x8800335cu &&
                   !r.vm_calls);
        } else {
            assert(r.status == KI_RAW_ACTOR_UNSUPPORTED && r.source_address == 0x8800384cu &&
                   r.vm_calls == 1 && r.vm_error == 0x88006678u);
        }
        assert(g.combat.floor_refresh[p] == 20 && !q.observed);
    }
}

static void actual(const uint8_t *bank, unsigned p) {
    KiGame g, resumed, other;
    initialize(&g, p);
    initialize(&other, 1 - p);
    g.combat.floor_refresh[p] = 0x8000;
    g.combat.commands[p].queued_action = 37;
    uint8_t wire[KI_GAME_STATE_CAPACITY], a[KI_GAME_STATE_CAPACITY], b[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&g, wire, sizeof wire);
    assert(n == 94912 && ki_game_load(&resumed, wire, n));
    for (unsigned copy = 0; copy < 2; ++copy) {
        KiGame *run = copy ? &resumed : &g;
        Probe q;
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks selected;
        (void)hooks(run, p, &q, &ai, &selected);
        uint8_t span[14] = {0};
        assert(ki_game_step_raw_actors(run, bank, run->simulation.tick, span, NULL, NULL, NULL,
                                       NULL, NULL, &ai, &selected));
        assert(selected.results[p].status == KI_RAW_ACTOR_COMPLETE &&
               selected.results[p].vm_calls == 1 && !selected.results[p].landed);
        assert(run->combat.floor_refresh[p] == 20 && run->combat.commands[p].queued_action == 0);
        if (!copy) {
            KiTickInput neutral = {0};
            assert(ki_game_step(&other, bank, &neutral));
        }
    }
    assert(ki_game_save(&g, a, sizeof a) == n && ki_game_save(&resumed, b, sizeof b) == n &&
           !memcmp(a, b, n));
    /* Default flat actor path maintains the same owner; freeze skips both writes. */
    initialize(&g, p);
    g.combat.floor_refresh[p] = 0x8000;
    g.simulation.fighters[p].elevation_q8 = 4096;
    g.simulation.fighters[p].velocity_y_q8 = 0;
    g.simulation.fighters[p].gravity = 0;
    g.simulation.fighters[p].motion_rate = 256;
    g.simulation.fighters[p].animation = KI_ANIM_JUMP;
    KiTickInput neutral = {0};
    assert(ki_game_step(&g, bank, &neutral));
    assert(g.combat.floor_refresh[p] == 0x7fff);
    g.combat.freeze_ticks = 2;
    neutral.tick = g.simulation.tick;
    assert(ki_game_step(&g, bank, &neutral) && g.combat.floor_refresh[p] == 0x7fff);
    g.combat.freeze_ticks = 0;
    g.simulation.fighters[p].elevation_q8 = 0;
    g.simulation.fighters[p].velocity_y_q8 = 0;
    neutral.tick = g.simulation.tick;
    assert(ki_game_step(&g, bank, &neutral) && g.combat.floor_refresh[p] == 20);
}

static void stage_contact(const uint8_t *bank, unsigned p, unsigned stage) {
    KiGame g;
    initialize(&g, p);
    g.simulation.stage = stage;
    KiTickInput neutral = {0};
    assert(ki_game_step(&g, bank, &neutral));
    assert(g.combat.floor_refresh[p] == 20);
    g.simulation.fighters[p].elevation_q8 = 4096;
    g.simulation.fighters[p].velocity_y_q8 = 0;
    neutral.tick = g.simulation.tick;
    assert(ki_game_step(&g, bank, &neutral));
    assert(g.combat.floor_refresh[p] == 19);
}

int main(int argc, char **argv) {
    assert(argc == 3);
    corpus(argv[1]);
    FILE *file = fopen(argv[2], "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long bytes = ftell(file);
    assert(bytes > 0);
    rewind(file);
    uint8_t *bank = malloc((size_t)bytes);
    assert(bank && fread(bank, 1, (size_t)bytes, file) == (size_t)bytes);
    fclose(file);
    for (unsigned p = 0; p < 2; ++p) {
        jump_gate(p);
        actual(bank, p);
        stage_contact(bank, p, KI1_STAGE_CASTLE_INTERIOR);
        stage_contact(bank, p, KI1_STAGE_TIGER_SHRINE);
        stage_contact(bank, p, KI1_STAGE_ALTAR);
        stage_contact(bank, p, KI1_STAGE_LAVA_BRIDGE);
        stage_contact(bank, p, KI1_STAGE_INDUSTRIAL_WAREHOUSE);
    }
    free(bank);
    puts("PASS floor9E original96cases/prefix observer order/raw "
         "wrap/ground-before-jump/BF/default/freeze/codec interleaved; SOURCE-CONDITIONED");
    return 0;
}
