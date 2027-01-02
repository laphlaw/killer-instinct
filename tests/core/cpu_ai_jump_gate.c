/* Original-word grounded gate plus source-conditioned Sabre direct jump.
 * Actual storedstage3 is retained; no natural jump/complete tick claim. */
#include "core/game/game.h"
#include "core/ai/cpu_ai_data.h"
#include "core/combat/combat.c"
#include "core/stages.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    KiGame *game;
    unsigned player, calls, afterimages;
    int vx, vy, gravity;
    uint32_t old_script;
    unsigned old_flags, old_mask, old_axis_x, old_axis_z;
    uint8_t old46, oldde;
} Probe;

static uint32_t random_draw(void *context) {
    (void)context;
    assert(0 && "Sabre jump category0 must not draw");
    return 0;
}

static void order(void *context, unsigned player, unsigned front) {
    (void)context;
    (void)player;
    (void)front;
    assert(0 && "jump direct063FC must not insert painter");
}

static bool action(KiCpuAiHints *shared, KiCpuAiHint *recipient, uint8_t character,
                   uint8_t category, uint8_t mode, KiCpuAiRandom random, void *context) {
    Probe *q = context;
    KiGame *g = q->game;
    unsigned p = q->player;
    KiFighter *f = &g->simulation.fighters[p];
    KiCombatState *s = &g->combat.players[p];
    assert(character == 8 && category == 0 && recipient == &g->combat.ai_actors[1 - p].hint);
    assert(f->velocity_x_q8 == q->vx && f->velocity_y_q8 == q->vy && f->gravity == q->gravity);
    assert(f->motion_axis_x == (int32_t)q->old_axis_x &&
           f->motion_axis_z == (int32_t)q->old_axis_z);
    assert(f->action_mask == q->old_mask && s->script == q->old_script && s->flags == q->old_flags);
    assert(g->combat.commands[p].action == 12 && g->combat.commands[p].action_tick == 0x2345);
    assert(!g->combat.guards[p].selection && !g->combat.guards[p].guard_class &&
           !g->combat.commands[p].attack_class && !s->hurt);
    assert(!f->guard_interrupt && g->combat.cancels[p].mask == 0x1234 &&
           g->combat.commands[p].pending == 23);
    ++q->calls;
    return ki_cpu_ai_hint_action_to(shared, recipient, character, category, mode, random, context);
}

static void afterimage(void *context, const KiSimulation *simulation, unsigned player) {
    Probe *q = context;
    assert(player == q->player);
    assert(q->game->combat.jump_gate[player] == q->old46 &&
           simulation->fighters[player].boundary_hold == q->oldde);
    ++q->afterimages;
}

static void initialize(KiGame *g, unsigned p) {
    assert(ki_game_reset_players(g, p ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF,
                                 p ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO, 0));
    assert(g->simulation.stage ==
           KI1_STAGE_MOUNTAIN_TEMPLE); /* Actual flat constructor, not forced0. */
    ki_cpu_ai_hints_initialize(&g->cpu_ai_state.hints, 50);
    g->simulation.fighters[p].script_rate = 208; /* Explicit source625D=0 rate. */
    KiFighter *f = &g->simulation.fighters[p];
    f->motion_controls = false;
    f->combat_lock = true;
    f->action_visual = true;
    f->elevation_q8 = f->shadow_height_q8 = 0;
    f->velocity_y_q8 = 0;
    f->gravity = 0;
    f->action_mask = f->command_mask = 0xffff;
    g->combat.players[p] = (KiCombatState){
        .active = 1, .script = 0x8806cb3cu, .flags = 2, .group = 28, .frame = 3, .timer_q8 = 65536};
    g->combat.commands[p].action_tick = 0x2345;
    g->combat.commands[1 - p].received_metadata = 77;
}

static KiCombatHooks hooks(KiGame *g, unsigned p, Probe *q, KiCombatAiHintHooks *ai,
                           KiCombatRawActorHooks *raw) {
    *q = (Probe){.game = g, .player = p};
    *ai = (KiCombatAiHintHooks){.shared = &g->cpu_ai_state.hints,
                                .random = random_draw,
                                .random_context = q,
                                .action = ki_cpu_ai_hint_action_to,
                                .opcode60 = ki_cpu_ai_hint_opcode60,
                                .read_byte = ki_cpu_ai_data_read_byte};
    *raw = (KiCombatRawActorHooks){.slots = 1u << p, .frame_clock = 0xbeef};
    return (KiCombatHooks){.context = q, .order = order, .ai_hints = ai, .raw_actors = raw};
}

static void corpus(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    unsigned p, gate, round, held, mask, life, target, count = 0;
    while (fscanf(file, "%u %u %u %u %u %u %u", &p, &gate, &round, &held, &mask, &life, &target) ==
           7) {
        KiGame g;
        initialize(&g, p);
        /* Other table unsupported: isolate the exact prior gate boundary. */
        g.simulation.fighters[p].character = KI_CHARACTER_COMBO;
        g.simulation.fighters[p].action_mask = (uint16_t)mask;
        g.combat.jump_gate[p] = (uint8_t)gate;
        g.combat.round_ticks = round | 0x1200;
        g.combat.input.held[p] = (uint16_t)held;
        g.combat.input.pressed[p] = 0xffff;
        g.combat.vitals[p].life_q8 = life;
        g.combat.cancels[p].mask = 0x8000; /* Exact next unsupported boundary if jump bypassed. */
        Probe q;
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks raw;
        KiCombatHooks h = hooks(&g, p, &q, &ai, &raw);
        KiInput input = {.up = true};
        KiRawActorPhaseResult r =
            ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input, 0xbeef);
        assert(r.status == KI_RAW_ACTOR_UNSUPPORTED && !r.vm_calls &&
               r.source_address == (target == 0x88003350u ? target : 0x880033f0u));
        assert(g.combat.jump_gate[p] == gate && g.combat.floor_refresh[p] == 20);
        ++count;
    }
    assert(feof(file) && !ferror(file) && count == 3712);
    fclose(file);
    puts("PASS3712 original-word Up/46/rawlife cases");
}

static void prefix(unsigned p) {
    for (unsigned value = 0; value < 256; ++value) {
        KiGame g;
        initialize(&g, p);
        g.combat.jump_gate[p] = (uint8_t)value;
        g.simulation.fighters[p].boundary_hold = 12;
        g.combat.commands[p].afterimage = 3;
        Probe q;
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks raw;
        KiCombatHooks h = hooks(&g, p, &q, &ai, &raw);
        q.old46 = (uint8_t)value;
        q.oldde = 12;
        h.afterimage = afterimage;
        KiInput input[2] = {{0}};
        KiCombatActorContext c = {.runtime = &g.combat, .hooks = &h, .input = input};
        actor_before(&c, &g.simulation, p);
        assert(q.afterimages == 1 && g.combat.jump_gate[p] == (value ? value - 1 : 0) &&
               g.simulation.fighters[p].boundary_hold == 11 && c.raw_prepared == (1u << p));
    }
}

static void direct(unsigned p) {
    static const uint16_t held[] = {0x40, 0x240, 0x140, 0x340, 0x140, 0x240};
    static const int vx[] = {0, 1024, -960, 1024, 1024, 1024};
    for (unsigned stage = 0; stage < 2; ++stage) {
        for (unsigned variant = 0; variant < 6; ++variant) {
            KiGame g, before;
            initialize(&g, p);
            if (!stage) {
                g.simulation.stage = 0;
            }
            KiFighter *f = &g.simulation.fighters[p];
            f->screen_x_q16 = variant == 5 ? INT32_MAX : variant == 4 ? 300 : 0;
            g.simulation.fighters[1 - p].screen_x_q16 = variant == 5 ? INT32_MIN : 200;
            f->facing =
                -1; /* Projected coordinate ordering, not retained facing, selects variant. */
            f->motion_axis_x = 73;
            f->motion_axis_z = 91;
            g.simulation.axis_x = 256;
            g.simulation.axis_z = 64;
            g.combat.input.held[p] = held[variant];
            g.combat.input.pressed[p] = 0x8000;
            g.combat.vitals[p].life_q8 = 0x8000;
            g.combat.cancels[p].mask = 0x1234;
            g.combat.commands[p].pending = 23;
            g.combat.guards[p].selection = 7;
            g.combat.guards[p].guard_class = 9;
            g.combat.commands[p].attack_class = 17;
            g.combat.players[p].hurt = 19;
            f->guard_interrupt = true;
            Probe q;
            KiCombatAiHintHooks ai;
            KiCombatRawActorHooks raw;
            KiCombatHooks h = hooks(&g, p, &q, &ai, &raw);
            q.vx = vx[variant];
            q.vy = variant ? 2688 : 2816;
            q.gravity = variant == 2 ? 168 : 152;
            q.old_script = g.combat.players[p].script;
            q.old_flags = g.combat.players[p].flags;
            q.old_mask = f->action_mask;
            q.old_axis_x = 73;
            q.old_axis_z = 91;
            ai.action = action;
            before = g;
            KiRawMotionResult r =
                ki_combat_jump_raw_hooks_state(&g.combat, &h, &g.simulation, p, 32, 0);
            if (p) {
                assert(r.status == KI_RAW_MOTION_BAD_CONTEXT && !q.calls &&
                       !memcmp(&g, &before, sizeof g));
                continue;
            }
            assert(r.status == KI_RAW_MOTION_JUMP_STARTED && q.calls == 1);
            assert(f->velocity_x_q8 == vx[variant] && f->velocity_y_q8 == q.vy &&
                   f->gravity == q.gravity);
            assert(f->motion_axis_x == 256 && f->motion_axis_z == 64 && f->action_mask == 63 &&
                   f->command_mask == 63);
            assert(g.combat.players[p].script == 0x8806be30u && g.combat.players[p].flags == 2);
            assert(g.combat.commands[p].action_tick == 0x2345 &&
                   g.combat.commands[1 - p].received_metadata == 77);
            assert(!memcmp(&g.combat.input, &before.combat.input, sizeof g.combat.input) &&
                   !memcmp(&g.cpu_ai_state.hints, &before.cpu_ai_state.hints,
                           sizeof g.cpu_ai_state.hints));
            assert(f->x_q8 == before.simulation.fighters[p].x_q8 &&
                   f->animation == before.simulation.fighters[p].animation);
            if (stage) {
                before = g;
                assert(ki_combat_jump_raw_state(&g.combat, &g.simulation, p, 32, 0).status ==
                       KI_RAW_MOTION_BAD_CONTEXT);
                assert(!memcmp(&g, &before, sizeof g));
            }
        }
    }
}

static void actual(const uint8_t *bank, unsigned p, uint8_t gate) {
    KiGame g, resumed, other;
    initialize(&g, p);
    initialize(&other, 1 - p);
    g.combat.jump_gate[p] = gate;
    uint8_t wire[KI_GAME_STATE_CAPACITY], a[KI_GAME_STATE_CAPACITY], b[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&g, wire, sizeof wire);
    assert(n == 94912 && ki_game_load(&resumed, wire, n));
    unsigned cursor = g.combat.input.cursor;
    for (unsigned copy = 0; copy < 2; ++copy) {
        KiGame *run = copy ? &resumed : &g;
        Probe q;
        KiCombatAiHintHooks ai;
        KiCombatRawActorHooks raw;
        (void)hooks(run, p, &q, &ai, &raw);
        uint8_t span[14] = {0};
        span[p * 4] = 0x40;
        span[p * 4 + 1] = 3;
        span[p * 4 + 3] = 0x80;
        bool stops = p && gate <= 1;
        unsigned tick = run->simulation.tick, clock = run->match_clock;
        assert(ki_game_step_raw_actors(run, bank, tick, span, NULL, NULL, NULL, NULL, NULL, &ai,
                                       &raw) == !stops);
        assert(raw.results[p].status ==
                   (stops ? KI_RAW_ACTOR_UNSUPPORTED : KI_RAW_ACTOR_COMPLETE) &&
               raw.results[p].vm_calls == !stops);
        assert(run->simulation.stage == KI1_STAGE_MOUNTAIN_TEMPLE &&
               run->combat.floor_refresh[p] == 20 &&
               run->combat.jump_gate[p] == (gate ? gate - 1 : 0));
        assert(run->combat.input.samples[p][cursor] == 0x80000340u);
        if (stops) {
            assert(raw.results[p].source_address == 0x8800335cu && run->simulation.tick == tick &&
                   run->match_clock == clock && run->combat.players[p].script == 0x8806cb3cu);
        } else if (gate <= 1) {
            assert(run->combat.players[p].script == 0x8806be3au &&
                   run->combat.players[p].frame == 7 &&
                   run->simulation.fighters[p].velocity_y_q8 == 2688);
        } else {
            assert(run->combat.players[p].script == 0x8806cb3cu);
        }
        assert(run->combat.commands[p].action_tick == 0x2345);
        if (!copy) {
            KiTickInput neutral = {0};
            assert(ki_game_step(&other, bank, &neutral));
        }
    }
    assert(ki_game_save(&g, a, sizeof a) == n && ki_game_save(&resumed, b, sizeof b) == n &&
           !memcmp(a, b, n));
}

static void frozen(const uint8_t *bank) {
    KiGame g, before;
    initialize(&g, 0);
    g.combat.jump_gate[0] = 255;
    g.combat.jump_gate[1] = 128;
    g.combat.freeze_ticks = 3;
    before = g;
    Probe q;
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    (void)hooks(&g, 0, &q, &ai, &raw);
    uint8_t span[14] = {0x40};
    assert(!ki_game_step_raw_actors(&g, bank, g.simulation.tick, span, NULL, NULL, NULL, NULL, NULL,
                                    &ai, &raw));
    assert(raw.results[0].source_address == 0x88002a70u && !memcmp(&g, &before, sizeof g));
}

/* A standing guard on the bolt route opens both bits before the next
 * selection. An existing guard must not suppress an allowed jump or crouch. */
static void guard_motion(unsigned p) {
    KiGame g;
    for (unsigned jump = 0; jump < 2; ++jump) {
        for (unsigned allow = 0; allow < 2; ++allow) {
            initialize(&g, p);
            KiCombatRuntime *r = &g.combat;
            KiFighter *f = &g.simulation.fighters[p];
            KiCombatActorContext actor = {.runtime = r};
            r->guards[p].active = 1;
            r->players[p].flags = 12;
            r->vitals[p].life_q8 = 0x7800;
            r->round_ticks = 0;
            f->action_mask = allow ? 255 : (jump ? 191 : 127);
            f->push_notice = 2;
            KiInput input = {.up = jump, .down = !jump};
            if (jump) {
                actor_landing_jump(r, &g.simulation, p, &input, false);
                assert(!!r->players[p].active == !allow);
                assert(!!f->combat_lock == !allow && !!f->motion_controls == allow);
            } else {
                assert(actor_select_controls(&actor, r, NULL, &g.simulation, p, &input, false));
                assert(f->push_notice == (allow ? 0u : 2u));
                assert((r->players[p].action == 11) == allow);
            }
            assert(!!r->guards[p].active == !allow);
        }
    }
    initialize(&g, p);
    KiCombatActorContext actor = {.runtime = &g.combat};
    g.combat.players[p].active = 0;
    g.simulation.fighters[p].animation = KI_ANIM_CROUCH;
    KiCancelState *cancel = &g.combat.cancels[p];
    cancel->mask = 0x1234;
    cancel->pressed = 128;
    actor_crouch_entry(&actor, &g.simulation, p);
    assert(!cancel->mask && !cancel->pressed);
    actor.prior_animation[p] = KI_ANIM_CROUCH;
    cancel->pressed = 512;
    actor_crouch_entry(&actor, &g.simulation, p);
    assert(cancel->pressed == 512);
}

int main(int argc, char **argv) {
    assert(argc == 3);
    corpus(argv[1]);
    FILE *file = fopen(argv[2], "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long n = ftell(file);
    assert(n > 0);
    rewind(file);
    uint8_t *bank = malloc((size_t)n);
    assert(bank && fread(bank, 1, (size_t)n, file) == (size_t)n);
    fclose(file);
    for (unsigned p = 0; p < 2; ++p) {
        guard_motion(p);
        prefix(p);
        direct(p);
        actual(bank, p, 0);
        actual(bank, p, 1);
        actual(bank, p, 12);
    }
    frozen(bank);
    free(bank);
    puts("PASS46prefix,bothslotgates,GP0Sabre0/3hintorder,GP1reachedstop,rawgame,codec/"
         "interleaving");
    return 0;
}
