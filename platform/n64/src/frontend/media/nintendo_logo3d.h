#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <surface.h>

/* Real-time tiny3d recreation of attract scene 76 (Nintendo presents).
 * Poses, colors and reflection offsets are keyed to the 210 source pictures,
 * so callers pass the same 0-based picture index the movie path would show. */
enum { KI_LOGO3D_FRAMES = 210 };

/* Look settings. Defaults come from the generated data and the fitted bloom;
 * the Ares test ROM edits them live from its debug menu. */
typedef struct {
    uint8_t ambient[3], key[3];         /* light colours */
    uint8_t glow_near[3], glow_wide[3]; /* 80x60 and 40x30 bloom layers */
    float reflect_s0, reflect_t0;       /* reflection map centre, texels */
    float reflect_size;                 /* map repeats across the sphere */
    uint8_t bloom;                      /* retired; always 0 */
    float bloom_amount;                 /* master scale on both glow layers */
    float reflect_strength;             /* 0 flat chrome tint .. 1 full sky */
    float drift_s, drift_t;             /* reflection slide, texels/picture */
    float key_azimuth, key_elevation;   /* key light direction, degrees */
    float presents_gain;                /* PRESENTS colour multiplier */
} KiLogo3dTune;

extern KiLogo3dTune ki_logo3d_tune;
extern const KiLogo3dTune ki_logo3d_tune_defaults;

void ki_n64_logo3d_draw(surface_t *target, unsigned picture);
void ki_n64_logo3d_release(void);
