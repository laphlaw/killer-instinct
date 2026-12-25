/* Canyon API wiring, separate from supplied-original physical comparisons.
 * Check the automatic scene phase against the independently invoked, already
 * reference-checked scene API using the completed physical camera. */
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *fp = fopen(argv[1], "rb");
    assert(fp);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank);
    assert(fread(bank, 1, KI_FX_BYTES, fp) == KI_FX_BYTES);
    assert(fgetc(fp) == EOF);
    fclose(fp);
    unsigned checks = 0, restores = 0;
    for (unsigned ch = 0; ch < KI_CHARACTER_COUNT; ++ch) {
        for (unsigned mask = 0; mask < 4; ++mask) {
            KiGame game;
            assert(ki_game_reset_canyon_players(&game, ch, KI_CHARACTER_SABREWULF, mask));
            assert(game.simulation.stage == KI1_STAGE_CANYON && game.combat.cpu_mask == mask &&
                   !game.canyon_scene.initialized);
            for (unsigned p = 0; p < 2; ++p) {
                const KiFighter *f = &game.simulation.fighters[p];
                assert(f->x_q8 == (p ? 32768 : -32768));
                assert(f->elevation_q8 == ki_simulation_ground(&game.simulation, p));
                assert(f->ground_q8 != f->elevation_q8 && f->shadow_height_q8 == 0);
            }
            for (unsigned tick = 0; tick < 2; ++tick) {
                KiGame expected = game;
                if (!expected.canyon_scene.initialized) {
                    assert(ki_game_canyon_scene_init(&expected, bank, KI_FX_BYTES));
                }
                KiTickInput input = {.tick = tick, .pressed = {tick ? 0 : 4, 0}};
                assert(ki_game_step(&game, bank, &input));
                assert(game.canyon_scene.initialized &&
                       game.simulation.stage_camera.camera.value[12] == 45);
                assert(game.combat.cpu_mask == mask);
                expected.simulation.stage_camera = game.simulation.stage_camera;
                ki_game_canyon_scene_tick(&expected, bank);
                assert(!memcmp(&expected.canyon_scene, &game.canyon_scene, sizeof(KiCanyonScene)));
                uint8_t data[KI_GAME_STATE_CAPACITY];
                size_t size = ki_game_save(&game, data, sizeof(data));
                KiGame restored;
                assert(size && ki_game_load(&restored, data, size));
                assert(ki_game_hash(&restored) == ki_game_hash(&game));
                assert(!memcmp(&restored.canyon_scene, &game.canyon_scene, sizeof(KiCanyonScene)));
                ++restores;
            }
            ++checks;
        }
    }
    free(bank);
    printf("CANYON_API resets=%u ticks=%u restores=%u state_bytes=%zu\n", checks, checks * 2,
           restores, ki_game_save(NULL, NULL, 0));
    return 0;
}
