#ifndef KI2_PROJECTED_STAGE_H
#define KI2_PROJECTED_STAGE_H
#include <stddef.h>
#include <stdint.h>

/* KI2 L1.4 integer mesh format. This is separate from KI1 projected_stage.
 * Data pointers are immutable offsets, while camera/transformed points belong
 * to the caller. No source addresses, emulator or instruction interpreter is
 * needed during native projection. Material/composition acceptance is separate. */
enum {
    KI2_PROJECTED_VERTICES = 512,
    KI2_PROJECTED_EDGES = 512,
    KI2_PROJECTED_POLYGONS = 256,
    KI2_PROJECTED_POLYGON_EDGES = 8,
    KI2_PROJECTED_COMMANDS = 32,
    KI2_PROJECTED_OBJECTS = 192
};

typedef struct {
    int32_t coordinate[3];
} Ki2ProjectedVertex;

typedef struct {
    uint16_t vertex[2];
} Ki2ProjectedEdge;

typedef struct {
    uint8_t count, orientation[KI2_PROJECTED_POLYGON_EDGES];
    uint16_t edge[KI2_PROJECTED_POLYGON_EDGES];
    int16_t descriptor[6];
    int64_t plane[4];
    uint8_t object_command;
} Ki2ProjectedPolygon;

typedef struct {
    uint16_t polygon, child[3];
} Ki2ProjectedBsp;

typedef struct {
    uint8_t count, owner, object[6];
} Ki2ProjectedCommand;

typedef struct {
    const uint8_t *bundle;
    size_t bytes;
    uint32_t roots[7], settings[8];
    unsigned source_id, vertex_count, edge_count, polygon_count, command_count, object_count;
    Ki2ProjectedVertex vertex[KI2_PROJECTED_VERTICES];
    Ki2ProjectedEdge edge[KI2_PROJECTED_EDGES];
    Ki2ProjectedPolygon polygon[KI2_PROJECTED_POLYGONS];
    Ki2ProjectedBsp bsp[KI2_PROJECTED_POLYGONS];
    Ki2ProjectedCommand command[KI2_PROJECTED_COMMANDS];
    uint32_t object[KI2_PROJECTED_OBJECTS][9];
    uint8_t pass_count[3], pass[3][KI2_PROJECTED_COMMANDS];
} Ki2ProjectedAsset;

typedef struct {
    int32_t x, y, z, sine, cosine, yaw, pitch;
} Ki2ProjectedCamera;

typedef struct {
    int64_t x, y, z;
    int32_t screen_x, screen_y;
    uint8_t behind;
} Ki2ProjectedPoint;

typedef struct {
    unsigned polygon;
    uint8_t front;
} Ki2ProjectedVisit;

typedef struct {
    uint16_t point[2];
    int8_t status, near_status;
    int16_t x0, y0, x1, y1, original_y0, original_y1;
    int32_t slope;
} Ki2ProjectedEdgeState;

typedef struct {
    unsigned point_count;
    Ki2ProjectedPoint point[KI2_PROJECTED_VERTICES + KI2_PROJECTED_EDGES];
    Ki2ProjectedEdgeState edge[KI2_PROJECTED_EDGES];
} Ki2ProjectedGeometry;

typedef struct {
    int16_t minimum_y, maximum_y, x[240];
} Ki2ProjectedBoundary;

typedef struct {
    Ki2ProjectedBoundary side[2];
    int16_t minimum_x, maximum_x;
    unsigned active_edges, visible_edges;
} Ki2ProjectedSpans;

/* Source1c5a4 background owners. Advance these at the source update boundary,
 * never as a side effect of sparse drawing. target_x is the original integer
 * target887feae4, distance the camera's original Q8 distance887f568c. */
typedef struct {
    int32_t scroll_counter, target_x, distance;
    uint16_t movie_phase;
} Ki2ProjectedBackdrop;

typedef struct {
    int32_t x, z, dx, dz;
    uint32_t mip;
} Ki2ProjectedFloorRow;

typedef struct {
    Ki2ProjectedFloorRow row[119];
    int32_t height;
} Ki2ProjectedFloorTable;

typedef struct {
    void *context;
    int (*actors)(uint16_t pixels[76800], void *context);
    int (*objects)(uint16_t pixels[76800], unsigned command, void *context);
} Ki2ProjectedCallbacks;

int ki2_projected_open(Ki2ProjectedAsset *, const uint8_t *, size_t, unsigned source_id);
/* Source1d0ec and1d048; no near-edge clipping or material drawing is implied. */
int ki2_projected_project(const Ki2ProjectedAsset *, const Ki2ProjectedCamera *,
                          Ki2ProjectedPoint[KI2_PROJECTED_VERTICES]);
/* Source1d1c0/1d36c: near and viewport clipping for the shared edge records. */
int ki2_projected_prepare(const Ki2ProjectedAsset *, const Ki2ProjectedCamera *,
                          Ki2ProjectedGeometry *);
/* Source1d61c span construction for a front-facing polygon. This is distinct
 * from texture/material sampling and preserves shared-edge quantization. */
int ki2_projected_spans(const Ki2ProjectedAsset *, const Ki2ProjectedGeometry *, unsigned polygon,
                        Ki2ProjectedSpans *);
/* Original resets the two headers but retains row values between polygons. */
int ki2_projected_spans_continue(const Ki2ProjectedAsset *, const Ki2ProjectedGeometry *,
                                 unsigned polygon, Ki2ProjectedSpans *);
int ki2_projected_solid(uint16_t pixels[76800], const Ki2ProjectedSpans *, uint16_t color);
/* Source1e728 explicitly consumes a carry register before its first row.
 * Keep that constructor input visible until host camera lifecycle is qualified. */
int ki2_projected_floor_table(Ki2ProjectedFloorTable *, const Ki2ProjectedCamera *, int32_t height,
                              int64_t carry, int64_t *next_carry);
int ki2_projected_floor(uint16_t pixels[76800], const Ki2ProjectedAsset *,
                        const Ki2ProjectedCamera *, unsigned polygon, const Ki2ProjectedSpans *,
                        const Ki2ProjectedFloorTable *);

typedef struct {
    int32_t column[321][3], prefix[3];
    unsigned prefix_valid;
} Ki2ProjectedWallWorkspace;

int ki2_projected_wall_continue(uint16_t pixels[76800], const Ki2ProjectedAsset *,
                                const Ki2ProjectedCamera *, const Ki2ProjectedGeometry *,
                                unsigned polygon, const Ki2ProjectedSpans *,
                                Ki2ProjectedWallWorkspace *);
int ki2_projected_wall(uint16_t pixels[76800], const Ki2ProjectedAsset *,
                       const Ki2ProjectedCamera *, const Ki2ProjectedGeometry *, unsigned polygon,
                       const Ki2ProjectedSpans *);
/* Shared-edge antialias pass1eb48. Source neighbor reads are linear pixel
 * addresses; an unavailable outside-frame neighbor rejects instead of clamps. */
int ki2_projected_edge(uint16_t pixels[76800], const Ki2ProjectedEdgeState *, unsigned orientation);
/* Exact owner order for native composition: before-pass, BSP materials and
 * owned objects/shared edges, actor leaf or final actor pass. Missing required
 * object callbacks reject; they are never silently omitted. Camera/object
 * simulation advancement is the caller's separate owned-state responsibility. */
int ki2_projected_mesh(uint16_t pixels[76800], const Ki2ProjectedAsset *,
                       const Ki2ProjectedCamera *, const Ki2ProjectedGeometry *,
                       const Ki2ProjectedFloorTable floor[3], const Ki2ProjectedCallbacks *);

typedef struct {
    uint16_t following;
    unsigned valid;
} Ki2ProjectedFrameGuard;

/* Following word from the same retained original framebuffer, if a previous
 * composition produced it. Unknown values remain invalid; no edge clamp. */
int ki2_projected_mesh_memory(uint16_t pixels[76800], const Ki2ProjectedAsset *,
                              const Ki2ProjectedCamera *, const Ki2ProjectedGeometry *,
                              const Ki2ProjectedFloorTable floor[3], const Ki2ProjectedCallbacks *,
                              Ki2ProjectedFrameGuard *, int32_t wall_prefix[3]);
int ki2_projected_bsp_memory(uint16_t pixels[76800], const Ki2ProjectedAsset *,
                             const Ki2ProjectedCamera *, const Ki2ProjectedGeometry *,
                             const Ki2ProjectedFloorTable floor[3], const Ki2ProjectedCallbacks *,
                             Ki2ProjectedSpans *, Ki2ProjectedFrameGuard *, int32_t wall_prefix[3]);
int ki2_projected_mesh_retained(uint16_t pixels[76800], const Ki2ProjectedAsset *,
                                const Ki2ProjectedCamera *, const Ki2ProjectedGeometry *,
                                const Ki2ProjectedFloorTable floor[3],
                                const Ki2ProjectedCallbacks *, Ki2ProjectedFrameGuard *);
int ki2_projected_mesh_seeded(uint16_t pixels[76800], const Ki2ProjectedAsset *,
                              const Ki2ProjectedCamera *, const Ki2ProjectedGeometry *,
                              const Ki2ProjectedFloorTable floor[3], const Ki2ProjectedCallbacks *,
                              Ki2ProjectedSpans *boundary_carry);
/* Exact source1cb0c boundary excludes initial FF pass and caller fallback
 * FE/actors/FD; full mesh includes those caller-owned passes. */
int ki2_projected_bsp_retained(uint16_t pixels[76800], const Ki2ProjectedAsset *,
                               const Ki2ProjectedCamera *, const Ki2ProjectedGeometry *,
                               const Ki2ProjectedFloorTable floor[3], const Ki2ProjectedCallbacks *,
                               Ki2ProjectedSpans *, Ki2ProjectedFrameGuard *);
int ki2_projected_bsp_seeded(uint16_t pixels[76800], const Ki2ProjectedAsset *,
                             const Ki2ProjectedCamera *, const Ki2ProjectedGeometry *,
                             const Ki2ProjectedFloorTable floor[3], const Ki2ProjectedCallbacks *,
                             Ki2ProjectedSpans *);
/* Source1cb0c painter order, preserving both polygon-side visits. A material
 * owner may cull a back-side visit; no generic triangulation is substituted. */
int ki2_projected_order(const Ki2ProjectedAsset *, const Ki2ProjectedCamera *, Ki2ProjectedVisit *,
                        size_t capacity, size_t *count);
void ki2_projected_backdrop_advance(const Ki2ProjectedAsset *, Ki2ProjectedBackdrop *);
int ki2_projected_background(uint16_t pixels[76800], const Ki2ProjectedAsset *,
                             const Ki2ProjectedCamera *, const Ki2ProjectedBackdrop *);
#endif
