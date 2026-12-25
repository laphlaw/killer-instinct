#pragma once
#include "runtime/projected_draw.h"
#include "runtime/fall_scene.h"
#include "core/game/game.h"
typedef int (*KiCastleRooftopActorsDraw)(uint16_t *, const KiGame *, unsigned, void *);
typedef void (*KiCastleRooftopActorsPrepare)(uint16_t *, const KiGame *, void *);
typedef void (*KiCastleRooftopConvert)(const uint16_t *, uint16_t *);

/* Canonical inactive owners saved in caller-owned context, never on stack. */
typedef struct {
    KiLayeredScene layered;
    KiCanyonScene canyon;
    KiProjectedMotion motion;
    KiProjectedScene9 scene9;
    KiProjectedScene8 scene8;
    KiProjectedScene7 scene7;
    KiProjectedFlash flash;
} KiCastleRooftopRetained;

typedef struct {
    KiProjectedAsset *asset;
    KiProjectedDrawAsset *graph;
    KiProjectedDrawState *state;
    KiProjectedMaterials *materials;
    KiProjectedScene *scene;
    uint16_t *bgr;
    KiFallAsset *fall;
    KiProjectedScene6 seed;
    KiProjectedScreen6Asset screen;
    KiProjectedWorld8Asset world;
    KiProjectedSpriteAsset sprites[4];
    KiProjectedPalette7 palette7;
    uint16_t palette[20][64];
    KiCastleRooftopRetained retained;
    KiCastleRooftopConvert convert, inverse; /* Optional synchronous exact device paths. */
    unsigned ready;
    const uint16_t *fast_panorama;
} KiCastleRooftopAdapter;

/* Borrow four separate cached CPU planes: image153600, graph/state151604,
 * materials/scene143372, parsedasset>=sizeof(KiProjectedAsset). All bases must
 * be8-byte aligned and disjoint from context, immutable inputs and each other.
 * Normal523264-byte bundle remains stable. Palette3104bytes is copied at bind.
 * Bind invalidates previous attachment/callbacks; publish callbacks afterward.
 * No canonical owner advances in bind. */
int ki_castle_rooftop_bind(KiCastleRooftopAdapter *, void *, size_t, void *, size_t, void *, size_t,
                           void *, size_t, const uint8_t *, size_t, const uint8_t *, size_t);
/* Retain full118752-byte packet and sizeof(*cache) decoded owner; neither may
 * alias context/planes/bundle or each other. Failure clears old attachment. */
int ki_castle_rooftop_attach_fall(KiCastleRooftopAdapter *, KiFallAsset *, const void *, size_t);
/* UI overwrite requires reload/rebind/fallattach BEFORE reset. Preserves
 * inactive owners/persistent motion before Castle Rooftop bootstrap and seed init. */
int ki_castle_rooftop_reset(KiCastleRooftopAdapter *, KiGame *, unsigned, unsigned, unsigned);
/* Display rendering can replace every pixel without reading its old frame. */
bool ki_castle_rooftop_full_redraw(const KiCastleRooftopAdapter *, const KiGame *);
/* Mixed nine-slot actor/world order, lightning10 white bypass, or full fall.
 * Actors callback receives BGR; native caller publishes dirty CPU BGR before
 * an actor implementation invalidates the same canvas. HUD/ready follow this
 * call; original Castle Rooftop bypasses final right-strip cleanup. Draw never ticks. */
int ki_castle_rooftop_compose(KiCastleRooftopAdapter *, uint16_t *, const KiGame *,
                              KiCastleRooftopActorsDraw, KiCastleRooftopActorsPrepare, void *);
