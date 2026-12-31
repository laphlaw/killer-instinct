/* Engine boundary inputs from verified KiGame owners (AI-07.40). Arguments:
 * exact 8 MiB original RAM snapshots captured after00854 (AI/actor boundaries).
 * Each is projected into the bound native owners (round/mode/8521/8523, flat X
 * and Z-68608); ki_cpu_ai_native_engine_bind must reproduce the original
 * 6228/8522/8521/8523 bytes and 7b4c/7b50 words. */
#include "core/ai/cpu_ai_native.h"
#include "core/stages.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static KiGame game;

static uint32_t ram32(const uint8_t *ram, uint32_t address) {
    const uint8_t *p = ram + (address - 0x88000000u);
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void owners(void) {
    assert(ki_game_reset_players(&game, 0, 1, 0));
    game.combat.round_ticks = 0x120; /* Low byte is the source byte. */
    game.combat.finishing.result_owner = 9;
    game.combat.danger_lock = 43;
    game.combat.finishing.result_ticks = 195;
    game.combat.finish_committed = 77; /* Not mode8522 or8523. */
    KiCpuAiNativeEngineContext ctx = {.boundary = {.self_slot = 1}};
    game.simulation.fighters[0].x_q8 = 1000;
    game.simulation.fighters[1].x_q8 = 4000; /* dx == 3000: determinable. */
    assert(ki_cpu_ai_native_engine_bind(&game, &ctx));
    assert(ctx.boundary.round_ticks == 0x20 && ctx.boundary.result_owner == 9 &&
           ctx.danger_lock == 43 && ctx.result_ticks == 195);
    assert(ctx.world_axis_x == 256 && !ctx.world_axis_z && ctx.boundary.self_slot == 1 &&
           !ctx.boundary.game && !ctx.boundary.random);
    game.simulation.fighters[1].x_q8 = -2000; /* dx == -3000. */
    assert(ki_cpu_ai_native_engine_bind(&game, &ctx) && ctx.world_axis_x == 0xffffff00u);
    /* Retained-axis cases: no write at all. */
    KiCpuAiNativeEngineContext before = ctx;
    game.simulation.fighters[1].x_q8 = -1999; /* |dx| < 3000. */
    assert(!ki_cpu_ai_native_engine_bind(&game, &ctx) && !memcmp(&ctx, &before, sizeof ctx));
    game.simulation.fighters[1].x_q8 = 90000;
    game.simulation.fighters[1].depth_q8 += 1; /* dz != 0. */
    assert(!ki_cpu_ai_native_engine_bind(&game, &ctx) && !memcmp(&ctx, &before, sizeof ctx));
    game.simulation.fighters[1].depth_q8 -= 1;
    for (unsigned stage = KI1_STAGE_CASTLE_ROOFTOP; stage <= KI1_STAGE_SKY_PLATFORM; ++stage) {
        game.simulation.stage = stage;
        assert(!ki_cpu_ai_native_engine_bind(&game, &ctx) && !memcmp(&ctx, &before, sizeof ctx));
    }
}

/* AI reads the retained integer +68. Rebuild it from the same-phase
 * camera and actor coordinates, with no screen position from the capture.
 * Contracted multiply-adds change the result even at ground level. */
static void flat_projection(const uint8_t *ram, KiSimulation simulation) {
    simulation.stage = ram[0x86238];
    assert(simulation.stage == KI1_STAGE_CASTLE_INTERIOR ||
           simulation.stage == KI1_STAGE_MOUNTAIN_TEMPLE);
    simulation.camera_x_q8 = (int32_t)ram32(ram, 0x880861c0u);
    simulation.camera_y_q8 = (int32_t)ram32(ram, 0x880861c4u);
    for (unsigned p = 0; p < 2; ++p) {
        uint32_t actor = 0x8808bc00u + 0x100 * p;
        KiFighter *fighter = &simulation.fighters[p];
        assert(!fighter->depth_q8 && !ram[actor - 0x88000000u + 0xf8]);
        fighter->elevation_q8 = (int32_t)ram32(ram, actor + 12);
        fighter->screen_x_q16 = fighter->screen_y_q16 = 0;
    }
    ki_simulation_project(&simulation);
    for (unsigned p = 0; p < 2; ++p) {
        uint32_t actor = 0x8808bc00u + 0x100 * p;
        assert((uint32_t)simulation.fighters[p].screen_x_q16 == ram32(ram, actor + 0x68));
        assert((uint32_t)simulation.fighters[p].screen_y_q16 == ram32(ram, actor + 0x6c));
    }
}

static void natural(const char *path) {
    FILE *file = fopen(path, "rb");
    assert(file);
    static uint8_t ram[8u << 20];
    assert(fread(ram, 1, sizeof ram, file) == sizeof ram && fgetc(file) == EOF);
    fclose(file);
    assert(ki_game_reset_players(&game, 0, 1, 0));
    game.combat.round_ticks = ram[0x86228];
    game.combat.finishing.result_owner = ram[0x88522];
    game.combat.danger_lock = ram[0x88521];
    game.combat.finishing.result_ticks = ram[0x88523];
    for (unsigned p = 0; p < 2; ++p) {
        uint32_t actor = 0x8808bc00u + p * 0x100u;
        game.simulation.fighters[p].x_q8 = (int32_t)ram32(ram, actor + 4);
        game.simulation.fighters[p].depth_q8 = (int32_t)(ram32(ram, actor + 8) - 68608u);
    }
    KiCpuAiNativeEngineContext ctx = {0};
    assert(ki_cpu_ai_native_engine_bind(&game, &ctx));
    assert(ctx.boundary.round_ticks == ram[0x86228] && ctx.boundary.result_owner == ram[0x88522]);
    assert(ctx.danger_lock == ram[0x88521] && ctx.result_ticks == ram[0x88523]);
    assert(ctx.world_axis_x == ram32(ram, 0x88087b4cu) &&
           ctx.world_axis_z == ram32(ram, 0x88087b50u));
    flat_projection(ram, game.simulation);
}

int main(int argc, char **argv) {
    owners();
    for (int i = 1; i < argc; ++i) {
        natural(argv[i]);
    }
    printf("ENGINE_BIND owners_widths=1 retained_axis_no_write=3+4stages natural_snapshots=%d\n",
           argc - 1);
    return 0;
}
