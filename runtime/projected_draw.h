#ifndef KI_MAC_PROJECTED_DRAW_H
#define KI_MAC_PROJECTED_DRAW_H
#include "projected_stage.h"
#include "core/render/projected_screen.h"
#include "core/render/projected_world.h"
#define KI_PROJECTED_DRAW_ITEMS 512
#define KI_PROJECTED_DRAW_LINKS 2048

typedef struct {
    uint32_t offset, kind, first, count, leaf_kind, anchor;
    float plane[3];
} KiProjectedDrawNode;

typedef struct {
    float plane[4];
    uint32_t first, count, two_sided;
} KiProjectedDrawGroup;

typedef struct {
    uint32_t offset, kind, flags, point[4], edge[4];
    int32_t palette, shade[4], uv[4][2];
    uint32_t gate, stride;
} KiProjectedDrawPrimitive;

typedef struct {
    uint32_t point[2], references;
} KiProjectedDrawEdge;

typedef struct {
    const KiProjectedAsset *source;
    unsigned node_count, group_count, primitive_count, edge_count, link_count, group_link_count;
    uint32_t root[4];
    KiProjectedDrawNode node[KI_PROJECTED_DRAW_ITEMS];
    KiProjectedDrawGroup group[KI_PROJECTED_DRAW_ITEMS];
    KiProjectedDrawPrimitive primitive[KI_PROJECTED_DRAW_ITEMS];
    KiProjectedDrawEdge edge[KI_PROJECTED_DRAW_LINKS];
    uint32_t link[KI_PROJECTED_DRAW_LINKS], group_link[KI_PROJECTED_DRAW_LINKS];
} KiProjectedDrawAsset;

/* Native owned counters/order: source addresses are confined to asset decoding.
 * Copyable state; no globals or pointers are stored in it. */
typedef struct {
    uint32_t visits[KI_PROJECTED_DRAW_LINKS], filled[KI_PROJECTED_DRAW_LINKS];
    uint32_t order[KI_PROJECTED_DRAW_LINKS];
    uint32_t edge_mode;
} KiProjectedDrawState;

/* Original graphics-bank palette neighborhood, then source13f90 constructor
 * colors/guards. Native immutable material data, not emulated mutable RAM. */
#define KI_PROJECTED_PALETTE7_PREFIX_WORDS 32
#define KI_PROJECTED_PALETTE7_WORDS (1280 + KI_PROJECTED_PALETTE7_PREFIX_WORDS)

typedef struct {
    uint16_t colors[KI_PROJECTED_PALETTE7_WORDS], pulse[256];
} KiProjectedPalette7;

int ki_projected_palette7_open(KiProjectedPalette7 *, const uint8_t *, size_t);

typedef struct {
    float origin[3];
    const uint16_t (*palette)[16];
    unsigned palette_count, clip_mode;
    /* Zero/NULL preserve16word rows. Wider rows declare each source palette
     * size explicitly; shade interpolation never reads beyond that count. */
    unsigned palette_stride;
    const unsigned *palette_sizes;
    const KiProjectedPalette7 *palette7;
    unsigned palette7_phase;
} KiProjectedDrawView;

typedef struct {
    unsigned groups, primitives, triangles, triangle_writes, edges, edge_writes;
} KiProjectedDrawStats;

/* Source runtime6 immutable64x64 textures. The three filtered banks alias
 * the same native pixels because v1.5d uses identical kernels on LOD0.
 * Caller retains this asset; it is not mutable/canonical game state. */
typedef struct {
    const KiProjectedAsset *source;
    _Alignas(16) uint16_t texture[2][8][4096];
} KiProjectedMaterials;

/* Immutable raw BGR555 bitmap/dither images; descriptors validated for8. */
typedef struct {
    const KiProjectedAsset *source;
    uint32_t background, overlay[4];
} KiProjectedScreen8Asset;

int ki_projected_screen8_open(KiProjectedScreen8Asset *, const KiProjectedAsset *);
int ki_projected_screen8_background(uint16_t pixels[76800], const KiProjectedScreen8Asset *,
                                    const KiProjectedScreen8 *);
int ki_projected_screen8_overlay(uint16_t pixels[76800], const KiProjectedScreen8Asset *,
                                 const KiProjectedScreen8 *, unsigned object);

typedef struct {
    const KiProjectedAsset *source;
    uint32_t background, frame[3], end[3];
} KiProjectedScreen6Asset;

int ki_projected_screen6_open(KiProjectedScreen6Asset *, const KiProjectedAsset *);
int ki_projected_screen6_background(uint16_t pixels[76800], const KiProjectedScreen6Asset *,
                                    const KiProjectedScreen6 *);
int ki_projected_screen6_overlay(uint16_t pixels[76800], const KiProjectedScreen6Asset *,
                                 const KiProjectedScreen6 *);

typedef struct {
    const KiProjectedAsset *source;
    uint32_t background, overlay[4], frame[6][2], end[6][2];
    uint16_t palette[128];
} KiProjectedScreen7Asset;

int ki_projected_screen7_open(KiProjectedScreen7Asset *, const KiProjectedAsset *);
int ki_projected_screen7_feedback_background(uint16_t pixels[76800],
                                             const KiProjectedScreen7Asset *,
                                             const KiProjectedScreen7 *, unsigned frame,
                                             unsigned installed, const uint32_t *feedback,
                                             unsigned feedback_installed);
int ki_projected_screen7_monitor_background(uint16_t pixels[76800], const KiProjectedScreen7Asset *,
                                            const KiProjectedScreen7 *, unsigned frame,
                                            unsigned installed);
int ki_projected_screen7_background(uint16_t pixels[76800], const KiProjectedScreen7Asset *,
                                    const KiProjectedScreen7 *);
int ki_projected_screen7_overlay(uint16_t pixels[76800], const KiProjectedScreen7Asset *,
                                 const KiProjectedScreen7 *, unsigned object);

/* Source19150 immutable animation group/palette, validated original RLE. */
typedef struct {
    const KiProjectedAsset *source;
    uint32_t group, frame[62], end[62];
    uint16_t palette[128];
} KiProjectedWorld8Asset;

int ki_projected_world8_open(KiProjectedWorld8Asset *, const KiProjectedAsset *);
/* Same source19150 slot1 decoder/body/shadow paths, distinct mode1 contracts:
 * 20 usable frames plus an end-marker table word, eight objects, odd animation words and exponent2.
 */
int ki_projected_world6_open(KiProjectedWorld8Asset *, const KiProjectedAsset *);
int ki_projected_world6_draw(uint16_t pixels[76800], const KiProjectedWorld8Asset *,
                             const KiProjectedWorld6 *, const KiProjectedScene *, unsigned object,
                             unsigned shadow);
/* One original body/shadow boundary. Pure draw, no simulation advancement. */
int ki_projected_world8_draw(uint16_t pixels[76800], const KiProjectedWorld8Asset *,
                             const KiProjectedWorld8 *, const KiProjectedScene *, unsigned object,
                             unsigned shadow);
/* The same shadow on an RGBA canvas. */
void ki_projected_world8_shadow_rgba(uint16_t *, const uint8_t *, size_t, const int32_t *, int);

/* Source15a2c leaf1: immutable group/frame/palette plus projected anchor.
 * No animation clock or source-memory pointer is retained. Open one descriptor
 * per graph sprite; graph ordering and scene lifetime remain separate owners. */
typedef struct {
    const KiProjectedAsset *source;
    uint32_t point, multiplier, frame, end;
    uint16_t palette[128];
} KiProjectedSpriteAsset;

int ki_projected_sprite_open(KiProjectedSpriteAsset *, const KiProjectedDrawAsset *, unsigned node);
int ki_projected_sprite_draw(uint16_t pixels[76800], const KiProjectedSpriteAsset *,
                             const KiProjectedScene *);
int ki_projected_materials_open(KiProjectedMaterials *, const KiProjectedAsset *);
/* Graph decoding includes all primitive kinds. Unsupported sprite/actor owners
 * and negative/dynamic solid fills still return0 when drawn. */
int ki_projected_draw_asset_open(KiProjectedDrawAsset *, const KiProjectedAsset *);
/* Sky Platform host contract: one final common-actor leaf, no special scene, and
 * every sorted array has a shared depth anchor (stable order never changes).
 * Only assets satisfying this can regenerate transient counters/order per draw. */
/* Desert Rooftop has one owned eight-slot sorted array, static roots1/2 and the
 * final common actor leaf. Host binds canonical slot order before each draw. */
int ki_projected_draw_actor_tail8(const KiProjectedDrawAsset *);
/* Chicago Rooftop: BSP background roots0..2, four sprite leaves, final actor root3.
 * No sorted arrays. Does not confer world-object/camera lifecycle ownership. */
int ki_projected_draw_actor_tail7(const KiProjectedDrawAsset *);
/* Castle Rooftop root3 contains ordinary/sprite/actor leaves in a nine-slot mixed sort.
 * The callback owns world objects followed by common actors/finishing flash.
 * Stage lightning is separate and applied outside the graph. */
typedef int (*KiProjectedActorDraw)(uint16_t pixels[76800], void *context);
int ki_projected_draw_mixed_actor6(const KiProjectedDrawAsset *);
int ki_projected_draw_static_actor_tail9(const KiProjectedDrawAsset *);
void ki_projected_draw_state_init(KiProjectedDrawState *, const KiProjectedDrawAsset *);
void ki_projected_draw_begin(KiProjectedDrawState *, const KiProjectedDrawAsset *);
/* Mutable stable sort order belongs to the caller's scene lifetime, including
 * preceding tie history. This same helper is called by production graph draw. */
int ki_projected_draw_sort(const KiProjectedDrawAsset *, KiProjectedDrawState *,
                           const KiProjectedScene *, unsigned node);
/* Variant6 mixed ordinary/sprite/actor array. actor_scale is the canonical
 * source16b0c key from raw actor projections, not this frame's scene anchor.
 * Sort only: actor composition and key/scene lifetime are separate owners. */
int ki_projected_draw_sort6(const KiProjectedDrawAsset *, KiProjectedDrawState *,
                            const KiProjectedScene *, unsigned node, int32_t actor_scale);
int ki_projected_draw_root(uint16_t pixels[76800], const KiProjectedDrawAsset *,
                           KiProjectedDrawState *, const KiProjectedScene *,
                           const KiProjectedDrawView *, unsigned root, KiProjectedDrawStats *);
/* Same roots/counters with source-bound immutable materials for variants6–8. */
int ki_projected_draw_root_materials(uint16_t pixels[76800], const KiProjectedDrawAsset *,
                                     KiProjectedDrawState *, const KiProjectedScene *,
                                     const KiProjectedDrawView *, const KiProjectedMaterials *,
                                     unsigned root, KiProjectedDrawStats *);
/* Explicit immutable sprite owners for the Chicago Rooftop background graph. Actor root3
 * still rejects here; its world/ordinary actor renderer is a separate owner. */
int ki_projected_draw_root7(uint16_t pixels[76800], const KiProjectedDrawAsset *,
                            KiProjectedDrawState *, const KiProjectedScene *,
                            const KiProjectedDrawView *, const KiProjectedMaterials *,
                            const KiProjectedSpriteAsset sprites[4], unsigned root,
                            KiProjectedDrawStats *);
/*144a0: nine clipped root1 repeats, retaining the ordinary draw's edge counters.
 * All projection/camera work here is disposable; game tick owns persistent carry. */
int ki_projected_draw_fall7(uint16_t pixels[76800], const KiProjectedDrawAsset *,
                            KiProjectedDrawState *, const KiProjectedScene *,
                            const KiProjectedMotion *, const KiProjectedDrawView *,
                            const KiProjectedMaterials *, const KiProjectedSpriteAsset sprites[4],
                            KiProjectedDrawStats *);
int ki_projected_draw_root6(uint16_t pixels[76800], const KiProjectedDrawAsset *,
                            KiProjectedDrawState *, const KiProjectedScene *,
                            const KiProjectedDrawView *, const KiProjectedMaterials *,
                            const KiProjectedSpriteAsset sprites[4], int32_t actor_scale,
                            KiProjectedActorDraw, void *, unsigned root, KiProjectedDrawStats *);
/* Pure source18948/18994 pixels for a canonical draw level0..10. Level10
 * supplies the white background before common actors;1..9 apply after graph. */
int ki_projected_flash_draw(uint16_t pixels[76800], unsigned level);
/* Original primitive fill boundary, before shared-edge processing. Source graph
 * rendering calls this same dispatcher. Supplied scene/view do not confer lifecycle acceptance. */
int ki_projected_material_fill(uint16_t pixels[76800], const KiProjectedDrawAsset *,
                               const KiProjectedScene *, const KiProjectedDrawView *,
                               const KiProjectedMaterials *, unsigned primitive,
                               KiProjectedDrawStats *);
/* Sky Platform source18acc RLE sky and13f90/18f6c palette9. Frame phase ownership
 * is supplied by simulation; decoding does not advance or reset it. */
int ki_projected_sky_platform_decode(uint16_t pixels[76800], const KiProjectedAsset *,
                                     unsigned frame);
void ki_projected_palette9(uint16_t colors[16]);
void ki_projected_palette7(uint16_t colors[64]);
/* Source155d0 animated shade20: even byte phase into the duplicated64color
 * blue pulse table at88035a64. Phase advancement remains simulation-owned. */
int ki_projected_palette20(uint16_t colors[32], unsigned byte_phase);
/* All source13f90 constructors. Wide palettes0/7 contain64colors; other
 * rows contain15colors plus10last-color guards (remaining native cells zero). */
void ki_projected_palettes8(uint16_t colors[10][64]);
#endif
