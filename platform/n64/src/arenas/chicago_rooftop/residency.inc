#include "chicago_rooftop_painter.h"
#include "chicago_rooftop_monitors.h"
#include "chicago_rooftop_ultra64_data.h"

static void open_chicago_rooftop(KiN64ArenaRenderer *r, void *bank, int bytes,
                                 KiStageWorkspace *w) {
    assertf(bytes == 921088 && w && w->image.buffer, "Moonlit bank/workspace invalid");
    uint8_t *base = CachedAddr(bank);
    size_t context = align8(bytes) + 64;
    size_t repeat = align8(context + sizeof(KiChicagoRooftopAdapter)) + 128;
    /* RDP depth requires 64-byte alignment. */
    size_t history =
        (((uintptr_t)base + repeat + sizeof(KiProjectedScene) + 63u) & ~(uintptr_t)63u) -
        (uintptr_t)base;
    history += 128;
    size_t packet = align8(history + 153600) + 128;
    size_t cache = align8(packet + 118752) + 128;
    size_t planner = align8(cache + sizeof(KiFallAsset) + 64) + 64;
    size_t palette = align8(planner + 65536 + 64), view = align8(palette + 3104);
    size_t display = align8(view + sizeof(KiSimulation)) + 64;
    size_t key = align8(display + sizeof(KiChicagoRooftopDisplay)) + 64;
    size_t end = key + sizeof(KiGame) + 64;
    assertf(end <= r->bank_capacity, "Moonlit retained bank capacity exceeded");
    r->chicago_rooftop = (void *)(base + context);
    r->fall_view = (void *)(base + view);
    if (!ki_feedback_region_bind(base + planner, 65536)) {
        ki_n64_fatal("Moonlit planner bind failed");
    }
    read_extra("/stage7/palette.bin", base + palette, 3104);
    if (!ki_chicago_rooftop_bind(r->chicago_rooftop, CachedAddr(w->image.buffer), 153600,
                                 CachedAddr(w->interpolated.buffer), 153600,
                                 CachedAddr(w->half_pixels), 154112, CachedAddr(w->references),
                                 19200, (void *)(base + repeat), (void *)(base + history), base,
                                 bytes, base + palette, 3104)) {
        ki_n64_fatal("Moonlit bind failed");
    }
    uint8_t *panorama_pixels = base + r->chicago_rooftop->screen.background;
    for (unsigned y = 0; y < CHICAGO_LEFT_TV_H; ++y) {
        uint8_t *row =
            panorama_pixels +
            ((CHICAGO_LEFT_TV_Y + y) * CHICAGO_PANORAMA_SOURCE_WIDTH + CHICAGO_LEFT_TV_X) * 2;
        for (unsigned x = 0; x < CHICAGO_LEFT_TV_W; ++x) {
            unsigned color = chicago_rooftop_ultra64_palette[chicago_rooftop_ultra64_still[y][x]];
            row[x * 2] = color;
            row[x * 2 + 1] = color >> 8;
        }
    }
    read_extra("/stage7/fall.bin", base + packet, 118752);
    if (!ki_chicago_rooftop_attach_fall(r->chicago_rooftop, (void *)(base + cache), base + packet,
                                        118752)) {
        ki_n64_fatal("Moonlit fall bind failed");
    }
    size_t panorama = (end + 15u) & ~(size_t)15u;
    size_t panorama_end = panorama + 240u * 960 * sizeof(uint16_t);
    if (panorama_end <= r->bank_capacity) {
        uint16_t *texture = (void *)(base + panorama);
        ki_rooftop_prepare_panorama(texture, base + r->chicago_rooftop->screen.background, 240);
        for (unsigned i = 0; i < 240u * 960; ++i) {
            texture[i] = ki_projected_bgr_to_rgba(texture[i]);
            if ((i & 8191u) == 8191u && ki_n64_audio_load_yields()) {
                ki_n64_audio_load_service();
            }
        }
        r->chicago_rooftop->fast_panorama = texture;
        /* The direct fall and software feedback planner are mutually exclusive. */
        r->chicago_rooftop->painter_workspace =
            (void *)(((uintptr_t)(base + planner) + 15u) & ~(uintptr_t)15u);
        ki_chicago_rooftop_painter_prepare(r->chicago_rooftop);
        end = panorama_end;
    }
    r->chicago_rooftop->convert = stage_decode_rsp_to_rgba;
    r->chicago_rooftop->inverse = stage_decode_rsp_to_bgr;
    r->chicago_rooftop_display = (void *)(base + display);
    if (!ki_chicago_rooftop_display_bind(r->chicago_rooftop_display, r->chicago_rooftop,
                                         (void *)(base + key), base, r->bank_capacity)) {
        ki_n64_fatal("Moonlit display owner bind failed");
    }
    ki_feedback_region_requested = 0;
    memset(&r->flat, 0, sizeof r->flat);
    r->flat.cache_bytes = bytes;
    debugf("MOONLIT_RESIDENT history=153600 planner=65536 used=%u capacity=%u workspace=480512 "
           "every_tick=1 cadence_accepted=0 audio_accepted=0 full_display=1 key_bytes=%u\n",
           (unsigned)end, r->bank_capacity, (unsigned)sizeof(KiGame));
}
