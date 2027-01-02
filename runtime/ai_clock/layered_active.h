#pragma once
#include "layered_ready.h"

typedef struct {
    KiCastleProvider base;
    const KiLayeredAsset *asset;
} KiLayeredProvider;

/* 12B8 to 12DC precedes the asset-dependent work. Leave the full
 * display pass for the converged attempt, after actor sample fitting. */
static bool layered_measure(void *context, const KiCpuAiClock *engine, const KiGame *game,
                            KiArcadeAiSamples *samples) {
    KiLayeredProvider *p = context;
    p->base.clock.work.background = 2;
    return castle_measure(&p->base, engine, game, samples);
}

static bool layered_finish(void *context, const KiGame *before, const KiGame *after,
                           KiArcadeAiProjection *projection, uint32_t *duration) {
    KiLayeredProvider *p = context;
    int previous[4];
    for (unsigned i = 0; i < 4; i++) {
        previous[i] = before->canyon_scene.geometry.actor[i].value[KI_CG_COUNTDOWN];
    }
    KiLayeredReadyWork w;
    if (!layer_indexed_work(p->base.banks->layers, &w, after, p->asset, previous)) {
        return false;
    }
    p->base.render += w.background + w.deck + 2 + w.ropes;
    return castle_finish(&p->base, before, after, projection, duration);
}

static inline bool ki_layered_clock_model(KiLayeredProvider *p, const KiCastleBanks *banks,
                                          const KiLayeredAsset *asset, const KiGame *game,
                                          KiArcadeAiModel *model, unsigned *entry) {
    if (!p || !asset || !game || !clock_layered_stage(game->simulation.stage) ||
        !clock_pair_model(&p->base, banks, game, model, entry)) {
        return false;
    }
    p->asset = asset;
    model->context = p;
    /* Canyon shares the fighter pass through the draw. The scenery
     * charge follows it. Use the same tentative Count, then require
     * every sample to match the complete measured pass as usual. */
    if (game->simulation.stage == KI1_STAGE_CANYON && banks->observation) {
        model->predict = castle_predict;
    }
    model->measure = layered_measure;
    model->finish = layered_finish;
    return true;
}
