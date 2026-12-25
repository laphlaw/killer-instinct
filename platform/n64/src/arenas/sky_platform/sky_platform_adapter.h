#pragma once
#include "runtime/projected_draw.h"
#include "runtime/fall_scene.h"
#include "core/game/game.h"
typedef int (*KiSkyPlatformActorsDraw)(uint16_t *, const KiGame *, unsigned, void *);
typedef void (*KiSkyPlatformConvert)(const uint16_t *, uint16_t *);

enum { KI_SKY_PLATFORM_FALL_PACKET_OFFSET = 62016, KI_SKY_PLATFORM_FALL_PACKET_BYTES = 90080 };

typedef struct {
    KiLayeredScene layered;
    KiCanyonScene canyon;
    KiProjectedMotion motion;
    KiProjectedScene8 scene8;
    KiProjectedScene7 scene7;
    KiProjectedScene6 scene6;
    KiProjectedFlash flash;
} KiSkyPlatformRetained;

typedef struct {
    const uint16_t *palette, *row_start;
    const uint8_t *indices, *overrides;
} KiSkyPlatformFallBackdrop;

typedef struct {
    KiProjectedAsset *asset;
    KiProjectedDrawAsset *graph;
    KiProjectedDrawState *state;
    KiProjectedScene *scene;
    uint16_t *bgr;
    KiFallAsset *fall;
    KiSkyPlatformFallBackdrop fall_backdrop;
    KiProjectedScene9 seed;
    KiProjectedPalette7 palette7;
    uint16_t palette[20][16];
    KiSkyPlatformRetained retained;
    KiSkyPlatformConvert convert, inverse;
    unsigned mode;
    bool fall_pixels_ready;
} KiSkyPlatformAdapter;

/* Sky9 presentation-only adapter; caller owns all allocations/assets. Context and generic scene
 * borrow half. The complete original fall packet occupies half[62016..152096), independent of the
 * interchangeable normal/fall-decode bank. Rebind invalidates callbacks; publish optional
 * synchronous/cache-owning converters only after bind. Constructor/rebind never takes KiGame or
 * advances canonical owners. All four planes, immutable normal bundle/palette and bank decode cache
 * must be8-byte aligned/disjoint. Keep normal bundle until phase switch; packet remains retained in
 * half through every fall draw. Normal rebind/reset must follow actual bank reload after fall/UI
 * overwrites. */
int ki_sky_platform_bind_normal(KiSkyPlatformAdapter *, void *image, size_t, void *interpolated,
                                size_t, void *half, size_t, void *references, size_t,
                                const uint8_t *bundle, size_t, const uint8_t *palette, size_t);
/* Fall bind accepts only normal mode and the exact retained half packet.
 * Caller must observe canonical disabled fall and relinquish normal draw use
 * before overwriting bank with the decoded cache. Failure invalidates mode. */
int ki_sky_platform_bind_fall(KiSkyPlatformAdapter *, KiFallAsset *, const void *packet, size_t);
/* Borrow the indexed backdrop already decoded into the resident arena bank. */
bool ki_sky_platform_bind_fall_backdrop(KiSkyPlatformAdapter *, const void *data, size_t bytes);
int ki_sky_platform_reset(KiSkyPlatformAdapter *, KiGame *, unsigned, unsigned, unsigned);
/* Normal roots0..2 ->RGBA actors; fall background ->BGR victim ->overlay ->RGBA.
 * Draw never advances canonical owners. Caller retains later HUD/finish work. */
int ki_sky_platform_compose(KiSkyPlatformAdapter *, uint16_t *, const KiGame *,
                            KiSkyPlatformActorsDraw, void *);
