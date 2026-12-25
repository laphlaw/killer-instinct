#pragma once
#include "platform/n64/src/arenas/coliseum/coliseum_adapter.h"

extern bool ki_n64_canyon_anchors_rdp;
extern bool ki_n64_canyon_deck_rdp;
extern bool ki_n64_canyon_deck_tile_fit;
extern bool ki_n64_canyon_horizon_rdp;
extern bool ki_n64_canyon_rock_half;
extern bool ki_n64_canyon_ground_shadows;

void ki_n64_canyon_direct_prepare(KiColiseumAdapter *, void *workspace, size_t bytes);
void ki_n64_canyon_direct_release(void);
bool ki_n64_canyon_direct_compose(KiColiseumAdapter *, uint16_t *pixels, const KiGame *);
extern bool ki_n64_coliseum_rdp;
bool ki_n64_coliseum_sky_bgr(uint16_t *, const KiLayeredAsset *, const KiLayeredView *);
void ki_n64_coliseum_direct_prepare(KiColiseumAdapter *, void *workspace, size_t bytes);
void ki_n64_coliseum_body_scope(bool active);
void ki_n64_coliseum_after_rdp_submit(void (*work)(void));
void ki_n64_layered_clear_hud_target(void);
bool ki_n64_layered_hud_matches(const void *pixels);
bool ki_n64_coliseum_direct_compose(KiColiseumAdapter *, uint16_t *pixels, const KiGame *);
int ki_n64_canyon_draw_back(uint16_t *, const KiLayeredAsset *, const int32_t[44][3], uint16_t *,
                            size_t, unsigned layers);

void ki_n64_canyon_rgba_bind(const uint8_t *bundle);
bool ki_n64_canyon_rgba_foreground(uint16_t *, const KiLayeredAsset *, const int32_t[44][3],
                                   int front, unsigned layers, unsigned quality);
void ki_n64_canyon_rgba_geometry(uint16_t *, const KiLayeredAsset *, const KiCanyonGeometry *,
                                 unsigned quality);
void ki_n64_coliseum_rgba_clouds(uint16_t *, const KiLayeredAsset *, const KiLayeredCloud *,
                                 unsigned count);
