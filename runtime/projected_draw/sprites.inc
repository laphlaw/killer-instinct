#include <stdbool.h>

int ki_projected_sprite_open(KiProjectedSpriteAsset *out, const KiProjectedDrawAsset *graph,
                             unsigned index) {
    if (!out || !graph || !graph->source || index >= graph->node_count) {
        return 0;
    }
    const KiProjectedAsset *a = graph->source;
    const KiProjectedDrawNode *n = &graph->node[index];
    if (!a->bundle ||
        (a->original_stage != KI1_STAGE_CASTLE_ROOFTOP &&
         a->original_stage != KI1_STAGE_CHICAGO_ROOFTOP) ||
        n->kind != 1 || n->leaf_kind != 1) {
        return 0;
    }
    KiProjectedSpriteAsset result = {.source = a, .point = n->anchor};
    uint32_t address = BASE + n->offset, group_index, palette_index, frame_index, group, palette,
             header, size, start, end;
    if (!word(a, address + 12, &group_index) || group_index >= 8 ||
        !word(a, address + 16, &result.multiplier) || result.multiplier > 65536 ||
        !word(a, address + 20, &palette_index) || palette_index >= 8 ||
        !word(a, address + 24, &frame_index) || !word(a, BASE + 0xa020 + group_index * 4, &group) ||
        !word(a, BASE + 0xa000 + palette_index * 4, &palette) || !word(a, group, &header) ||
        frame_index >= header >> 16 || !word(a, group + 4, &size) ||
        size < 8 + (header >> 16) * 4 || group < BASE || group - BASE > a->bytes ||
        size > a->bytes - (group - BASE) || palette < BASE || palette - BASE > a->bytes ||
        256 > a->bytes - (palette - BASE) || !word(a, group + 8 + frame_index * 4, &start)) {
        return 0;
    }
    end = size;
    if (frame_index + 1 < (header >> 16) && !word(a, group + 12 + frame_index * 4, &end)) {
        return 0;
    }
    if (start < 8 + (header >> 16) * 4 || end <= start || end > size) {
        return 0;
    }
    result.frame = group - BASE + start;
    result.end = group - BASE + end;
    if (!sprite_frame_valid(a, result.frame, result.end)) {
        return 0;
    }
    for (unsigned i = 0; i < 128; ++i) {
        const uint8_t *p = a->bundle + palette - BASE + i * 2;
        result.palette[i] = (uint16_t)(p[0] | (unsigned)p[1] << 8);
    }
    *out = result;
    return 1;
}

int ki_projected_sprite_draw(uint16_t pixels[76800], const KiProjectedSpriteAsset *a,
                             const KiProjectedScene *scene) {
    if (!pixels || !a || !a->source || !scene || scene->point_count != a->source->point_count ||
        a->point >= scene->point_count) {
        return 0;
    }
    const int32_t *p = scene->projected[a->point];
    if (p[2] < 0 || p[2] > 144500000) {
        return 0;
    }
    /* 15afc..15b28 signed64 multiply, arithmetic >>16 then >>9. */
    int scale = (int)(((int64_t)a->multiplier * p[2]) >> 25);
    if (!scale) {
        return 1;
    }
    const uint8_t *raw = a->source->bundle + a->frame;
    int64_t xq = (int64_t)(p[0] >> 8) * 16 + 2048 - (int16_t)ki_fx_le16(raw) * (int64_t)scale;
    int64_t yq = (int64_t)(p[1] >> 8) * 16 + 2048 + (int16_t)ki_fx_le16(raw + 2) * (int64_t)scale;
    if (xq < INT32_MIN || xq > INT32_MAX || yq < INT32_MIN || yq > INT32_MAX) {
        return 0;
    }
    /* Source10a50..10a70 rejects the entire ordinary sprite when its
     * scaled header width ends exactly at the left clip boundary. The RLE
     * run's trailing blend must not leak back onto column0 in this case. */
    int64_t left = xq >> 12, width = ((int64_t)ki_fx_le16(raw + 4) * scale) >> 12;
    if (left >= 320 || left + width <= 0) {
        return 1;
    }
    KiHitEffectVisual v = {p[0], p[1], scale, scale, 1, 0};
    ki_hit_effect_draw_raw(pixels, &v, raw, a->palette);
    return 1;
}

/* Source19150 selects palette/group slot1, zero-based object frame/2. */
static int world_asset_open(KiProjectedWorld8Asset *out, const KiProjectedAsset *a, unsigned stage,
                            uint32_t expected_header, unsigned frames) {
    if (!out || !a || !a->bundle || a->original_stage != stage) {
        return 0;
    }
    KiProjectedWorld8Asset result = {.source = a};
    uint32_t palette, group, header, size;
    unsigned table_entries = expected_header >> 16, table_bytes = 8 + table_entries * 4;
    if (!word(a, BASE + 0xa004, &palette) || !word(a, BASE + 0xa024, &group) ||
        !word(a, group, &header) || header != expected_header || !word(a, group + 4, &size) ||
        size < table_bytes || group < BASE || group - BASE > a->bytes ||
        size > a->bytes - (group - BASE) || palette < BASE || palette - BASE > a->bytes ||
        256 > a->bytes - (palette - BASE)) {
        return 0;
    }
    result.group = group - BASE;
    for (unsigned i = 0; i < 128; ++i) {
        const uint8_t *p = a->bundle + palette - BASE + i * 2;
        result.palette[i] = (uint16_t)(p[0] | (unsigned)p[1] << 8);
    }
    for (unsigned i = 0; i < frames; ++i) {
        uint32_t start, end = size;
        if (!word(a, group + 8 + i * 4, &start) ||
            (i + 1 < table_entries && !word(a, group + 12 + i * 4, &end)) || start < table_bytes ||
            end <= start || end > size || end - start < 8) {
            return 0;
        }
        result.frame[i] = group - BASE + start;
        result.end[i] = group - BASE + end;
        if (!sprite_frame_valid(a, result.frame[i], result.end[i])) {
            return 0;
        }
    }
    if (table_entries > frames) {
        uint32_t terminal;
        if (table_entries != frames + 1 || !word(a, group + 8 + frames * 4, &terminal) ||
            terminal != size) {
            return 0;
        }
    }
    *out = result;
    return 1;
}

int ki_projected_world8_open(KiProjectedWorld8Asset *out, const KiProjectedAsset *a) {
    return world_asset_open(out, a, 8, UINT32_C(0x003e0006), 62);
}

int ki_projected_world6_open(KiProjectedWorld8Asset *out, const KiProjectedAsset *a) {
    return world_asset_open(out, a, 6, UINT32_C(0x00150096), 20);
}

static void world8_shadow(uint16_t *pixels, const uint8_t *raw, size_t bytes, const int32_t *point,
                          int scale, bool rgba) {
    /* Source107a8/10c2c/113e8: no shear or mirror for19150. Flattened
     * origin is scaled twice; row rate is scale/2 and frame-end minus5
     * terminates the source scan independently of output row count. */
    int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2),
        height = ki_fx_le16(raw + 6);
    int yq = (point[1] >> 8) * 16 + 2048 + ((oy * scale) >> 12) * scale;
    int xq = (point[0] >> 8) * 16 + 2048 - ox * scale;
    int y = yq >> 12, rows = (height * scale) >> 12, phase_y = ((yq & 4095) ^ 4095) + 4096;
    const uint8_t *next = raw + 8, *row = next, *end = next;
    const unsigned quarter_mask = rgba ? 0xe738 : 0x739c;
    for (int output = 0; output < rows; ++output, --y) {
        phase_y -= 4096;
        if (phase_y <= 4095) {
            do {
                if ((size_t)(next - raw) >= bytes) {
                    return;
                }
                phase_y += scale >> 1;
                row = next + 1;
                end = next + *next;
                next = end;
            } while (phase_y <= 4095);
        }
        if ((size_t)(row - raw) >= bytes - 5) {
            return;
        }
        int x = xq >> 12, phase = xq & 4095;
        const uint8_t *p = row;
        while (p < end) {
            unsigned skip = p[1], count = p[2];
            phase += skip * scale;
            x += phase >> 12;
            phase &= 4095;
            phase += count * scale;
            int n = phase >> 12;
            phase &= 4095;
            if (n) {
                int left = x < 0 ? 0 : x, right = x + n > 320 ? 320 : x + n;
                if ((unsigned)y < 240 && left < right) {
                    /* Source1153c clips the run, then1159c/11604 still darken
                     * the adjacent packed addresses, including row crossings. */
                    int leading = y * 320 + left - 1, trailing = y * 320 + right;
                    if ((unsigned)leading < 76800) {
                        uint16_t *d = &pixels[leading];
                        *d = (uint16_t)(*d - ((*d & quarter_mask) >> 2));
                    }
                    uint16_t *d = pixels + y * 320;
                    if (rgba) {
                        for (int k = left; k < right; ++k) {
                            d[k] = (uint16_t)(((d[k] & 0xf7bc) >> 1) | 1);
                        }
                    } else {
                        for (int k = left; k < right; ++k) {
                            d[k] = (uint16_t)((d[k] & 0x7bde) >> 1);
                        }
                    }
                    if ((unsigned)trailing < 76800) {
                        uint16_t *trailing_pixel = &pixels[trailing];
                        *trailing_pixel =
                            (uint16_t)(*trailing_pixel - ((*trailing_pixel & quarter_mask) >> 2));
                    }
                }
            } else if ((unsigned)x < 320 && (unsigned)y < 240) {
                /* Source11604 still quarter-darkens the trailing address
                 * when DDA rounds an entire run to zero output pixels. */
                uint16_t *d = &pixels[y * 320 + x];
                *d = (uint16_t)(*d - ((*d & quarter_mask) >> 2));
            }
            x += n;
            p += 3 + count;
        }
    }
}

static int world_object_draw(uint16_t pixels[76800], const KiProjectedWorld8Asset *a,
                             const int32_t *r, const KiProjectedScene *scene, unsigned shadow) {
    if (r[3] < 0 || (unsigned)r[3] + 1 >= scene->point_count) {
        return 0;
    }
    unsigned frame = (unsigned)r[4] / 2;
    const uint8_t *raw = a->source->bundle + a->frame[frame];
    const int32_t *point = scene->projected[(unsigned)r[3] + shadow];
    int scale = (point[2] >> 8) >> r[11];
    if (point[2] > 144500000) {
        return 0; /* Same bounded near-plane domain as canonical scene. */
    }
    if (scale <= 0) {
        return 1;
    }
    if (shadow) {
        world8_shadow(pixels, raw, a->end[frame] - a->frame[frame], point, scale, false);
    } else {
        KiHitEffectVisual v = {point[0], point[1], scale, scale, 1, 0};
        ki_hit_effect_draw_raw(pixels, &v, raw, a->palette);
    }
    return 1;
}

void ki_projected_world8_shadow_rgba(uint16_t *pixels, const uint8_t *raw, size_t bytes,
                                     const int32_t *point, int scale) {
    world8_shadow(pixels, raw, bytes, point, scale, true);
}

int ki_projected_world8_draw(uint16_t pixels[76800], const KiProjectedWorld8Asset *a,
                             const KiProjectedWorld8 *s, const KiProjectedScene *scene,
                             unsigned object, unsigned shadow) {
    if (!pixels || !a || !a->source || !s || !scene || object >= 4 || shadow > 1 ||
        a->source->original_stage != KI1_STAGE_DESERT_ROOFTOP) {
        return 0;
    }
    const int32_t *r = s->object[object].value;
    if (r[4] < 0 || r[4] >= 124 || (r[4] & 1) || r[11] != 1) {
        return 0;
    }
    return world_object_draw(pixels, a, r, scene, shadow);
}

int ki_projected_world6_draw(uint16_t pixels[76800], const KiProjectedWorld8Asset *a,
                             const KiProjectedWorld6 *s, const KiProjectedScene *scene,
                             unsigned object, unsigned shadow) {
    if (!pixels || !a || !a->source || !s || !scene || object >= 8 || shadow > 1 ||
        a->source->original_stage != KI1_STAGE_CASTLE_ROOFTOP) {
        return 0;
    }
    const int32_t *r = s->object[object].value;
    if (r[4] < 0 || r[4] >= 40 || r[11] != 2) {
        return 0;
    }
    return world_object_draw(pixels, a, r, scene, shadow);
}
