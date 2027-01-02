#include "fighter_body_texture.h"
#include <string.h>

_Static_assert(sizeof(KiN64BodyPatch) == 8, "body patch storage budget");

void ki_n64_body_texture_patch(KiN64BodyTexture *t, uint16_t *background, int x0, int y0,
                               int facing) {
    for (unsigned i = 0; i < t->patch_count; i++) {
        const KiN64BodyPatch *p = &t->patches[i];
        if (!p->coverage0) {
            continue;
        }
        int x = x0 + facing * ((int)p->col - 1), y = y0 - (int)t->height + 1 + p->row;
        if ((unsigned)x >= 320 || (unsigned)y >= 240) {
            continue;
        }
        unsigned value = p->color0;
        if (p->coverage0 & 128) {
            value = ki_fighter_body_blend(p->color0, ki_body_bgr(background[y * 320 + x]),
                                          p->coverage0 & 3);
            if (p->coverage1) {
                value = ki_fighter_body_blend(p->color1, value & 32767, p->coverage1);
            }
            value = ki_body_rgba(value);
        }
        background[y * 320 + x] = value;
    }
}

bool ki_n64_body_texture_plan_raw(KiN64BodyTexture *t, const uint8_t *raw, unsigned bytes,
                                  const uint16_t *palette, unsigned width, unsigned height) {
    t->ready = false;
    t->patch_count = 0;
    if (!raw || !palette || bytes < 8 || !width || width > 320 || !height || height > 512) {
        return false;
    }
    unsigned pitch = (width + 9) & ~7u;
    if (pitch * height > KI_N64_BODY_PIXELS) {
        return false;
    }
    t->width = width + 2;
    t->height = height;
    t->pitch = pitch;
    t->facing = 1;
    memset(t->palette, 0, sizeof t->palette);
    for (unsigned i = 0; i < 128; i++) {
        t->palette[i] = ki_body_rgba(palette[i]);
    }
    const uint8_t *p = raw + 8, *limit = raw + bytes;
    for (unsigned source_row = 0; source_row < height; source_row++) {
        if (p >= limit || !*p || *p > (unsigned)(limit - p)) {
            return false;
        }
        const uint8_t *end = p + *p;
        ++p;
        unsigned x = 0, row = height - 1 - source_row, previous_color = 0;
        int trailing = -1;
        bool previous = false;
        while (p < end) {
            if (end - p < 4) {
                return false;
            }
            unsigned flags = p[0], skip = p[1], n = p[2];
            x += skip;
            if (!n || n > (unsigned)(end - p - 3) || x + n > width ||
                t->patch_count + 2 > KI_N64_BODY_PATCHES) {
                return false;
            }
            unsigned leading = (flags >> 1) & 3, tail = (flags >> 4) & 3;
            if (previous && !skip && trailing >= 0) {
                t->patches[trailing].coverage0 = 0;
            }
            if (leading) {
                if (previous && skip == 1 && trailing >= 0) {
                    t->patches[trailing].color1 = palette[p[3] >> 1];
                    t->patches[trailing].coverage1 = leading;
                } else if (previous && !skip) {
                    unsigned c = ki_fighter_body_blend(palette[p[3] >> 1], previous_color, leading);
                    t->patches[t->patch_count++] =
                        (KiN64BodyPatch){row, x, 1, 0, ki_body_rgba(c), 0};
                } else {
                    t->patches[t->patch_count++] =
                        (KiN64BodyPatch){row, x, leading | 128, 0, palette[p[3] >> 1], 0};
                }
            }
            trailing = -1;
            if (tail) {
                trailing = t->patch_count;
                t->patches[t->patch_count++] =
                    (KiN64BodyPatch){row, x + n + 1, tail | 128, 0, palette[p[2 + n] >> 1], 0};
            }
            previous_color = palette[p[2 + n] >> 1] & 32767;
            previous = true;
            x += n;
            p += 3 + n;
        }
    }
    t->ready = true;
    return true;
}
