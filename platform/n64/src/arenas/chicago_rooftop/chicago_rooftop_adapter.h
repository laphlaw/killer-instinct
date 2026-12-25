#pragma once
#include "runtime/projected_draw.h"
#include "runtime/fall_scene.h"
#include "core/game/game.h"
typedef int (*KiChicagoRooftopActorsDraw)(uint16_t *, const KiGame *, unsigned, void *);
typedef void (*KiChicagoRooftopActorsPrepare)(uint16_t *, const KiGame *, void *);
typedef void (*KiChicagoRooftopConvert)(const uint16_t *, uint16_t *);

typedef struct {
    KiLayeredScene layered;
    KiCanyonScene canyon;
    KiProjectedMotion motion;
    KiProjectedScene9 scene9;
    KiProjectedScene8 scene8;
    KiProjectedScene6 scene6;
    KiProjectedFlash flash;
} KiChicagoRooftopRetained;

typedef struct {
    KiProjectedAsset *asset;
    KiProjectedDrawAsset *graph;
    KiProjectedDrawState *state;
    KiProjectedMaterials *materials;
    KiProjectedScene *scene, *repeat;
    uint16_t *bgr, *tick_rgba;
    KiChicagoRooftopConvert convert, inverse;
    KiFallAsset *fall;
    KiProjectedScene7 seed;
    KiProjectedScreen7Asset screen;
    KiProjectedSpriteAsset sprites[4];
    KiProjectedPalette7 palette7;
    uint16_t palette[21][64];
    KiChicagoRooftopRetained retained;
    KiProjectedMotion draw_motion;
    unsigned ready, pending_tick, before_tick;
    uint16_t *fast_panorama;
    uint32_t monitor_live_tick;
    int monitor_syncpoint;
    bool monitor_pending;
    uint8_t monitor_live_row;
    bool monitor_live_valid;
    bool fast_panorama_tail_ready;
    void *painter_workspace;
    bool painter_ready, painter_declined;
    unsigned fall_point_count;
    const KiGame *validated_game;
} KiChicagoRooftopAdapter;

/* Both CPU actor canvases must have16-byte cacheline alignment; graph planes8.
 * Constructors bind borrowed actual frame history; they do not clear it or mutate KiGame. */
int ki_chicago_rooftop_bind(KiChicagoRooftopAdapter *, void *, size_t, void *, size_t, void *,
                            size_t, void *, size_t, KiProjectedScene *, uint16_t *, const uint8_t *,
                            size_t, const uint8_t *, size_t);
int ki_chicago_rooftop_attach_fall(KiChicagoRooftopAdapter *, KiFallAsset *, const void *, size_t);
int ki_chicago_rooftop_reset(KiChicagoRooftopAdapter *, KiGame *, unsigned, unsigned, unsigned);
/* Direct display rendering can replace every pixel without feedback history. */
bool ki_chicago_rooftop_full_redraw(const KiChicagoRooftopAdapter *, const KiGame *);
int ki_chicago_rooftop_compose(KiChicagoRooftopAdapter *, uint16_t *, const KiGame *,
                               KiChicagoRooftopActorsDraw, void *);
int ki_chicago_rooftop_compose_with_prepare(KiChicagoRooftopAdapter *, uint16_t *, const KiGame *,
                                            KiChicagoRooftopActorsDraw,
                                            KiChicagoRooftopActorsPrepare, void *);
/* Only for the runtime's live state produced after this adapter's reset. */
int ki_chicago_rooftop_compose_live(KiChicagoRooftopAdapter *, uint16_t *, const KiGame *,
                                    KiChicagoRooftopActorsDraw, KiChicagoRooftopActorsPrepare,
                                    void *);
void ki_chicago_rooftop_release_renderers(void);
void ki_chicago_rooftop_capture_monitor(KiChicagoRooftopAdapter *, const KiGame *, const uint16_t *,
                                        bool fall_victim);
void ki_chicago_rooftop_finish_monitor(KiChicagoRooftopAdapter *);
/* Pair around one actual shared game step; end owns pre-HUD feedback even if unpublished. */
int ki_chicago_rooftop_tick_begin(KiChicagoRooftopAdapter *, const KiGame *);
int ki_chicago_rooftop_tick_end(KiChicagoRooftopAdapter *, KiGame *, KiChicagoRooftopActorsDraw,
                                void *);
