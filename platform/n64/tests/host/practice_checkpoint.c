#include "platform/n64/src/runtime/practice_checkpoint.h"
#include <assert.h>

static void check_practice_arenas(void) {
    const struct {
        unsigned stage;
        size_t scene, bytes;
    } arenas[] = {
        {KI1_STAGE_SKULL_CHAMBER, 0, 0},
        {KI1_STAGE_CANYON, offsetof(KiGame, layered_scene),
         offsetof(KiGame, projected_scene) - offsetof(KiGame, layered_scene)},
        {KI1_STAGE_COLISEUM, offsetof(KiGame, layered_scene), sizeof(KiLayeredScene)},
        {KI1_STAGE_SKY_PLATFORM, offsetof(KiGame, projected_scene), sizeof(KiProjectedScene9)},
        {KI1_STAGE_DESERT_ROOFTOP, offsetof(KiGame, projected_scene8), sizeof(KiProjectedScene8)},
        {KI1_STAGE_CHICAGO_ROOFTOP, offsetof(KiGame, projected_scene7), sizeof(KiProjectedScene7)},
        {KI1_STAGE_CASTLE_ROOFTOP, offsetof(KiGame, projected_scene6),
         offsetof(KiGame, cpu_ai_state) - offsetof(KiGame, projected_scene6)},
    };

    KiGame game = {0};
    uint8_t *raw = (uint8_t *)&game;
    const size_t first_scene = offsetof(KiGame, layered_scene);
    const size_t scene_end = offsetof(KiGame, cpu_ai_state);
    KiN64PracticeCheckpoint slot = {0};
    for (size_t i = 0; i < sizeof(arenas) / sizeof(*arenas); ++i) {
        const size_t scene = arenas[i].scene;
        const size_t bytes = arenas[i].bytes;
        game.simulation.stage = arenas[i].stage;
        game.simulation.fighters[0].x_q8 = -1234;
        game.match_clock = 5678;
        /* Model several previously visited arenas retaining their scene data. */
        memset(raw + first_scene, 0x55, scene_end - first_scene);
        memset(raw + scene, 0x22, bytes);
        assert(practice_checkpoint_save_mode(&slot, &game, KI_PRACTICE_CLOCK_ON, true));
        assert(slot.bytes < bytes + 2048);
        assert(slot.clock == KI_PRACTICE_CLOCK_ON);

        memset(raw + first_scene, 0x77, scene_end - first_scene);
        game.simulation.fighters[0].x_q8 = 9000;
        game.match_clock = 0;
        --slot.bytes;
        assert(!practice_checkpoint_restore(&slot, &game));
        assert(game.simulation.fighters[0].x_q8 == 9000);
        ++slot.bytes;
        assert(practice_checkpoint_restore(&slot, &game));
        assert(game.simulation.fighters[0].x_q8 == -1234);
        assert(game.match_clock == 5678);
        for (size_t j = first_scene; j < scene_end; ++j) {
            assert(raw[j] == (j >= scene && j < scene + bytes ? 0x22 : 0x77));
        }
    }
    practice_checkpoint_clear(&slot);
}

static void check_full_checkpoint(void) {
    KiGame game = {0};
    KiN64PracticeCheckpoint slot = {0};
    game.simulation.stage = KI1_STAGE_SKULL_CHAMBER;
    uint8_t *scene = (uint8_t *)&game.projected_scene;
    scene[0] = 0x50;
    assert(practice_checkpoint_save(&slot, &game, KI_PRACTICE_CLOCK_OFF));
    scene[0] = 0;
    game.simulation.stage = KI1_STAGE_CANYON;
    assert(!practice_checkpoint_restore(&slot, &game));
    game.simulation.stage = KI1_STAGE_SKULL_CHAMBER;
    assert(practice_checkpoint_restore(&slot, &game));
    assert(scene[0] == 0x50);
    practice_checkpoint_clear(&slot);
}

int main(void) {
    check_practice_arenas();
    check_full_checkpoint();
    return 0;
}
