/* Actual native host reset/composition boundary. No MAME/renderer state input. */
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include "platform/desktop/game/stage.h"
#include "ki_platform.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void persistent_same(const KiLayeredScene *a, const KiLayeredScene *b) {
    assert(a->initialized == b->initialized && a->sky_count == b->sky_count &&
           a->sky_cadence == b->sky_cadence);
    assert(a->view.sky_frame == b->view.sky_frame && a->view.sky_phase == b->view.sky_phase);
    assert(!memcmp(a->objects, b->objects, sizeof(a->objects)) &&
           !memcmp(a->clouds, b->clouds, sizeof(a->clouds)));
    assert(!memcmp(a->draw_objects, b->draw_objects, sizeof(a->draw_objects)) &&
           !memcmp(a->draw_clouds, b->draw_clouds, sizeof(a->draw_clouds)));
}

int main(int argc, char **argv) {
    assert(argc == 2);
    ki_asset_root(argv[1]);
    ki_stage_select(11);
    KiGame g = {0};
    int n;
    uint8_t *bank = ki_asset_load("/hit-effects.bin", &n);
    assert(n == KI_FX_BYTES);
    ki_stage_reset(&g, 0, 2, 0, bank);
    assert(g.simulation.stage == KI1_STAGE_COLISEUM && g.layered_scene.initialized);
    for (unsigned i = 0; i < 300; ++i) {
        KiTickInput in = {.tick = i};
        assert(ki_game_step(&g, bank, &in));
    }
    KiLayeredScene prior = g.layered_scene;
    ki_stage_reset(&g, 0, 2, 2, bank);
    persistent_same(&prior, &g.layered_scene);
    unsigned bats = 0;
    for (unsigned i = 2; i < 32; ++i) {
        if (g.effects.actors[i].type == 18 && g.effects.actors[i].owner == 1 &&
            g.effects.actors[i].kind == 20) {
            ++bats;
        }
    }
    assert(bats == 3 && g.combat.commands[1].orbit_count == 3);
    ki_stage_select(0);
    ki_stage_reset(&g, 0, 2, 0, bank);
    assert(g.simulation.stage == KI1_STAGE_MOUNTAIN_TEMPLE);
    persistent_same(&prior, &g.layered_scene);
    ki_stage_select(11);
    ki_stage_reset(&g, 0, 2, 0, bank);
    persistent_same(&prior, &g.layered_scene);
    uint32_t before = ki_game_hash(&g);
    uint16_t pixels[76800] = {0};
    ki_stage_back(pixels, &g);
    ki_stage_front(pixels, &g);
    assert(before == ki_game_hash(&g));
    uint8_t saved[KI_GAME_STATE_CAPACITY];
    size_t size = ki_game_save(&g, saved, sizeof(saved));
    assert(size);
    KiGame restored;
    assert(ki_game_load(&restored, saved, size));
    ki_stage_select(0);
    assert(ki_stage_restore(&restored));
    assert(ki_stage_is_coliseum());
    assert(ki_game_hash(&restored) == before);
    persistent_same(&prior, &restored.layered_scene);
    for (unsigned test = 0; test < 3; ++test) {
        KiGame bad = g;
        if (test == 0) {
            bad.layered_scene.sky_count = 0;
        }
        if (test == 1) {
            bad.layered_scene.view.sky_frame = bad.layered_scene.sky_count;
        }
        if (test == 2) {
            bad.layered_scene.clouds[0].phase = 48;
        }
        size = ki_game_save(&bad, saved, sizeof(saved));
        assert(size && !ki_game_load(&restored, saved, size) && ki_game_hash(&restored) == before);
    }
    printf("REACTOR_HOST persistent_boot_reset=pass owned_bats=3 pure_composition=pass "
           "canonical_restore=pass malformed_scene=3 state_bytes=%zu\n",
           size);
    free(bank);
    return 0;
}
