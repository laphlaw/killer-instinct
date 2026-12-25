#pragma once
#include "runtime/layered_stage.h"
#include "core/game/game.h"
typedef void (*KiColiseumConvert)(const uint16_t *, uint16_t *);

typedef enum {
    KI_CANYON_PATH_UNKNOWN,
    KI_CANYON_PATH_DIRECT_RGBA,
    KI_CANYON_PATH_DANGER_RGBA,
    KI_CANYON_PATH_GENERIC_BGR,
    KI_CANYON_PATH_WORLD_SKIPPED,
} KiCanyonRenderPath;

extern KiCanyonRenderPath ki_canyon_render_path;

typedef struct {
    KiLayeredInitial initial;
    KiLayeredAsset asset;
    uint16_t *bgr, *scratch;
    KiColiseumConvert convert, inverse; /* Optional exact RGBA-to-BGR device path. */
} KiColiseumAdapter;

int ki_coliseum_bind(KiColiseumAdapter *, const uint8_t *bank, size_t bytes, uint16_t *bgr,
                     uint16_t *scratch, KiColiseumConvert);
/* General layered/flat reset. Canyon5 requires the actual immutable effect bank;
 * shared scene initialization runs after restoring the inactive owners. Metadata
 * survives UI bank replacement; no asset pixels are read during reset. */
void ki_coliseum_reset_stage_fx(KiColiseumAdapter *, KiGame *, unsigned arena, unsigned p1,
                                unsigned p2, unsigned cpu, const uint8_t *effect_bank,
                                size_t effect_bytes);
void ki_coliseum_back(KiColiseumAdapter *, uint16_t *rgba, const KiGame *);
void ki_coliseum_front(KiColiseumAdapter *, uint16_t *rgba, const KiGame *);

/* BGR actors callback: phase0=tint/actors, phase1=flash after foreground. */
typedef int (*KiColiseumActorsDraw)(uint16_t *, const KiGame *, unsigned, void *);
int ki_coliseum_compose(KiColiseumAdapter *, uint16_t *, const KiGame *, KiColiseumActorsDraw,
                        void *);
