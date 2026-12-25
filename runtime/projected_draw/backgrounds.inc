int ki_projected_flash_draw(uint16_t pixels[76800], unsigned level) {
    if (!pixels || level > 10) {
        return 0;
    }
    if (level == 10) {
        for (unsigned i = 0; i < 76800; ++i) {
            pixels[i] = UINT16_MAX;
        }
        return 1;
    }
    if (!level) {
        return 1;
    }
    static const uint16_t colors[10] = {3171,  6342,  9513,  12618, 25236,
                                        32635, 12618, 25236, 32635, 0};
    uint64_t add = colors[level];
    add |= add << 16;
    add |= add << 32;
    const uint64_t mask = UINT64_C(0x8420842084208420);
    for (unsigned i = 0; i < 76800; i += 4) {
        /* Original packed arithmetic advances from the first U16 lane upward.
         * Keep its cross-lane carries independent of the host byte order. */
        uint64_t value = (uint64_t)pixels[i] | (uint64_t)pixels[i + 1] << 16 |
                         (uint64_t)pixels[i + 2] << 32 | (uint64_t)pixels[i + 3] << 48;
        uint64_t sum = value + add, carry = ((value ^ add) ^ sum) & mask;
        sum -= carry;
        sum |= carry - (carry >> 5);
        pixels[i] = (uint16_t)sum;
        pixels[i + 1] = (uint16_t)(sum >> 16);
        pixels[i + 2] = (uint16_t)(sum >> 32);
        pixels[i + 3] = (uint16_t)(sum >> 48);
    }
    return 1;
}

int ki_projected_sky_platform_decode(uint16_t pixels[76800], const KiProjectedAsset *a,
                                     unsigned frame) {
    uint32_t address;
    if (!pixels || !a || a->original_stage != KI1_STAGE_SKY_PLATFORM || frame >= 50 ||
        !word(a, BASE + 0xa000 + frame * 4, &address) || address < BASE) {
        return 0;
    }
    size_t offset = (size_t)(address - BASE) + 4;
    unsigned count = 0;
    uint16_t color = 0;
    for (unsigned i = 0; i < 38400; ++i) {
        if (!count) {
            if (offset > a->bytes || a->bytes - offset < 3) {
                return 0;
            }
            count = (unsigned)a->bundle[offset] + 1;
            color = (uint16_t)((unsigned)a->bundle[offset + 1] << 8 | a->bundle[offset + 2]);
            offset += 3;
        }
        pixels[38400 + i] = color;
        --count;
    }
    for (unsigned y = 0; y < 120; ++y) {
        memcpy(pixels + (119 - y) * 320, pixels + (120 + y) * 320, 640);
    }
    return 1;
}

void ki_projected_palette9(uint16_t colors[16]) {
    float value[3] = {18.0f, 31.0f, 42.0f},
          step[3] = {(114.0f - 18.0f) / 15.0f, (183.0f - 31.0f) / 15.0f, (239.0f - 42.0f) / 15.0f};
    for (unsigned i = 0; i < 15; ++i) {
        int r = (int)lrintf(value[0]), g = (int)lrintf(value[1]), b = (int)lrintf(value[2]);
        colors[i] = (uint16_t)((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
        for (unsigned j = 0; j < 3; ++j) {
            value[j] += step[j];
        }
    }
    colors[15] = colors[14]; /* Source pads ten copies of the last generated word. */
}

/* Source140b0/18f6c: palette7 has64generated colors, unlike palette9's15.
 * Generated colors only; Desert Rooftop material dispatch binds both source guard ranges. */
void ki_projected_palette7(uint16_t colors[64]) {
    float value[3] = {61.0f, 45.0f, 19.0f},
          step[3] = {(115.0f - 61.0f) / 64.0f, (79.0f - 45.0f) / 64.0f, (32.0f - 19.0f) / 64.0f};
    for (unsigned i = 0; i < 64; ++i) {
        int r = (int)lrintf(value[0]), g = (int)lrintf(value[1]), b = (int)lrintf(value[2]);
        colors[i] = (uint16_t)((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
        for (unsigned j = 0; j < 3; ++j) {
            value[j] += step[j];
        }
    }
}

void ki_projected_palettes8(uint16_t colors[10][64]) {
    static const uint8_t endpoints[10][6] = {
        {142, 121, 92, 49, 46, 34},  {20, 10, 7, 92, 42, 29},   {69, 59, 42, 0, 0, 0},
        {36, 19, 13, 92, 42, 29},    {0, 0, 0, 60, 80, 60},     {16, 18, 16, 68, 61, 54},
        {16, 18, 16, 132, 240, 161}, {61, 45, 19, 115, 79, 32}, {52, 24, 11, 87, 67, 30},
        {18, 31, 42, 114, 183, 239}};
    memset(colors, 0, 10 * 64 * sizeof **colors);
    for (unsigned row = 0; row < 10; ++row) {
        unsigned count = row == 0 || row == 7 ? 64 : 15;
        float value[3], step[3];
        for (unsigned j = 0; j < 3; ++j) {
            value[j] = endpoints[row][j];
            step[j] = ((float)endpoints[row][j + 3] - value[j]) / (float)count;
        }
        for (unsigned i = 0; i < count; ++i) {
            int r = (int)lrintf(value[0]), g = (int)lrintf(value[1]), b = (int)lrintf(value[2]);
            colors[row][i] = (uint16_t)((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
            for (unsigned j = 0; j < 3; ++j) {
                value[j] += step[j];
            }
        }
        for (unsigned i = count; i < 64 && i < count + 10; ++i) {
            colors[row][i] = colors[row][count - 1];
        }
    }
}

int ki_projected_palette7_open(KiProjectedPalette7 *out, const uint8_t *data, size_t bytes) {
    enum { file_words = 1296, retained_prefix = KI_PROJECTED_PALETTE7_WORDS - file_words };

    if (!out || !data || bytes != (file_words + 256) * 2) {
        return 0;
    }
    KiProjectedPalette7 result;
    uint16_t generated[10][64];
    /* Immutable graphics words at 0x8860efc0 through 0x8860efdf, immediately
     * before the shared palette asset. Thin triangles can sample this far back. */
    static const uint16_t source_prefix[retained_prefix] = {
        0x0202, 0xfafa, 0x0202, 0x0202, 0x2436, 0x2628, 0x1818, 0x3838,
        0x0612, 0x7612, 0xf8f8, 0xbcf8, 0x1032, 0x0204, 0xf88a, 0x2bf8,
    };
    memcpy(result.colors, source_prefix, sizeof source_prefix);
    for (unsigned i = 0; i < file_words; ++i) {
        result.colors[retained_prefix + i] =
            (uint16_t)((unsigned)data[i * 2] | (unsigned)data[i * 2 + 1] << 8);
    }
    for (unsigned i = 0; i < 256; ++i) {
        unsigned offset = (file_words + i) * 2;
        result.pulse[i] = (uint16_t)((unsigned)data[offset] | (unsigned)data[offset + 1] << 8);
    }
    ki_projected_palettes8(generated);
    for (unsigned row = 0; row < 10; ++row) {
        unsigned start = KI_PROJECTED_PALETTE7_PREFIX_WORDS + row * 128;
        unsigned count = row == 0 || row == 7 ? 64 : 15;
        for (unsigned i = 0; i < 10; ++i) {
            result.colors[start - 10 + i] = generated[row][0];
        }
        memcpy(result.colors + start, generated[row], count * sizeof(uint16_t));
        for (unsigned i = 0; i < 10; ++i) {
            result.colors[start + count + i] = generated[row][count - 1];
        }
    }
    *out = result;
    return 1;
}

static int screen8_image(const KiProjectedAsset *a, uint32_t address, unsigned width,
                         unsigned height, uint32_t *out) {
    uint32_t dimensions, zero;
    if (!word(a, address, &dimensions) || dimensions != (width | (height << 16)) ||
        !word(a, address + 4, &zero) || zero) {
        return 0;
    }
    size_t offset = (size_t)(address - BASE) + 8, bytes = (size_t)width * height * 2;
    if (offset > a->bytes || bytes > a->bytes - offset) {
        return 0;
    }
    *out = (uint32_t)offset;
    return 1;
}

int ki_projected_screen8_open(KiProjectedScreen8Asset *out, const KiProjectedAsset *a) {
    if (!out || !a || !a->bundle || a->original_stage != KI1_STAGE_DESERT_ROOFTOP) {
        return 0;
    }
    KiProjectedScreen8Asset result = {.source = a};
    uint32_t count, address, value;
    if (!word(a, a->root[13], &count) || count != 2) {
        return 0;
    }
    static const uint32_t background[2][6] = {{0, 8, 240, 960, 286, 0}, {1, 240, 32, 0, 0, 0}};
    for (unsigned i = 0; i < 2; ++i) {
        if (!word(a, a->root[13] + 4 + i * 4, &address)) {
            return 0;
        }
        for (unsigned j = 0; j < (i ? 3u : 6u); ++j) {
            if (!word(a, address + j * 4, &value) || value != background[i][j]) {
                return 0;
            }
        }
    }
    if (!word(a, BASE + 0xa180, &address) ||
        !screen8_image(a, address, 964, 240, &result.background)) {
        return 0;
    }
    /* Source's chunked wrap reads four guard pixels. Validate their identity
     * before using equivalent pixel-wise logical960column wrapping. */
    for (unsigned y = 0; y < 240; ++y) {
        const uint8_t *row = a->bundle + result.background + y * 964 * 2;
        if (memcmp(row, row + 960 * 2, 8)) {
            return 0;
        }
    }
    for (unsigned i = 0; i < 4; ++i) {
        if (!word(a, BASE + 0xa100 + i * 4, &address) ||
            !screen8_image(a, address, 320, 51, &result.overlay[i])) {
            return 0;
        }
    }
    if (!word(a, a->root[16], &count) || count != 3) {
        return 0;
    }
    const uint32_t positions[3] = {160, 680, 320};
    for (unsigned i = 0; i < 3; ++i) {
        if (!word(a, a->root[16] + 4 + i * 4, &address)) {
            return 0;
        }
        const uint32_t expected[14] = {
            positions[i], i == 2 ? 80 : 75, 186, 0, 0, 0, 0, 0, 0, 0, 3, 1, 320, 51};
        for (unsigned j = 0; j < 14; ++j) {
            if (!word(a, address + j * 4, &value) || value != expected[j]) {
                return 0;
            }
        }
    }
    *out = result;
    return 1;
}

int ki_projected_screen8_background(uint16_t pixels[76800], const KiProjectedScreen8Asset *a,
                                    const KiProjectedScreen8 *s) {
    if (!pixels || !a || !a->source || !s ||
        a->source->original_stage != KI1_STAGE_DESERT_ROOFTOP) {
        return 0;
    }
    int top = 8 + s->vertical_shift, pan = s->pan % 960;
    if (pan < 0) {
        pan += 960;
    }
    if (top > 0) {
        unsigned rows = top >= 240 ? 239u : (unsigned)top;
        memset(pixels, 0, rows * 640);
    }
    for (int y = top < 0 ? 0 : top; y < 240 && y < top + 240; ++y) {
        const uint8_t *row = a->source->bundle + a->background + (size_t)(y - top) * 964 * 2;
        for (unsigned x = 0; x < 320; ++x) {
            unsigned column = ((unsigned)pan + x) % 960;
            pixels[y * 320 + x] = (uint16_t)(row[column * 2] | (unsigned)row[column * 2 + 1] << 8);
        }
    }
    /* Source18bb8 second record fills from240+vertical shift, clamped at0. */
    int solid = 240 + s->vertical_shift;
    if (solid < 0) {
        solid = 0;
    }
    for (int y = solid; y < 240; ++y) {
        for (unsigned x = 0; x < 320; ++x) {
            pixels[y * 320 + x] = 32;
        }
    }
    return 1;
}

static void screen_packed_overlay(uint16_t pixels[76800], const uint8_t *source, int center,
                                  int y) {
    int left = center - 160, height = 51, width = 320;
    if (y + height <= 0 || left >= 320 || left + width <= 0 || y > 239 - height) {
        return;
    }
    if (y < 0) {
        height += y;
        source += (size_t)(-y) * 320 * 2;
        y = 0;
    }
    int aligned = left & ~3, clipped = 0;
    if (aligned < 0) {
        clipped = -aligned;
        width += aligned;
        source += (size_t)clipped * 2;
        aligned = 0;
    }
    if (aligned + width > 320) {
        int delta = 320 - aligned - width;
        width += delta;
        clipped -= delta;
    }
    unsigned groups = (unsigned)width >> 2;
    for (int row = 0; row < height; ++row) {
        if (!ki_feedback_region_row(y + row)) {
            continue;
        }
        const uint8_t *src = source + (size_t)row * 320 * 2;
        for (unsigned group = 0; group < groups; ++group) {
            const uint8_t *bytes = src + group * 8;
            /* Source pixels are LE16, and the original packed arithmetic
             * orders the leftmost pixel in the low16 bits. Build that exact
             * word on either CPU endian; native64-bit loads reverse lanes on
             * big-endian hosts. Keep whole-word carries, including bit15. */
            uint64_t color = (uint64_t)ki_fx_le16(bytes) | (uint64_t)ki_fx_le16(bytes + 2) << 16 |
                             (uint64_t)ki_fx_le16(bytes + 4) << 32 |
                             (uint64_t)ki_fx_le16(bytes + 6) << 48;
            if (!color) {
                continue;
            }
            uint16_t *pixel = pixels + (y + row) * 320 + aligned + group * 4;
            uint64_t dest = (uint64_t)pixel[0] | (uint64_t)pixel[1] << 16 |
                            (uint64_t)pixel[2] << 32 | (uint64_t)pixel[3] << 48;
            uint64_t sum = dest + color,
                     carry = ((dest ^ color) ^ sum) & UINT64_C(0x8420842084208420);
            uint64_t result = sum - carry;
            carry -= carry >> 5;
            result |= carry;
            for (unsigned lane = 0; lane < 4; ++lane) {
                pixel[lane] = (uint16_t)(result >> (lane * 16));
            }
        }
    }
}

int ki_projected_screen8_overlay(uint16_t pixels[76800], const KiProjectedScreen8Asset *a,
                                 const KiProjectedScreen8 *s, unsigned object) {
    if (!pixels || !a || !a->source || !s || object >= 3 ||
        a->source->original_stage != KI1_STAGE_DESERT_ROOFTOP) {
        return 0;
    }
    unsigned phase = (unsigned)s->center[object] & 3;
    screen_packed_overlay(pixels, a->source->bundle + a->overlay[phase], s->center[object],
                          s->y[object]);
    return 1;
}

/* Original opaque RLE frame. Validate every row before handing immutable bytes
 * to the shared blitter; failed asset opens leave the caller's owner intact. */
static int sprite_frame_valid(const KiProjectedAsset *a, uint32_t start, uint32_t end) {
    if (end <= start || end > a->bytes || end - start < 8) {
        return 0;
    }
    const uint8_t *raw = a->bundle + start;
    unsigned height = ki_fx_le16(raw + 6);
    if (!height || height > 240 || !ki_fx_le16(raw + 4) || ki_fx_le16(raw + 4) > 320) {
        return 0;
    }
    size_t row = start + 8;
    for (unsigned y = 0; y < height; ++y) {
        if (row >= end) {
            return 0;
        }
        unsigned bytes = a->bundle[row];
        if (!bytes || bytes > end - row) {
            return 0;
        }
        size_t p = row + 1, limit = row + bytes;
        while (p < limit) {
            if (limit - p < 3) {
                return 0;
            }
            unsigned count = a->bundle[p + 2];
            if (count > limit - p - 3) {
                return 0;
            }
            p += 3 + count;
        }
        row = limit;
    }
    return 1;
}

static int screen7_glow_valid(const KiProjectedAsset *a, uint32_t start, uint32_t end) {
    if (end <= start || end > a->bytes || end - start < 8) {
        return 0;
    }
    const uint8_t *raw = a->bundle + start;
    unsigned height = ki_fx_le16(raw + 6);
    if (!height || height > 240 || !ki_fx_le16(raw + 4) || ki_fx_le16(raw + 4) > 320) {
        return 0;
    }
    size_t row = start + 8;
    for (unsigned y = 0; y < height; ++y) {
        if (row >= end) {
            return 0;
        }
        unsigned bytes = a->bundle[row];
        if (!bytes || bytes > end - row) {
            return 0;
        }
        /* Source1180c: skip byte then packed color/run bytes, zero separates
         * runs. A one-byte empty row is valid (the source's hidden glow). */
        size_t p = row + 1, limit = row + bytes;
        while (p < limit) {
            ++p;
            while (p < limit && a->bundle[p]) {
                ++p;
            }
            if (p < limit) {
                ++p;
            }
        }
        row = limit;
    }
    return 1;
}

int ki_projected_screen6_open(KiProjectedScreen6Asset *out, const KiProjectedAsset *a) {
    if (!out || !a || !a->bundle || a->original_stage != KI1_STAGE_CASTLE_ROOFTOP ||
        a->root[14] != 1) {
        return 0;
    }
    KiProjectedScreen6Asset result = {.source = a};
    uint32_t count, address, value;
    if (!word(a, a->root[13], &count) || count != 3 || !word(a, a->root[16], &count) ||
        count != 1) {
        return 0;
    }
    static const int32_t background[3][6] = {
        {0, 0, 100, 960, 428, 0}, {0, 100, 104, 960, 286, 192800}, {1, 204, 0, 0, 0, 0}};
    for (unsigned i = 0; i < 3; ++i) {
        if (!word(a, a->root[13] + 4 + i * 4, &address)) {
            return 0;
        }
        for (unsigned j = 0; j < (i == 2 ? 3u : 6u); ++j) {
            if (!word(a, address + j * 4, &value) || value != (uint32_t)background[i][j]) {
                return 0;
            }
        }
    }
    if (!word(a, BASE + 0xa180, &address) ||
        !screen8_image(a, address, 964, 204, &result.background)) {
        return 0;
    }
    for (unsigned y = 0; y < 204; ++y) {
        const uint8_t *row = a->bundle + result.background + y * 964 * 2;
        if (memcmp(row, row + 960 * 2, 8)) {
            return 0;
        }
    }
    if (!word(a, a->root[16] + 4, &address)) {
        return 0;
    }
    static const uint32_t descriptor[15] = {180, 35, 286, 2, 3, 3, 0, 0, 250, 0, 2, 13, 2, 2, 7};
    for (unsigned j = 0; j < 15; ++j) {
        if (!word(a, address + j * 4, &value) || value != descriptor[j]) {
            return 0;
        }
    }
    uint32_t group, header, size;
    if (!word(a, BASE + 0xa028, &group) || !word(a, group, &header) ||
        header != UINT32_C(0x00030002) || !word(a, group + 4, &size) || size < 20 || group < BASE ||
        group - BASE > a->bytes || size > a->bytes - (group - BASE)) {
        return 0;
    }
    for (unsigned f = 0; f < 3; ++f) {
        uint32_t start, end = size;
        if (!word(a, group + 8 + f * 4, &start) || (f < 2 && !word(a, group + 12 + f * 4, &end)) ||
            start < 20 || end <= start || end > size) {
            return 0;
        }
        result.frame[f] = group - BASE + start;
        result.end[f] = group - BASE + end;
        if (!screen7_glow_valid(a, result.frame[f], result.end[f])) {
            return 0;
        }
    }
    *out = result;
    return 1;
}

int ki_projected_screen6_background(uint16_t pixels[76800], const KiProjectedScreen6Asset *a,
                                    const KiProjectedScreen6 *s) {
    if (!pixels || !a || !a->source || !s ||
        a->source->original_stage != KI1_STAGE_CASTLE_ROOFTOP) {
        return 0;
    }
    const int top[2] = {0, 100}, height[2] = {100, 104};
    const unsigned offset[2] = {0, 192800};
    int first = s->vertical_shift;
    if (first > 0) {
        memset(pixels, 0, (first >= 240 ? 239u : (unsigned)first) * 640);
    }
    for (unsigned i = 0; i < 2; ++i) {
        int start = top[i] + s->vertical_shift, pan = s->pan[i] % 960;
        if (pan < 0) {
            pan += 960;
        }
        for (int y = start < 0 ? 0 : start; y < 240 && y < start + height[i]; ++y) {
            const uint8_t *row =
                a->source->bundle + a->background + offset[i] + (size_t)(y - start) * 964 * 2;
            for (unsigned x = 0; x < 320; ++x) {
                unsigned column = ((unsigned)pan + x) % 960;
                pixels[y * 320 + x] =
                    (uint16_t)(row[column * 2] | (unsigned)row[column * 2 + 1] << 8);
            }
        }
    }
    int solid = 204 + s->vertical_shift;
    if (solid < 0) {
        solid = 0;
    }
    for (int y = solid; y < 240; ++y) {
        memset(pixels + y * 320, 0, 640);
    }
    return 1;
}

int ki_projected_screen6_overlay(uint16_t pixels[76800], const KiProjectedScreen6Asset *a,
                                 const KiProjectedScreen6 *s) {
    if (!pixels || !a || !a->source || !s ||
        a->source->original_stage != KI1_STAGE_CASTLE_ROOFTOP || s->draw_frame < 0 ||
        s->draw_frame >= 3) {
        return 0;
    }
    if (!s->draw_enabled) {
        return 1;
    }
    /* Source34714 slot7 ->34b0c. Kind2 selects this additive table directly;
     * descriptor palette index2 is not read by16400 and has no valid pointer. */
    static const uint16_t light[32] = {0,     0,     1024,  2048,  3072,  3072,  4096,  5120,
                                       6144,  7168,  8192,  10240, 11296, 12320, 13344, 14369,
                                       15425, 17506, 18531, 20644, 21701, 22726, 24840, 25929,
                                       26954, 29068, 31214, 32337, 32371, 32470, 32569, 32668};
    KiHitEffectVisual v = {s->center * 65536, s->y * 65536, 4096, 4096, 1, 1};
    ki_hit_effect_draw_raw(pixels, &v, a->source->bundle + a->frame[s->draw_frame], light);
    return 1;
}

int ki_projected_screen7_open(KiProjectedScreen7Asset *out, const KiProjectedAsset *a) {
    if (!out || !a || !a->bundle || a->original_stage != KI1_STAGE_CHICAGO_ROOFTOP || a->root[14]) {
        return 0;
    }
    KiProjectedScreen7Asset result = {.source = a};
    uint32_t count, address, value;
    if (!word(a, a->root[13], &count) || count != 3 || !word(a, a->root[16], &count) ||
        count != 8) {
        return 0;
    }
    static const int32_t background[3][6] = {
        {0, -15, 74, 960, 428, 0}, {0, 59, 242, 960, 286, 142672}, {1, 301, 0, 0, 0, 0}};
    for (unsigned i = 0; i < 3; ++i) {
        if (!word(a, a->root[13] + 4 + i * 4, &address)) {
            return 0;
        }
        for (unsigned j = 0; j < (i == 2 ? 3u : 6u); ++j) {
            if (!word(a, address + j * 4, &value) || value != (uint32_t)background[i][j]) {
                return 0;
            }
        }
    }
    if (!word(a, BASE + 0xa180, &address) ||
        !screen8_image(a, address, 964, 320, &result.background)) {
        return 0;
    }
    for (unsigned y = 0; y < 320; ++y) {
        const uint8_t *row = a->bundle + result.background + y * 964 * 2;
        if (memcmp(row, row + 960 * 2, 8)) {
            return 0;
        }
    }
    /*160cc root15 has one live inset and one authored18-frame movie. */
    if (!word(a, a->root[15], &count) || count != 2 || !word(a, a->root[15] + 8, &address)) {
        return 0;
    }
    uint32_t live;
    if (!word(a, a->root[15] + 4, &live)) {
        return 0;
    }
    const uint32_t feedback_descriptor[3] = {0, 587, 90};
    for (unsigned j = 0; j < 3; ++j) {
        if (!word(a, live + j * 4, &value) || value != feedback_descriptor[j]) {
            return 0;
        }
    }
    const uint32_t monitor[9] = {1, 199, 105, 50, 34, 18, 10, 0, 0};
    for (unsigned j = 0; j < 9; ++j) {
        if (!word(a, address + j * 4, &value) || value != monitor[j]) {
            return 0;
        }
    }
    for (unsigned f = 0; f < 18; ++f) {
        uint32_t image, offset;
        if (!word(a, BASE + 0xa040 + f * 4, &image) || !screen8_image(a, image, 50, 34, &offset)) {
            return 0;
        }
    }
    for (unsigned i = 0; i < 4; ++i) {
        if (!word(a, BASE + 0xa100 + i * 4, &address) ||
            !screen8_image(a, address, 320, 51, &result.overlay[i])) {
            return 0;
        }
    }
    static const int32_t positions[8] = {360, 380, 67, 770, 790, 480, 360, 680},
                         height[8] = {75, 75, 62, 100, 100, 119, 75, 75},
                         duration[6] = {20, 15, 30, 20, 19, 19};
    static const unsigned body[6] = {1, 2, 3, 1, 1, 1}, glow[6] = {4, 5, 6, 4, 4, 4};
    for (unsigned i = 0; i < 8; ++i) {
        if (!word(a, a->root[16] + 4 + i * 4, &address)) {
            return 0;
        }
        const uint32_t expected[15] = {(uint32_t)positions[i],
                                       (uint32_t)height[i],
                                       i < 6 ? 286u : 186u,
                                       i < 6 ? 1u : UINT32_C(0x89f80180),
                                       i < 6 ? 2u : 0,
                                       i < 6 ? (uint32_t)duration[i] : 0,
                                       0,
                                       0,
                                       0,
                                       0,
                                       i < 6 ? 1u : 3u,
                                       i < 6 ? 0u : 1u,
                                       i < 6 ? body[i] : 320u,
                                       i < 6 ? glow[i] : 51u,
                                       1};
        for (unsigned j = 0; j < (i < 6 ? 15u : 14u); ++j) {
            if (!word(a, address + j * 4, &value) || value != expected[j]) {
                return 0;
            }
        }
    }
    uint32_t palette;
    if (!word(a, BASE + 0xa004, &palette) || palette < BASE || palette - BASE > a->bytes ||
        256 > a->bytes - (palette - BASE)) {
        return 0;
    }
    for (unsigned i = 0; i < 128; ++i) {
        const uint8_t *p = a->bundle + palette - BASE + i * 2;
        result.palette[i] = (uint16_t)(p[0] | (unsigned)p[1] << 8);
    }
    for (unsigned g = 0; g < 6; ++g) {
        uint32_t group, header, size;
        if (!word(a, BASE + 0xa024 + g * 4, &group) || !word(a, group, &header) ||
            header != (UINT32_C(0x00020003) + g % 3) || !word(a, group + 4, &size) || size < 16 ||
            group < BASE || group - BASE > a->bytes || size > a->bytes - (group - BASE)) {
            return 0;
        }
        for (unsigned f = 0; f < 2; ++f) {
            uint32_t start, end = size;
            if (!word(a, group + 8 + f * 4, &start) || (!f && !word(a, group + 12, &end)) ||
                start < 16 || end <= start || end > size) {
                return 0;
            }
            result.frame[g][f] = group - BASE + start;
            result.end[g][f] = group - BASE + end;
            if (!(g < 3 ? sprite_frame_valid(a, result.frame[g][f], result.end[g][f])
                        : screen7_glow_valid(a, result.frame[g][f], result.end[g][f]))) {
                return 0;
            }
        }
    }
    *out = result;
    return 1;
}

#include "runtime/projected_draw/screen7_background.inc"

int ki_projected_screen7_monitor_background(uint16_t pixels[76800],
                                            const KiProjectedScreen7Asset *a,
                                            const KiProjectedScreen7 *s, unsigned frame,
                                            unsigned installed) {
    return ki_projected_screen7_feedback_background(pixels, a, s, frame, installed, NULL, 0);
}

int ki_projected_screen7_background(uint16_t pixels[76800], const KiProjectedScreen7Asset *a,
                                    const KiProjectedScreen7 *s) {
    return ki_projected_screen7_monitor_background(pixels, a, s, 0, 0);
}

int ki_projected_screen7_overlay(uint16_t pixels[76800], const KiProjectedScreen7Asset *a,
                                 const KiProjectedScreen7 *s, unsigned object) {
    if (!pixels || !a || !a->source || !s || object >= 8 ||
        a->source->original_stage != KI1_STAGE_CHICAGO_ROOFTOP || s->draw_frame[object] < 0 ||
        s->draw_frame[object] >= 2) {
        return 0;
    }
    if (s->delay[object]) {
        return 1;
    }
    if (object >= 6) {
        unsigned phase = (unsigned)s->center[object] & 3;
        screen_packed_overlay(pixels, a->source->bundle + a->overlay[phase], s->center[object],
                              s->y[object]);
        return 1;
    }
    static const unsigned body[6] = {0, 1, 2, 0, 0, 0}, glow[6] = {3, 4, 5, 3, 3, 3};
    /* Source3478a, additive table slot1 selected by descriptor+38. */
    static const uint16_t red[32] = {0,  3,  4,  8,  10, 12, 14, 16, 18, 20, 22,
                                     24, 26, 28, 29, 30, 31, 31, 31, 31, 31, 31,
                                     31, 31, 31, 31, 31, 31, 31, 31, 31, 31};
    KiHitEffectVisual v = {s->center[object] * 65536, s->y[object] * 65536, 4096, 4096, 1, 0};
    unsigned frame = (unsigned)s->draw_frame[object];
    ki_hit_effect_draw_raw(pixels, &v, a->source->bundle + a->frame[body[object]][frame],
                           a->palette);
    v.additive = 1;
    ki_hit_effect_draw_raw(pixels, &v, a->source->bundle + a->frame[glow[object]][frame], red);
    return 1;
}
