#pragma once
#include "runtime/projected_draw.h"
#include "runtime/fall_scene.h"
#include "core/game/game.h"

/* Sunset8 only. All allocations/assets belong to the caller. These native
 * presentation pointers never enter KiGame or its checkpoint schema. */
typedef int (*KiProjectedActorsDraw)(uint16_t *, const KiGame *, unsigned bgr, void *);
typedef void (*KiProjectedConvert)(const uint16_t *, uint16_t *);

typedef struct {
    uint16_t offset;
    uint8_t pitch, rows;
} KiDesertRooftopFlyingTexture;

typedef struct {
    KiLayeredScene layered;
    KiCanyonScene canyon;
    KiProjectedMotion motion;
    KiProjectedScene9 scene9;
    KiProjectedScene7 scene7;
    KiProjectedScene6 scene6;
    KiProjectedFlash flash;
} KiProjectedRetained;

typedef struct {
    KiFallAsset *fall;
    KiProjectedAsset *asset;
    KiProjectedDrawAsset *graph;
    KiProjectedDrawState *state;
    KiProjectedMaterials *materials;
    KiProjectedScene *scene;
    uint16_t *bgr;
    KiProjectedScene8 seed;
    KiProjectedScreen8Asset screen;
    KiProjectedWorld8Asset world;
    KiProjectedPalette7 palette7;
    uint16_t palette[20][64];
    KiProjectedRetained retained;
    /* Optional exact full-frame device paths. NULL uses the shared CPU map.
     * Device callbacks must complete synchronously and handle cache ownership. */
    KiProjectedConvert convert, inverse;
    uint32_t binding;
    const uint16_t *panorama_rgba;
    const uint64_t *screen_effects_bgr;
    uint16_t screen_effect_bounds[4][51];
    const uint16_t *materials_rgba;
    const uint16_t *tile_materials;
    uint8_t flying_shapes[62];
    KiDesertRooftopFlyingTexture flying_textures[62];
    const uint8_t *flying_pixels;
    _Alignas(16) uint16_t flying_palette[136];
} KiProjectedAdapter;

/* All four cached CPU planes must be8-byte aligned, disjoint from each other,
 * this context and immutable inputs. image holds153600bytes; graph/state borrow
 * interpolated, materials/generic scene borrow half, parsed asset borrows refs.
 * Retain normal bundle/palette data until constructors finish; retain bundle
 * afterward. Rebind invalidates prior fall/callbacks. Publish callbacks AFTER
 * successful bind. No canonical owner advances here. */
int ki_projected_bind8(KiProjectedAdapter *, void *image, size_t image_bytes, void *interpolated,
                       size_t interpolated_bytes, void *half, size_t half_bytes, void *references,
                       size_t references_bytes, const uint8_t *bundle, size_t bytes,
                       const uint8_t *palette, size_t palette_bytes);
/* Retain complete unchanged packet and contiguous decoded cache until unbind.
 * cache must not alias context, planes or packet; its size is sizeof(*cache). */
int ki_projected_attach_fall(KiProjectedAdapter *, KiFallAsset *, const void *, size_t);

enum {
    KI_DESERT_ROOFTOP_PANORAMA_WIDTH = 960,
    KI_DESERT_ROOFTOP_PANORAMA_HEIGHT = 240,
    KI_DESERT_ROOFTOP_PANORAMA_BYTES =
        KI_DESERT_ROOFTOP_PANORAMA_WIDTH * KI_DESERT_ROOFTOP_PANORAMA_HEIGHT * 2,
    KI_DESERT_ROOFTOP_EFFECT_ROWS = 51,
    KI_DESERT_ROOFTOP_EFFECT_GROUPS = 80,
    KI_DESERT_ROOFTOP_EFFECT_PHASES = 4,
    KI_DESERT_ROOFTOP_EFFECT_BYTES = KI_DESERT_ROOFTOP_EFFECT_ROWS *
                                     KI_DESERT_ROOFTOP_EFFECT_GROUPS *
                                     KI_DESERT_ROOFTOP_EFFECT_PHASES * sizeof(uint64_t),
    KI_DESERT_ROOFTOP_FLYING_BYTES = 49152
};

void ki_desert_rooftop_prepare_panorama(KiProjectedAdapter *, uint16_t *);
void ki_desert_rooftop_prepare_screen_effects(KiProjectedAdapter *, uint64_t *);
void ki_desert_rooftop_prepare_materials(KiProjectedAdapter *, uint16_t *);
void ki_desert_rooftop_prepare_flying(KiProjectedAdapter *, uint8_t *);
/* Must follow actual normal bank/workspace/context rebind after UI overwrite.
 * Preserves canonical inactive scenes and persistent motion before bootstrap. */
int ki_projected_reset(KiProjectedAdapter *, KiGame *, unsigned p1, unsigned p2, unsigned cpu);
/* Normal background/roots/world ->RGBA actors; disabled fall background ->BGR
 * victim callback ->overlay ->RGBA. Callers retain HUD/final column clearing.
 * Draw never advances canonical owners; missing fall attachment rejects. */
bool ki_desert_rooftop_full_redraw(const KiProjectedAdapter *, const KiGame *);
int ki_projected_compose(KiProjectedAdapter *, uint16_t *, const KiGame *, KiProjectedActorsDraw,
                         void *);
