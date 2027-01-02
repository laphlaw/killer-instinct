#pragma once
#include "glacius_impact.h"

/* Sample the original RLE every four pixels. Each band fits in the RDP texture memory. */
enum {
    GLOW_STEP = 4,
    GLOW_BAND_ROWS = 32,
    GLOW_MAX_HEIGHT = 223,
    GLOW_BANDS = (GLOW_MAX_HEIGHT + GLOW_STEP * GLOW_BAND_ROWS - 1) / (GLOW_STEP * GLOW_BAND_ROWS)
};

typedef struct {
    uint16_t palette[32];
    uint32_t hue;
    _Alignas(16) uint16_t tlut[36];
    unsigned next_row, next_packet;
    uint8_t left[GLOW_BANDS], right[GLOW_BANDS];
    _Alignas(16) uint8_t pixels[];
} KiGlaciusTexture;

/* A group slot pins the body through both fighter passes. RSP readers may
 * fetch one padded row beyond the group. Texture storage starts after it. */
static GroupSlot *glacius_body_slot(unsigned player) {
    const KiFighterGroup *body = ki_fighter_body_group(KI_CHARACTER_GLACIUS, 71);
    if (!frames[player].raw || frames[player].group_offset != body->offset) {
        return NULL;
    }
    for (unsigned i = 0; i < group_slots; ++i) {
        if (slots[player][i].group == body) {
            return &slots[player][i];
        }
    }
    return NULL;
}

static KiGlaciusTexture *glacius_texture(unsigned player, unsigned pose, const uint8_t *raw,
                                         const uint16_t *palette, unsigned row_limit) {
    GroupSlot *slot = glacius_body_slot(player);
    if (!slot) {
        return NULL;
    }
    unsigned width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
    if ((pose != 10 || width != 137 || height != 171) &&
        (pose != 14 || width != 238 || height != 223)) {
        return NULL;
    }
    unsigned pitch = ((width + GLOW_STEP - 1) / GLOW_STEP + 15) & ~15u;
    unsigned output_rows = (height + GLOW_STEP - 1) / GLOW_STEP;
    uintptr_t base = (uintptr_t)slot->data;
    uintptr_t at = (base + slot->group->bytes + BODY_ROW_READ_BYTES + 15) & ~(uintptr_t)15;
    /* Pose 10 occupies 48 by 43 padded texels. Keep both held poses resident. */
    if (pose == 14) {
        at += sizeof(KiGlaciusTexture) + 48 * 43;
    }
    uintptr_t end = (base + BODY_SLOT_BYTES - sizeof(KiShockwaveImpacts)) & ~(uintptr_t)15;
    if (at + sizeof(KiGlaciusTexture) + output_rows * pitch > end) {
        return NULL;
    }
    KiGlaciusTexture *texture = (KiGlaciusTexture *)at;
    unsigned bit = pose == 14 ? 2u : 1u;
    if (!(slot->glow_pose & bit) || memcmp(texture->palette, palette, sizeof texture->palette)) {
        texture->next_row = 0;
        texture->next_packet = 8;
        memset(texture->left, 255, sizeof texture->left);
        memset(texture->right, 0, sizeof texture->right);
        texture->hue = shockwave_tlut(texture->tlut, palette);
        memcpy(texture->palette, palette, sizeof texture->palette);
        slot->glow_pose |= bit;
    }
    unsigned first = texture->next_row;
    if (first == height) {
        return texture;
    }
    unsigned past = first + row_limit;
    if (past > height) {
        past = height;
    }
    const uint8_t *next = raw + texture->next_packet;
    for (unsigned y = first; y < past; ++y) {
        const uint8_t *run = next + 1;
        next += *next;
        if (y % GLOW_STEP) {
            continue;
        }
        unsigned band = (output_rows - y / GLOW_STEP - 1) / GLOW_BAND_ROWS;
        uint8_t *row = texture->pixels + (output_rows - y / GLOW_STEP - 1) * pitch;
        memset(row, 0, pitch);
        unsigned x = 0;
        while (run < next) {
            x += *run++;
            while (run < next) {
                unsigned code = *run++;
                if (!code) {
                    break;
                }
                unsigned stop = x + (code & 7) + 1;
                unsigned start_x = (x + GLOW_STEP - 1) / GLOW_STEP,
                         end_x = (stop + GLOW_STEP - 1) / GLOW_STEP;
                unsigned c = (code >> 3) + 1;
                if (texture->tlut[c] && start_x < end_x) {
                    if (start_x < texture->left[band]) {
                        texture->left[band] = start_x;
                    }
                    if (end_x > texture->right[band]) {
                        texture->right[band] = end_x;
                    }
                    for (unsigned i = start_x; i < end_x; ++i) {
                        row[i] = c;
                    }
                }
                x = stop;
            }
        }
    }
    texture->next_row = past;
    texture->next_packet = next - raw;
    return texture;
}

static __attribute__((noinline)) bool
glacius_texture_draw(uint16_t *pixels, unsigned player, const KiHitEffectVisual *v,
                     const uint8_t *raw, const uint16_t *palette, int left, int right, int bottom) {
    KiGlaciusTexture *texture =
        glacius_texture(player, visual_frame[player], raw, palette, GLOW_MAX_HEIGHT);
    if (!texture) {
        return false;
    }
    unsigned width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
    unsigned tw = (width + GLOW_STEP - 1) / GLOW_STEP, th = (height + GLOW_STEP - 1) / GLOW_STEP,
             pitch = (tw + 15) & ~15u;
    int d = v->facing, sx = v->scale_x, sy = v->scale_y;
    int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - d * (int16_t)ki_fx_le16(raw) * sx;
    int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + (int16_t)ki_fx_le16(raw + 2) * sy;
    int x = d > 0 ? xq >> 12 : ((xq - (int)width * sx) >> 12) + 1;
    int y = (yq >> 12) + 1 - ((height * sy) >> 12);
    int l = x > left ? x : left, r = x + (int)((width * sx + 4095) >> 12);
    int top = y > 0 ? y : 0, end = (yq >> 12) + 1;
    if (l < 0) {
        l = 0;
    }
    if (r > right) {
        r = right;
    }
    if (r > 320) {
        r = 320;
    }
    if (end > bottom) {
        end = bottom;
    }
    if (end > 240) {
        end = 240;
    }
    if (l >= r || top >= end) {
        return true;
    }
    data_cache_writeback_invalidate_all();
    surface_t fb = surface_make_linear(pixels, FMT_RGBA16, 320, 240);
    surface_t image = surface_make(texture->pixels, FMT_CI8, tw, th, pitch);
    rdpq_attach(&fb, NULL);
    rdpq_set_mode_standard();
    rdpq_mode_antialias(AA_NONE);
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_dithering(DITHER_NONE_NONE);
    rdpq_mode_alphacompare(1);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_tlut(TLUT_IA16);
    rdpq_mode_combiner(RDPQ_COMBINER1((PRIM, ENV, TEX0, ENV), (0, 0, 0, TEX0)));
    rdpq_set_prim_color(RGBA32(255, 255, 255, 255));
    uint32_t hue = texture->hue;
    rdpq_set_env_color(RGBA32(hue >> 24, hue >> 16, hue >> 8, 255));
    rdpq_tex_upload_tlut(texture->tlut, 0, 36);
    rdpq_set_scissor(l, top, r, end);
    float xs = sx * (GLOW_STEP / 4096.0f), ys = sy * (GLOW_STEP / 4096.0f);
    for (unsigned t = 0; t < th; t += GLOW_BAND_ROWS) {
        unsigned first = texture->left[t / GLOW_BAND_ROWS] & ~7u;
        unsigned past = texture->right[t / GLOW_BAND_ROWS];
        if (first >= past) {
            continue;
        }
        unsigned h = th - t > GLOW_BAND_ROWS ? GLOW_BAND_ROWS : th - t;
        float dx = x + (d > 0 ? first : tw - past) * xs;
        rdpq_tex_upload_sub(TILE0, &image, NULL, first, t, past, t + h);
        float far_x = dx + (past - first) * xs;
        float s0 = d > 0 ? first : past;
        float s1 = d > 0 ? past : first;
        rdpq_texture_rectangle_scaled(TILE0, dx, y + t * ys, far_x, y + (t + h) * ys, s0, t, s1,
                                      t + h);
    }
    rdpq_detach_wait();
    return true;
}

KiShockwaveImpacts *ki_n64_shockwave_impacts(unsigned player) {
    GroupSlot *slot = glacius_body_slot(player);
    if (!slot) {
        return NULL;
    }
    uintptr_t base = (uintptr_t)slot->data;
    uintptr_t at = (base + BODY_SLOT_BYTES - sizeof(KiShockwaveImpacts)) & ~(uintptr_t)15;
    if (base + slot->group->bytes + BODY_ROW_READ_BYTES > at) {
        return NULL;
    }
    KiShockwaveImpacts *impacts = (KiShockwaveImpacts *)at;
    if (!slot->impact_ready) {
        for (unsigned n = 0; n < SHOCKWAVE_FADES; ++n) {
            impacts->fades[n].palette = NULL;
        }
        impacts->shape_ready = false;
        slot->impact_ready = true;
    }
    return impacts;
}
