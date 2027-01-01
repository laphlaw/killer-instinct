#ifndef KI_MAC_PROJECTED_STAGE_H
#define KI_MAC_PROJECTED_STAGE_H
#include <stddef.h>
#include <stdint.h>
#include "core/render/layered_projection.h"
#include "core/render/projected_scene.h"

/* Runtime6 source bundles. Header/graph recovery only: renderer, animation,
 * camera lifecycle and game-owned checkpoint integration remain pending.
 * Immutable source addresses are decoded into bundle offsets/point indices;
 * no original CPU or emulated memory is used by these native components. */
#define KI_PROJECTED_POINTS 512
#define KI_PROJECTED_INDICES 2048

typedef struct {
    uint32_t offset, point;
} KiProjectedIndex;

typedef struct {
    const uint8_t *bundle;
    size_t bytes;
    uint32_t root[18];
    unsigned original_stage, back_count, front_count, point_count;
    unsigned node_count, leaf_count, primitive_count, index_count;
    KiProjectedIndex index[KI_PROJECTED_INDICES];
} KiProjectedAsset;

typedef struct {
    float world[KI_PROJECTED_POINTS][3];
    int32_t projected[KI_PROJECTED_POINTS][3];
    unsigned point_count;
} KiProjectedScene;

/* Caller retains bundle for the asset lifetime. Open rejects malformed data;
 * a failed result must not be consumed. Source data is never mutated. */
int ki_projected_asset_open(KiProjectedAsset *, const uint8_t *, size_t, unsigned original_stage);
/* Return the four back roots in painter order, or zero on invalid input. */
int ki_projected_root_order(const KiProjectedAsset *, float height, unsigned order[4]);
/* Boot templates, not an accepted original match-reset lifecycle yet. */
void ki_projected_scene_init(KiProjectedScene *, const KiProjectedAsset *);
/* Original immutable Desert Rooftop constructor plus source19c3c object writes.
 * Does not claim entrance-camera or whole-match timing acceptance. */
/* Original mode0 Chicago Rooftop immutable static points and screen constructor. */
/* Mode1 Castle Rooftop immutable descriptors plus source19c3c object reset writes. */
int ki_projected_scene6_boot(KiProjectedScene6 *, const KiProjectedAsset *);
int ki_projected_scene7_boot(KiProjectedScene7 *, const KiProjectedAsset *);
int ki_projected_scene8_boot(KiProjectedScene8 *, const KiProjectedAsset *);
void ki_projected_scene_project(KiProjectedScene *, const KiLayeredCamera *);
#endif
