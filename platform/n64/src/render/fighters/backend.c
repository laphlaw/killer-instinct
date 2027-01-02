#include <libdragon.h>
#include <string.h>
#include "fighter_body_texture.h"
#include "platform/n64/src/arenas/coliseum/coliseum_body_edges.h"
static bool coliseum_edge_storage[2];
#include "fighter_palette_policy.h"

#include "fighter_draw_controls.h"
#include "core/stages.h"
DEFINE_RSP_UCODE(rsp_fighter_half);
static unsigned res_stage, res_width[2], res_height[2], res_half[2];
static uint32_t res_overlay;
static unsigned fighter_frame_mode;
static KiN64BodyTexture *textures;
static unsigned prepared, draws, declined;
static bool allowed;
static bool flat_body_cache;

void ki_n64_body_cache_set(bool enabled) {
    flat_body_cache = enabled;
}

/* Carry out the libdragon hit writeback/invalidate operation (0x15) on
 * the same 16-byte rows. Framebuffer bounds and KSEG0 alignment have
 * already been checked. Leave RDP fences unchanged. */
static inline void body_cache_rows(uint16_t *pixels, int top, int bottom, unsigned lo,
                                   unsigned hi) {
    uintptr_t row = (uintptr_t)pixels + (unsigned)top * 640 + lo;
    for (int y = top; y < bottom; ++y, row += 640) {
        uintptr_t line = row;
        const uintptr_t end = row + hi - lo;
        for (; line + 64 <= end; line += 64) {
            __asm__ volatile("cache 0x15,0(%0)\n\t"
                             "cache 0x15,16(%0)\n\t"
                             "cache 0x15,32(%0)\n\t"
                             "cache 0x15,48(%0)" ::"r"(line)
                             : "memory");
        }
        for (; line < end; line += 16) {
            __asm__ volatile("cache 0x15,0(%0)" ::"r"(line) : "memory");
        }
    }
}

void ki_platform_fighter_body_stage(unsigned stage) {
    res_stage = stage;
    unsigned requested = ki_n64_fighter_draw_mode_get();
    fighter_frame_mode =
        stage == KI1_STAGE_MOUNTAIN_TEMPLE || requested == KI_FIGHTER_DRAW_FAST_FULL
            ? requested
            : KI_FIGHTER_DRAW_ORIGINAL;
    allowed = ki_n64_fighter_palette_cache_stage(stage) != 0 || stage == KI1_STAGE_COLISEUM;
}

DEFINE_RSP_UCODE(rsp_fighter_body);
static uint32_t body_overlay;

uint32_t ki_n64_fighter_glow_overlay(void) {
    return body_overlay;
}

static bool pending[2];
static bool borrowed_body_raw[2];

static void complete(unsigned p) {
    if (!pending[p]) {
        return;
    }
    rspq_wait();
    pending[0] = pending[1] = false;
    borrowed_body_raw[0] = borrowed_body_raw[1] = false;
}

/* The fighter owner fences all RSP work before lending texture storage. */
void ki_n64_body_textures_bind(KiN64BodyTexture *storage) {
    pending[0] = pending[1] = false;
    borrowed_body_raw[0] = borrowed_body_raw[1] = false;
    textures = storage;
    if (textures) {
        textures[0].ready = textures[1].ready = false;
    }
}

void ki_n64_coliseum_retire_body_borrows(void) {
    if (borrowed_body_raw[0]) {
        complete(0);
    } else if (borrowed_body_raw[1]) {
        complete(1);
    }
}

void ki_n64_retire_borrowed_body(unsigned player) {
    if (borrowed_body_raw[player]) {
        complete(player);
    }
}

void ki_n64_retire_staged_body(unsigned player) {
    if (!borrowed_body_raw[player]) {
        complete(player);
    }
}

static unsigned res_wanted(unsigned w, unsigned h) {
    return res_stage == KI1_STAGE_MOUNTAIN_TEMPLE && w >= 64 && h >= 32 &&
           (fighter_frame_mode == KI_FIGHTER_DRAW_FAST_HALF);
}

static unsigned res_visible(int x, int y, int facing, unsigned w, unsigned h) {
    int l = facing > 0 ? x : x - (int)w + 1, r = l + (int)w, t = y - (int)h + 1, b = y + 1;
    if (l < 0) {
        l = 0;
    }
    if (r > 320) {
        r = 320;
    }
    if (t < 0) {
        t = 0;
    }
    if (b > 240) {
        b = 240;
    }
    return l < r && t < b ? (unsigned)(r - l) * (unsigned)(b - t) : 0;
}

bool ki_resolution_prepared_half(unsigned player) {
    assert(player < 2);
    return textures[player].ready && res_half[player];
}

bool ki_resolution_cache_match(unsigned player) {
    assert(player < 2);
    bool same = !textures[player].ready ||
                res_half[player] == res_wanted(res_width[player], res_height[player]);
    return same;
}

bool ki_resolution_boundary(unsigned player, int x, int y, int facing, unsigned clear) {
    assert(player < 2);
    return clear && res_stage == KI1_STAGE_MOUNTAIN_TEMPLE && (facing == 1 || facing == -1) &&
           textures[player].ready && res_half[player] &&
           res_visible(x, y, facing, res_width[player], res_height[player]) >= 2048;
}

static bool res_draw_half(uint16_t *pixels, unsigned player, int x0, int y0, int facing) {
    assert(player < 2);
    KiN64BodyTexture *t = &textures[player];
    if (!allowed || !t->ready || (facing != 1 && facing != -1)) {
        ++declined;
        return false;
    }
    complete(player);
    int w = res_width[player], h = res_height[player];
    int left = facing > 0 ? x0 : x0 - w + 1, top = y0 - h + 1;
    int l = left < 0 ? 0 : left, r = left + w > 320 ? 320 : left + w;
    int a = top < 0 ? 0 : top, b = y0 + 1 > 240 ? 240 : y0 + 1;
    if (l >= r || a >= b || (unsigned)(r - l) * (unsigned)(b - a) < 2048) {
        ++declined;
        return false;
    }
    unsigned lo = ((unsigned)l * 2) & ~15u, hi = ((unsigned)r * 2 + 15) & ~15u;
    for (int y = a; y < b; ++y) {
        data_cache_hit_writeback_invalidate((uint8_t *)pixels + y * 640 + lo, hi - lo);
    }
    data_cache_hit_writeback(t->palette, sizeof t->palette);
    surface_t fb = surface_make(pixels, FMT_RGBA16, 320, 240, 640);
    surface_t image = surface_make(t->pixels, FMT_CI8, t->pitch, t->height, t->pitch);
    rdpq_attach(&fb, NULL);
    rdpq_set_mode_standard();
    rdpq_mode_antialias(AA_NONE);
    rdpq_mode_filter(FILTER_POINT);
    rdpq_mode_alphacompare(1);
    rdpq_mode_tlut(TLUT_RGBA16);
    rdpq_tex_upload_tlut(t->palette, 0, 256);
    /* Explicit crop preserves the original W×H box for odd dimensions. The
     * source is the opaque indexed interior; fractional edge patches are an
     * intentional quality loss, never silently presented as original pixels. */
    rdpq_set_scissor(l, a, r, b);
    rdpq_tex_blit(&image, left, top,
                  &(rdpq_blitparms_t){.s0 = 1,
                                      .width = t->width - 2,
                                      .height = t->height,
                                      .flip_x = facing < 0,
                                      .scale_x = 2.0f,
                                      .scale_y = 2.0f});
    rdpq_detach_wait();
    ++draws;
    return true;
}

static unsigned boundary_visible(int x, int y, int facing, unsigned width, unsigned height) {
    int left = facing > 0 ? x : x - (int)width + 1, top = y - (int)height + 1;
    int l = left < 0 ? 0 : left, r = left + (int)width > 320 ? 320 : left + (int)width;
    int a = top < 0 ? 0 : top, b = y + 1 > 240 ? 240 : y + 1;
    return l < r && a < b ? (unsigned)(r - l) * (unsigned)(b - a) : 0;
}

bool ki_boundary_admit(unsigned player, int x, int y, int facing, unsigned clear) {
    assert(player < 2);
    if (res_stage == KI1_STAGE_COLISEUM || !clear || !allowed || (facing != 1 && facing != -1) ||
        !(fighter_frame_mode == KI_FIGHTER_DRAW_FAST_FULL)) {
        return false;
    }
    const KiN64BodyTexture *t = &textures[player];
    if (!t->ready || t->width < 66 || t->height < 32) {
        return false;
    }
    if (boundary_visible(x, y, facing, t->width - 2, t->height) < 2048) {
        return false;
    }
    return true;
}

static bool boundary_draw(uint16_t *pixels, unsigned player, int x0, int y0, int facing) {
    assert(player < 2);
    KiN64BodyTexture *t = &textures[player];
    /* The admission check has already qualified this texture and its visible area. */
    int w = t->width - 2, h = t->height, left = facing > 0 ? x0 : x0 - w + 1, top = y0 - h + 1;
    int l = left < 0 ? 0 : left, r = left + w > 320 ? 320 : left + w;
    int a = top < 0 ? 0 : top, b = y0 + 1 > 240 ? 240 : y0 + 1;
    complete(player);
    unsigned lo = ((unsigned)l * 2) & ~15u, hi = ((unsigned)r * 2 + 15) & ~15u;
    for (int y = a; y < b; ++y) {
        data_cache_hit_writeback_invalidate((uint8_t *)pixels + y * 640 + lo, hi - lo);
    }
    data_cache_hit_writeback(t->palette, sizeof t->palette);
    surface_t fb = surface_make(pixels, FMT_RGBA16, 320, 240, 640);
    surface_t image = surface_make(t->pixels, FMT_CI8, t->pitch, t->height, t->pitch);
    rdpq_attach(&fb, NULL);
    rdpq_set_mode_standard();
    rdpq_mode_antialias(AA_NONE);
    rdpq_mode_filter(FILTER_POINT);
    rdpq_mode_alphacompare(1);
    rdpq_mode_tlut(TLUT_RGBA16);
    rdpq_tex_upload_tlut(t->palette, 0, 256);
    rdpq_set_scissor(l, a, r, b);
    /* Keep the original signed interior anchor; the RDP clips to screen. Only
     * the opaque full-resolution indexed interior is drawn. No edge patches. */
    rdpq_tex_blit(&image, left, top,
                  &(rdpq_blitparms_t){.s0 = 1, .width = w, .height = h, .flip_x = facing < 0});
    rdpq_detach_wait();
    ++draws;
    return true;
}

bool ki_fighter_draw_boundary_admit(unsigned player, int x, int y, int facing, unsigned clear) {
    assert(player < 2);
    /* Geometry belongs to preparation. Modes0/1 share the unchanged full texture;
     * a half texture must never be interpreted by the full-boundary path. */
    if (ki_resolution_prepared_half(player)) {
        return ki_resolution_boundary(player, x, y, facing, clear);
    }
    return ki_boundary_admit(player, x, y, facing, clear);
}

bool ki_n64_coliseum_body_may_borrow(unsigned player, const uint8_t *raw, unsigned bytes);

typedef struct {
    const uint8_t *raw;
    unsigned bytes, full_pitch, width, height;
} ColiseumBodyPlan;

static ColiseumBodyPlan coliseum_body_plan[2];
static bool defer_coliseum_body;

static void submit_body(unsigned player, const uint8_t *raw, unsigned bytes, unsigned full_pitch,
                        unsigned width, unsigned height, bool permit_borrow) {
    KiN64BodyTexture *t = &textures[player];
    if (!res_half[player]) {
        if (!body_overlay) {
            rspq_init();
            body_overlay = rspq_overlay_register(&rsp_fighter_body);
        }
    }
    const bool direct = permit_borrow && ki_n64_coliseum_body_may_borrow(player, raw, bytes);
    const uint8_t *input = raw;
    if (!direct) {
        uint8_t *stage = ki_n64_body_staging(player);
        memcpy(stage, raw, bytes);
        memset(stage + bytes, 0, KI_BODY_STAGE_PAD);
        input = stage;
    }
    data_cache_hit_writeback(input, bytes + (direct ? 0 : KI_BODY_STAGE_PAD));
    const unsigned dma_bytes = (t->pitch * t->height + 15) & ~15u;
    assertf(t->pitch && !(t->pitch & 7) && t->pitch <= 336 && t->height &&
                dma_bytes <= sizeof t->pixels,
            "Body indices DMA bounds");
    data_cache_hit_writeback_invalidate(t->pixels, dma_bytes);
    if (res_half[player]) {
        rspq_write(res_overlay, 0, PhysicalAddr(input + 8),
                   PhysicalAddr(t->pixels + (t->height - 1) * t->pitch),
                   (full_pitch << 16) | height, (((width + 1) / 2) << 16) | t->pitch);
    } else {
        rspq_write(body_overlay, 0, PhysicalAddr(input + 8),
                   PhysicalAddr(t->pixels + (height - 1) * t->pitch), (t->pitch << 16) | height);
    }
    rspq_flush();
    pending[player] = true;
    borrowed_body_raw[player] = direct;
}

bool ki_n64_coliseum_body_decode_pending(void) {
    return pending[0] || pending[1];
}

void ki_n64_coliseum_body_plan_begin(void) {
    assert(!defer_coliseum_body && !coliseum_body_plan[0].raw && !coliseum_body_plan[1].raw);
    defer_coliseum_body = true;
}

void ki_n64_coliseum_body_plan_submit(void) {
    assert(defer_coliseum_body);
    defer_coliseum_body = false;
    /* The caller has waited for the backdrop and all preceding RSP uses.
     * Raw group storage remains pinned until the following actor pass. */
    pending[0] = pending[1] = false;
    borrowed_body_raw[0] = borrowed_body_raw[1] = false;
    for (unsigned player = 0; player < 2; ++player) {
        ColiseumBodyPlan *slot = &coliseum_body_plan[player];
        if (!slot->raw) {
            continue;
        }
        const ColiseumBodyPlan plan = *slot;
        slot->raw = NULL;
        submit_body(player, plan.raw, plan.bytes, plan.full_pitch, plan.width, plan.height, true);
    }
}

bool ki_platform_fighter_body_prepare(unsigned player, const KiFighterBodySource *source) {
    const uint8_t *raw = source->raw;
    const uint16_t *colors = source->palette;
    unsigned bytes = source->bytes, width = source->width, height = source->height;
    assert(player < 2);
    if (!defer_coliseum_body) {
        complete(player);
    }
    ++prepared;
    KiN64BodyTexture *t = &textures[player];
    const unsigned pitch = (width + 9) & ~7u;
    const unsigned texture_limit =
        res_stage == KI1_STAGE_COLISEUM ? KI_N64_BODY_PIXELS : KI_N64_BODY_STANDARD_PIXELS;
    /* A CI8 source row must also fit the RSP staging row. */
    if (!allowed || bytes > KI_BODY_STAGE_BYTES || !height || !pitch ||
        pitch > texture_limit / height || (res_stage == KI1_STAGE_COLISEUM && pitch > 336)) {
        t->ready = false;
        return false;
    }
    const bool fits_edges = width <= 318 && height <= 240;
    const bool compact_ready =
        fits_edges && coliseum_body_plan_edges(t, raw, bytes, colors, width, height);
    /* These renderers fall back to the regular fighter painter when a compact
     * edge plan for an in-range pose fails. Preserve that ownership decision. */
    const bool use_regular_painter =
        fits_edges &&
        (res_stage == KI1_STAGE_COLISEUM || res_stage == KI1_STAGE_ALTAR ||
         res_stage == KI1_STAGE_CASTLE_INTERIOR || res_stage == KI1_STAGE_SKULL_CHAMBER);
    const bool valid =
        compact_ready || (!use_regular_painter &&
                          ki_n64_body_texture_plan_raw(t, raw, bytes, colors, width, height));
    coliseum_edge_storage[player] = compact_ready;
    if (!valid) {
        return false;
    }
    unsigned full_pitch = t->pitch;
    res_width[player] = width;
    res_height[player] = height;
    res_half[player] = res_wanted(width, height);
    if (res_half[player]) {
        unsigned sw = (width + 1) / 2;
        t->width = sw + 2;
        t->height = (height + 1) / 2;
        t->pitch = (sw + 9) & ~7u;
        if (!res_overlay) {
            rspq_init();
            res_overlay = rspq_overlay_register(&rsp_fighter_half);
        }
    }

    if (defer_coliseum_body) {
        const bool coliseum = res_stage == KI1_STAGE_COLISEUM;
        assert(coliseum && !res_half[player] && !coliseum_body_plan[player].raw);
        coliseum_body_plan[player] = (ColiseumBodyPlan){raw, bytes, full_pitch, width, height};
    } else {
        /* Flat arenas can queue both players from separate resident groups.
         * submit_body checks the live slot and DMA padding before borrowing. */
        submit_body(player, raw, bytes, full_pitch, width, height,
                    res_stage != KI1_STAGE_COLISEUM && !res_half[player]);
    }
    return true;
}

/* Load CI8 strips directly. Keep the SDK's strip size, tile register and
 * rectangle endpoints, including when the image has no row padding. */
static void blit_ci8_body(const surface_t *image, int left, int top, unsigned width,
                          unsigned height, int facing) {
    static const rdpq_tileparms_t tile_parms = {0};
    const unsigned tile_rows = 2048 / image->stride;
    rdpq_set_texture_image(image);
    rdpq_set_tile(TILE0, FMT_CI8, 0, image->stride, &tile_parms);
    int x0 = left, x1 = left + (int)width;
    if (facing < 0) {
        x0 = x1 - 1;
        x1 = left - 1;
    }
    for (unsigned row = 0; row < height;) {
        const unsigned next = row + tile_rows < height ? row + tile_rows : height;
        rdpq_load_tile(TILE0, 0, row, width, next);
        rdpq_set_tile_size_fx(TILE0, 0, row * 4, width * 4, next * 4);
        rdpq_texture_rectangle(TILE0, x0, top + (int)row, x1, top + (int)next, 0, row);
        row = next;
    }
}

bool ki_platform_fighter_body_draw(uint16_t *pixels, unsigned player, int x0, int y0, int facing) {
    assert(player < 2);
    KiN64BodyTexture *t = &textures[player];
    if (!allowed || !t->ready || (facing != 1 && facing != -1)) {
        ++declined;
        return false;
    }

    if (res_half[player]) {
        return res_draw_half(pixels, player, x0, y0, facing);
    }
    int boundary_width = (int)t->width - 2;
    int boundary_left = facing > 0 ? x0 : x0 - boundary_width + 1;
    if ((boundary_left <= 0 || boundary_left + boundary_width - 1 >= 319) &&
        ki_boundary_admit(player, x0, y0, facing, 1)) {
        return boundary_draw(pixels, player, x0, y0, facing);
    }
    complete(player);
    /* The indexed texture stays unmirrored. GPU mirrors negative facing;
     * exact edge patches use original coordinates without touching texture. */
    if (coliseum_edge_storage[player]) {
        coliseum_body_draw_edges(t, pixels, x0, y0, facing);
    } else {
        ki_n64_body_texture_patch(t, pixels, x0, y0, facing);
    }
    int left = facing > 0 ? x0 - 1 : x0 - (int)t->width + 2;
    int top = y0 - (int)t->height + 1, bottom = y0 + 1;
    if (top < 0) {
        top = 0;
    }
    if (bottom > 240) {
        bottom = 240;
    }
    unsigned lo = ((unsigned)left * 2) & ~15u,
             hi = ((unsigned)(left + (int)t->width) * 2 + 15) & ~15u;
    const bool use_cache_rows = (flat_body_cache && res_stage == KI1_STAGE_MOUNTAIN_TEMPLE) ||
                                res_stage == KI1_STAGE_INDUSTRIAL_WAREHOUSE;
    if (use_cache_rows && lo < hi && hi <= 640 &&
        ((uintptr_t)pixels & UINT32_C(0xe000000f)) == UINT32_C(0x80000000)) {
        body_cache_rows(pixels, top, bottom, lo, hi);
    } else {
        for (int y = top; y < bottom; y++) {
            data_cache_hit_writeback_invalidate((uint8_t *)pixels + y * 640 + lo, hi - lo);
        }
    }
    /* RSP already published indexed pixels to RDRAM; CPU never touched them. */
    data_cache_hit_writeback(t->palette, sizeof t->palette);
    surface_t fb = surface_make(pixels, FMT_RGBA16, 320, 240, 640);
    surface_t image = surface_make(t->pixels, FMT_CI8, t->pitch, t->height, t->pitch);
    rdpq_attach(&fb, NULL);
    if (facing > 0) {
        rdpq_set_mode_copy(true);
    } else {
        rdpq_set_mode_standard();
        rdpq_mode_antialias(AA_NONE);
        rdpq_mode_filter(FILTER_POINT);
        rdpq_mode_alphacompare(1);
    }
    rdpq_mode_tlut(TLUT_RGBA16);
    rdpq_tex_upload_tlut(t->palette, 0, 256);
    const int tex_x = facing > 0 ? x0 - 1 : x0 - (int)t->width + 2;
    const int tex_y = y0 - (int)t->height + 1;
    const bool interior =
        tex_x >= 1 && tex_x + (int)t->width <= 320 && tex_y >= 0 && tex_y + (int)t->height <= 240;
    const bool direct = res_stage != KI1_STAGE_COLISEUM || t->width < t->pitch;
    if (direct && interior) {
        blit_ci8_body(&image, tex_x, tex_y, t->width, t->height, facing);
    } else {
        rdpq_tex_blit(
            &image, tex_x, tex_y,
            &(rdpq_blitparms_t){.width = t->width, .height = t->height, .flip_x = facing < 0});
    }
    rdpq_detach_wait();
    /* No CPU framebuffer access occurred after WBInv; ownership returns with
     * its written lines still invalid, preserving dirty unrelated rows. */
    ++draws;
    if (draws == 1 || draws == 600) {
        debugf("FIGHTER_RDP_ACTIVE draws=%u prepared=%u declined=%u texture_bytes=%u "
               "patch_count=%u resident_bytes=%u\n",
               draws, prepared, declined, t->pitch * t->height, t->patch_count,
               (unsigned)(2 * sizeof *textures));
    }
    return true;
}

void ki_n64_fighter_body_stats(unsigned *out) {
    out[0] = prepared;
    out[1] = draws;
    out[2] = declined;
    out[3] = (2 * sizeof *textures);
}
