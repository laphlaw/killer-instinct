void ki_layered_advance_sky(KiLayeredView *v, const KiLayeredAsset *a, unsigned graphics_disable) {
    ki_layered_sky_tick(v, a->fields[SKY_COUNT], a->fields[SKY_CADENCE], graphics_disable);
}

void ki_layered_sky(uint16_t p[76800], const KiLayeredAsset *a, const KiLayeredView *v) {
    const int16_t *d = a->fields;
    assert(v->sky_frame >= 0 && v->sky_frame < d[SKY_COUNT]);
    assert(v->sky_phase >= 0 && v->sky_phase < d[SKY_CADENCE]);
    const uint8_t *raw = source(a, le32(source(a, 0x88600040 + v->sky_frame * 4, 4)), 4);
    assert(d[SKY_HEIGHT] > 0 && le16(raw) == 320 && le16(raw + 2) == (unsigned)d[SKY_HEIGHT]);
    int nominal = (d[SKY_DEST] + (v->shake >> 1)) * 320;
    int start = nominal - (d[SKY_SHIFT] ? v->sky_phase * 2 : 0);
    unsigned count = 320 * d[SKY_HEIGHT], written = 0;
    raw += 4;
    while (written < count) {
        assert(raw >= a->bundle && raw + 3 <= a->bundle + a->bytes);
        unsigned run = raw[0] + 1, color = (unsigned)raw[1] << 8 | raw[2];
        raw += 3;
        /* Original writes through the framebuffer allocation beyond visible
         * row239 during positive shake. Retain every visible linear address. */
        while (run-- && written < count) {
            int index = start + (int)written++;
            if ((unsigned)index < 76800) {
                p[index] = color;
            }
        }
    }
    if (d[SKY_EXTEND]) {
        int dest = nominal - 8 * 320;
        for (int row = 0; row < 4; ++row) {
            for (int repeat = 0; repeat < 3; ++repeat) {
                /* Eight-byte source copies, including source/destination overlap. */
                for (int x = 0; x < 320; x += 4) {
                    uint16_t words[4];
                    memcpy(words, destination(p, nominal + row * 320 + x, 4), 8);
                    /* c988..c9cc can extend above the visible framebuffer during
                     * negative landing shake. Preserve all visible 8-byte copies. */
                    int offset = dest + x;
                    if ((unsigned)offset <= 76800 - 4) {
                        memcpy(p + offset, words, 8);
                    }
                }
                dest += 320;
            }
        }
        dest = nominal + d[SKY_HEIGHT] * 320;
        for (int i = 0; i < 10 * 320; i += 4) {
            uint16_t words[4];
            memcpy(words, destination(p, dest + i - 320, 4), 8);
            memcpy(destination(p, dest + i, 4), words, 8);
        }
    }
}

void ki_layered_edge(uint16_t p[76800], const KiLayeredAsset *a, const KiLayeredView *v) {
    const int16_t *d = a->fields;
    if (!d[CLOUDS]) {
        return;
    }
    int nominal = (d[SKY_DEST] + (v->shake >> 1)) * 320;
    int dest = nominal + 319, src = nominal + 311;
    for (int col = 0; col < 4; ++col) {
        for (int repeat = 0; repeat < 3; ++repeat, --dest) {
            for (int row = 0; row < d[SKY_HEIGHT]; ++row) {
                int to = dest + row * 320, from = src + row * 320;
                if ((unsigned)to < 76800 && (unsigned)from < 76800) {
                    p[to] = p[from];
                }
            }
        }
        --src;
    }
}

static int64_t panorama_source(const KiLayeredAsset *a, const KiLayeredView *v) {
    /* c674 includes header bytes in a0; do not skip the panorama header. */
    return le32(source(a, 0x88600004, 4)) + ((a->fields[STRIDE] >> 2) - v->origin_x) * 2;
}

void ki_layered_blend(uint16_t p[76800], const KiLayeredAsset *a, const KiLayeredView *v) {
    const int16_t *d = a->fields;
    int direction = d[BLEND_HEIGHT] < 0 ? -1 : 1;
    int height = d[BLEND_HEIGHT] * direction;
    int dest = (d[BLEND_DEST] + (v->shake >> 1)) * 320;
    int64_t src = panorama_source(a, v) + d[BLEND_SOURCE] * d[STRIDE];
    /* Columns are independent: retain each first nonzero blend, in row order.
     * Validate contiguous rows once rather than revalidating each pixel. */
    uint8_t seen[320] = {0};
    for (int row = 0; row < height; ++row) {
        const uint8_t *raw = source(a, src + row * direction * d[STRIDE], 640);
        uint16_t *out = destination(p, dest + row * direction * 320, 320);
        for (int x = 0; x < 320; ++x) {
            unsigned color = le16(raw + x * 2);
            if (seen[x]) {
                out[x] = color;
            } else if (color) {
                out[x] = ((color & 0x7bde) + (out[x] & 0x7bde)) >> 1;
                seen[x] = 1;
            }
        }
    }
}

void ki_layered_panorama(uint16_t p[76800], const KiLayeredAsset *a, const KiLayeredView *v) {
    const int16_t *d = a->fields;
    int64_t src = panorama_source(a, v) + d[OPAQUE_SOURCE] * d[STRIDE];
    int dest = (d[OPAQUE_DEST] + (v->shake >> 1)) * 320;
    for (int row = 0; row < d[OPAQUE_HEIGHT]; ++row) {
        const uint8_t *raw = source(a, src + row * d[STRIDE], 640);
        int start = dest + row * 320;
        if ((unsigned)start <= 76800 - 320) {
            uint16_t *out = destination(p, start, 320);
            for (int x = 0; x < 320; ++x) {
                out[x] = le16(raw + x * 2);
            }
        } else {
            for (int x = 0; x < 320; ++x) {
                int index = start + x;
                if ((unsigned)index < 76800) {
                    p[index] = le16(raw + x * 2);
                }
            }
        }
    }
}
