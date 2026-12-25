#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "core/render/projected_raster.h"
#include "core/render/projected_texture.h"
#include "runtime/projected_stage.h"
#include "runtime/projected_draw.h"

typedef enum {
    KI_SKY_PLATFORM_IMAGE,
    KI_SKY_PLATFORM_GEOMETRY,
    KI_SKY_PLATFORM_SMOOTHING,
    KI_SKY_PLATFORM_FALL_BACKGROUND,
    KI_SKY_PLATFORM_FALL_OVERLAY,
    KI_SKY_PLATFORM_LAYER_COUNT
} KiSkyPlatformLayer;

extern unsigned ki_sky_platform_layers;

static inline bool ki_sky_platform_layer(KiSkyPlatformLayer layer) {
    return ki_sky_platform_layers & (1u << layer);
}

bool ki_projected_rdp_enabled(void);
bool ki_projected_rdp_toggle(void);
void ki_projected_rdp_begin(uint16_t *pixels, bool rgba);
void ki_projected_rdp_begin_bgr(uint16_t *pixels, unsigned stage);

enum { KI_DESERT_ROOFTOP_MATERIAL_SIZE = 32, KI_DESERT_ROOFTOP_MATERIAL_TEXELS = 32 * 32 };

enum {
    KI_DESERT_ROOFTOP_WALL_TILE = 16,
    KI_DESERT_ROOFTOP_SHAPED_CORNER_TILE = 18,
    KI_DESERT_ROOFTOP_SHAPED_LEFT_TILE,
    KI_DESERT_ROOFTOP_SHAPED_RIGHT_TILE,
    KI_DESERT_ROOFTOP_SHAPED_ROOF_TILE,
    KI_DESERT_ROOFTOP_WALL_STONE_TILE,
    KI_DESERT_ROOFTOP_CORNER_STONE_TILE,
    KI_DESERT_ROOFTOP_TILE_COUNT
};

void ki_desert_rooftop_rdp_begin(uint16_t *pixels, const uint16_t *materials, const uint16_t *tiles,
                                 bool target_attached);
void ki_desert_rooftop_rdp_resume(void);
void ki_desert_rooftop_rdp_after_submit(void (*work)(void));
bool ki_desert_rooftop_rdp_texture(uint16_t *pixels, unsigned bank, unsigned slot,
                                   const KiTexturedVertex vertices[3]);
bool ki_desert_rooftop_rdp_solid(uint16_t *pixels, uint16_t color,
                                 const KiShadedVertex vertices[3]);
bool ki_desert_rooftop_rdp_floor(uint16_t *pixels, const KiLayeredCamera *camera);
bool ki_desert_rooftop_rdp_walls(uint16_t *pixels, const KiLayeredCamera *camera, bool shaped);
void ki_rooftop_rdp_draw(uint16_t *pixels, const KiLayeredCamera *camera,
                         const KiProjectedMaterials *materials, const KiProjectedPalette7 *palette7,
                         unsigned stage, unsigned tick, bool rgba);
void ki_castle_rooftop_rdp_draw_attached(uint16_t *pixels, const KiLayeredCamera *camera,
                                         const KiProjectedMaterials *materials,
                                         const KiProjectedPalette7 *palette7, unsigned tick);
void ki_castle_rooftop_release_roof_block(void);
void ki_rooftop_prepare_panorama(uint16_t *dest, const uint8_t *source, unsigned rows);
void ki_rooftop_panorama(uint16_t *pixels, const uint16_t *source, unsigned rows,
                         const uint8_t *raw, int top, int split, int bottom, const int32_t pan[2]);
const uint16_t *ki_desert_rooftop_rdp_texture_fallback(uint16_t *pixels, const uint16_t *original,
                                                       unsigned bank, unsigned slot);
bool ki_projected_rdp_cpu_barrier(unsigned *edge_writes);
bool ki_projected_rdp_begin_indexed(uint16_t *pixels, const KiProjectedAsset *asset,
                                    unsigned frame);

typedef enum {
    KI_SKY_PLATFORM_GEOMETRY_ORIGINAL,
    KI_SKY_PLATFORM_GEOMETRY_OBSERVE,
    KI_SKY_PLATFORM_GEOMETRY_REPLAY,
    KI_SKY_PLATFORM_GEOMETRY_RECORD,
} KiSkyPlatformGeometryPath;

KiSkyPlatformGeometryPath
ki_sky_platform_geometry_begin(const KiProjectedAsset *owner,
                               const int32_t points[KI_SKY_PLATFORM_POINTS][3],
                               const float origin[3]);
void ki_sky_platform_geometry_end(KiSkyPlatformGeometryPath path, bool drawn);
void ki_sky_platform_geometry_release(void);
void ki_projected_rdp_flush(void);
bool ki_projected_rdp_end(unsigned tick, unsigned *edge_writes);
int ki_projected_rdp_edge(uint16_t *pixels, const int32_t points[][3], unsigned first,
                          unsigned second, unsigned *edge_writes);
bool ki_projected_rdp_triangle(uint16_t *pixels, const uint16_t *palette, unsigned colors,
                               int first, unsigned slot, const KiShadedVertex vertices[3]);
uint16_t ki_projected_rdp_fallback_color(uint16_t *pixels, uint16_t color);
const uint16_t *ki_projected_rdp_fallback_palette(uint16_t *pixels, const uint16_t *palette,
                                                  unsigned colors);

void ki_chicago_rooftop_rdp_end_with_audio(void);
