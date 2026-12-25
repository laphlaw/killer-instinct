#include <libdragon.h>
#include <string.h>
#include "fighter_body_texture.h"
#include "fighter_palette_policy.h"
static KiN64BodyTexture textures[2];
static unsigned prepared, draws, declined;
static bool allowed;

void ki_platform_fighter_body_stage(unsigned stage) {
    allowed = ki_n64_fighter_palette_cache_stage(stage) != 0;
}

DEFINE_RSP_UCODE(rsp_fighter_body);
static uint32_t body_overlay;
static _Alignas(16) uint8_t raw_stage[1][24576 + 272];
static bool pending[2];

static void complete(unsigned p) {
    if (pending[p]) {
        rspq_wait();
        pending[0] = pending[1] = false;
    }
}

bool ki_platform_fighter_body_prepare(unsigned player, const KiFighterBodySource *source) {
    const uint8_t *raw = source->raw;
    const uint16_t *colors = source->palette;
    unsigned bytes = source->bytes, width = source->width, height = source->height;
    assert(player < 2);
    complete(player);
    ++prepared;
    KiN64BodyTexture *t = &textures[player];
    if (!allowed || bytes > 24576) {
        t->ready = false;
        return false;
    }
    if (!ki_n64_body_texture_plan_raw(t, raw, bytes, colors, width, height)) {
        return false;
    }
    if (!body_overlay) {
        rspq_init();
        body_overlay = rspq_overlay_register(&rsp_fighter_body);
    }
    complete(1 - player); /* Shared input cannot be overwritten while either RSP reader is live. */
    memcpy(raw_stage[0], raw, bytes);
    memset(raw_stage[0] + bytes, 0, 272);
    data_cache_hit_writeback(raw_stage[0], bytes + 272);
    data_cache_hit_writeback_invalidate(t->pixels, (t->pitch * t->height + 15) & ~15u);
    rspq_write(body_overlay, 0, PhysicalAddr(raw_stage[0] + 8),
               PhysicalAddr(t->pixels + (height - 1) * t->pitch), (t->pitch << 16) | height);
    rspq_flush();
    pending[player] = true;
    return true;
}

bool ki_platform_fighter_body_draw(uint16_t *pixels, unsigned player, int x0, int y0, int facing) {
    assert(player < 2);
    KiN64BodyTexture *t = &textures[player];
    if (!allowed || !t->ready || (facing != 1 && facing != -1)) {
        ++declined;
        return false;
    }
    complete(player);
    /* The indexed texture stays unmirrored. GPU mirrors negative facing;
     * exact edge patches use original coordinates without touching texture. */
    ki_n64_body_texture_patch(t, pixels, x0, y0, facing);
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
    for (int y = top; y < bottom; y++) {
        data_cache_hit_writeback_invalidate((uint8_t *)pixels + y * 640 + lo, hi - lo);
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
    rdpq_tex_blit(
        &image, facing > 0 ? x0 - 1 : x0 - (int)t->width + 2, y0 - (int)t->height + 1,
        &(rdpq_blitparms_t){.width = t->width, .height = t->height, .flip_x = facing < 0});
    rdpq_detach_wait();
    /* No CPU framebuffer access occurred after WBInv; ownership returns with
     * its written lines still invalid, preserving dirty unrelated rows. */
    ++draws;
    if (draws == 1 || draws == 600) {
        debugf("FIGHTER_RDP_ACTIVE draws=%u prepared=%u declined=%u texture_bytes=%u "
               "patch_count=%u resident_bytes=%u\n",
               draws, prepared, declined, t->pitch * t->height, t->patch_count,
               (unsigned)sizeof textures);
    }
    return true;
}

void ki_n64_fighter_body_stats(unsigned *out) {
    out[0] = prepared;
    out[1] = draws;
    out[2] = declined;
    out[3] = sizeof textures;
}
