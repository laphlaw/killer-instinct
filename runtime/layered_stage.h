#ifndef KI_MAC_LAYERED_STAGE_H
#define KI_MAC_LAYERED_STAGE_H
#include <stddef.h>
#include <stdint.h>
#include "core/render/layered_projection.h"
#include "core/render/layered_scene.h"
#include "core/render/canyon_geometry.h"

/* Original source color words (low5 red), converted only at host composition.
 * Source bundle pointers are normalized here; no emulated RAM/CPU dependency. */
typedef struct {
    const uint8_t *bundle;
    size_t bytes;
    int16_t fields[16];
    const uint16_t *glow_palette; /* Original effect palette2,32 entries. */
} KiLayeredAsset;

typedef struct {
    unsigned original_stage, mode;
    float origin_depth;
    uint16_t glow_palette[32];
    KiLayeredObject objects[4];
    KiLayeredCloud clouds[6];
} KiLayeredInitial;

/* Caller owns the immutable container and initial values for asset lifetime.
 * These are boot values; match resets must preserve persistent scene objects. */
int ki_layered_asset_open(KiLayeredAsset *, KiLayeredInitial *, const uint8_t *, size_t);
/* Original float operation order is significant; compile without contraction. */
void ki_layered_camera_reset(KiLayeredCamera *);
void ki_layered_camera_tick(KiLayeredCameraRig *, const KiLayeredCameraInput *);
void ki_layered_mesh_reset(KiLayeredMesh *, float origin_depth);
void ki_layered_mesh_tick(KiLayeredMesh *, unsigned mode, const int32_t actor_x[2],
                          const int32_t airborne[2]);
void ki_layered_project(const KiLayeredCamera *, const float vertex[45][3],
                        int32_t projected[45][3]);
/* Advance after saving the pre-update presentation values. Pure draw APIs below
 * consume that snapshot, preserving original draw-then-update semantics. */
void ki_layered_advance_objects(KiLayeredObject *, unsigned count);
void ki_layered_advance_clouds(KiLayeredCloud *, unsigned count, unsigned graphics_disable);

void ki_layered_advance_sky(KiLayeredView *, const KiLayeredAsset *, unsigned graphics_disable);
void ki_layered_sky(uint16_t pixels[76800], const KiLayeredAsset *, const KiLayeredView *);
void ki_layered_edge(uint16_t pixels[76800], const KiLayeredAsset *, const KiLayeredView *);
void ki_layered_blend(uint16_t pixels[76800], const KiLayeredAsset *, const KiLayeredView *);
void ki_layered_panorama(uint16_t pixels[76800], const KiLayeredAsset *, const KiLayeredView *);
void ki_layered_objects(uint16_t pixels[76800], const KiLayeredAsset *, const KiLayeredObject *,
                        unsigned count, int vertical_offset);
void ki_layered_clouds(uint16_t pixels[76800], const KiLayeredAsset *, const KiLayeredCloud *,
                       unsigned count);
/* Original projected q16 x/y and q21 scale, before renderer quantization. */
void ki_layered_foreground(uint16_t pixels[76800], const KiLayeredAsset *,
                           const int32_t points[44][3], int front);
/* Canyon mode2 geometry only; pure draw of four actors/first paired vertex. */
void ki_layered_canyon_geometry(uint16_t pixels[76800], const KiLayeredAsset *,
                                const KiCanyonGeometry *);

/* Borrowed-workspace alternatives to the three overlay routines above. Inputs
 * retain the resident APIs' contracts. Scratch must contain at least this many
 * uint16_t words, be disjoint from all immutable inputs, and remain valid for
 * the call. Null, misaligned, undersized or overlapping pixel/scratch spans
 * return0 before any writes; success returns1. Only the first76800 scratch words
 * may change. Neither the asset nor presentation state is modified. */
enum { KI_LAYERED_FRAME_PIXELS = 76800 };

int ki_layered_clouds_scratch(uint16_t pixels[76800], const KiLayeredAsset *,
                              const KiLayeredCloud *, unsigned count, uint16_t *scratch,
                              size_t scratch_words);
int ki_layered_foreground_scratch(uint16_t pixels[76800], const KiLayeredAsset *,
                                  const int32_t points[44][3], int front, uint16_t *scratch,
                                  size_t scratch_words);
int ki_layered_canyon_geometry_scratch(uint16_t pixels[76800], const KiLayeredAsset *,
                                       const KiCanyonGeometry *, uint16_t *scratch,
                                       size_t scratch_words);
#endif
