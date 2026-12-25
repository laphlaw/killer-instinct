/* Loads the background and overlay assets for stage knockoff sequences. */
#include "fall_scene.h"
#include "movie.h"
#define KI_FX_BGR_SURFACE 1
#include "core/effects/hit_effects_render.h"
#include "core/stages.h"
#include <string.h>

static unsigned le32(const uint8_t *p) {
    return ki_fx_le16(p) | ki_fx_le16(p + 2) << 16;
}

static int offset(unsigned address, size_t n, size_t bytes, size_t *out) {
    if (address < 0x88600000) {
        return 0;
    }
    *out = address - 0x88600000;
    return *out <= bytes && n <= bytes - *out;
}

/* Normal RLE only; reject malformed row/run extents before rendering. */
static int frame_valid(const uint8_t *p, size_t bytes) {
    if (bytes < 8) {
        return 0;
    }
    unsigned height = ki_fx_le16(p + 6);
    if (!height || height > 1024) {
        return 0;
    }
    size_t at = 8;
    for (unsigned y = 0; y < height; ++y) {
        if (at >= bytes || !p[at] || p[at] > bytes - at) {
            return 0;
        }
        size_t end = at + p[at];
        ++at;
        while (at < end) {
            if (end - at < 3) {
                return 0;
            }
            unsigned count = p[at + 2];
            at += 3;
            if (count > end - at) {
                return 0;
            }
            at += count;
        }
    }
    return 1;
}

typedef struct {
    const uint8_t *body;
    size_t bytes, palette, group, image[3];
    unsigned frames;
} FallHeader;

static int fall_header(FallHeader *out, const void *data, size_t bytes, unsigned stage) {
    const uint8_t *p = data;
    if (!p || bytes < 4084 || stage < KI1_STAGE_CASTLE_ROOFTOP || stage > KI1_STAGE_SKY_PLATFORM ||
        le32(p) != 0x4c46494b || le32(p + 4) != 1 || le32(p + 8) != bytes ||
        le32(p + 12) != stage || le32(p + 16) != 32 || le32(p + 20) != 160 || le32(p + 24) != 224 ||
        le32(p + 28) != 4064) {
        return 0;
    }
    const uint8_t *b = p + 4064;
    size_t n = bytes - 4064, palette, group, image[3];
    if (!offset(le32(b), 256, n, &palette) || !offset(le32(b + 4), 8, n, &group)) {
        return 0;
    }
    for (unsigned i = 0; i < 3; ++i) {
        if (!offset(le32(b + 8 + i * 4), 0, n, &image[i])) {
            return 0;
        }
    }
    if (image[0] >= image[1] || image[1] >= image[2]) {
        return 0;
    }
    unsigned frames = ki_fx_le16(b + group + 2);
    if (frames != ki_projected_fall_overlay_frames(stage) || group + 8 + (size_t)frames * 4 > n) {
        return 0;
    }
    size_t group_bytes = le32(b + group + 4);
    if (group_bytes > n - group) {
        return 0;
    }
    /*14850 never draws the final table entry; it is a sentinel, not RLE. */
    for (unsigned i = 0; i < frames - 1; ++i) {
        size_t at = le32(b + group + 8 + i * 4);
        if (at > group_bytes || group_bytes - at < 8 ||
            !frame_valid(b + group + at, group_bytes - at)) {
            return 0;
        }
    }
    out->body = b;
    out->bytes = n;
    out->palette = palette;
    out->group = group;
    out->frames = frames;
    memcpy(out->image, image, sizeof image);
    return 1;
}

int ki_fall_open(KiFallAsset *a, const void *data, size_t bytes, unsigned stage) {
    return ki_fall_open_with_service(a, data, bytes, stage, NULL);
}

int ki_fall_open_with_service(KiFallAsset *a, const void *data, size_t bytes, unsigned stage,
                              void (*service)(void)) {
    if (!a) {
        return 0;
    }
    FallHeader header;
    if (!fall_header(&header, data, bytes, stage)) {
        return 0;
    }
    const uint8_t *p = data, *b = header.body;
    size_t n = header.bytes, palette = header.palette, group = header.group;
    unsigned frames = header.frames;
    const size_t *image = header.image;
    memset(a, 0, sizeof(*a));
    a->packet = b;
    a->bytes = n;
    a->group = (uint32_t)group;
    a->frames = frames;
    a->stage = stage;
    for (unsigned i = 0; i < 128; ++i) {
        a->palette[i] = ki_fx_le16(b + palette + i * 2);
    }
    for (unsigned i = 0; i < 6 * 320; ++i) {
        a->second[i] = ki_fx_le16(p + 224 + i * 2);
    }
    for (unsigned i = 0; i < 2; ++i) {
        KiMovie m;
        if (!ki_movie_init(&m, b + image[i], image[i + 1] - image[i], p + 32, p + 160) ||
            m.frames != 1 ||
            ki_movie_frame_fall_with_service(&m, i ? a->second + 6 * 320 : a->first, i ? 240 : 480,
                                             service) != 1 ||
            m.width != 320 || m.height != (i ? 240 : 480)) {
            return 0;
        }
    }
    return 1;
}

/* Validate/publish presentation metadata without decoding or clearing images.
 * Entropy-image bytes are qualified by the externally bound lossless cache. */
int ki_fall_metadata_open(KiFallMetadata *out, const void *data, size_t bytes, unsigned stage) {
    if (!out) {
        return 0;
    }
    memset(out, 0, sizeof *out);
    FallHeader header;
    if (!fall_header(&header, data, bytes, stage)) {
        return 0;
    }
    const uint8_t *p = data, *b = header.body;
    for (unsigned i = 0; i < 2; ++i) {
        KiMovie movie;
        if (!ki_movie_init(&movie, b + header.image[i], header.image[i + 1] - header.image[i],
                           p + 32, p + 160) ||
            movie.frames != 1) {
            return 0;
        }
    }
    out->packet = b;
    out->bytes = header.bytes;
    out->group = (uint32_t)header.group;
    out->frames = header.frames;
    out->stage = stage;
    for (unsigned i = 0; i < 128; ++i) {
        out->palette[i] = ki_fx_le16(b + header.palette + i * 2);
    }
    return 1;
}

int ki_fall_metadata_apply(KiFallAsset *a, const KiFallMetadata *m) {
    if (!a || !m || !m->packet || !m->bytes || m->stage < KI1_STAGE_CASTLE_ROOFTOP ||
        m->stage > KI1_STAGE_SKY_PLATFORM ||
        m->frames != ki_projected_fall_overlay_frames(m->stage)) {
        return 0;
    }
    memset(a, 0, offsetof(KiFallAsset, first));
    a->packet = m->packet;
    a->bytes = m->bytes;
    a->group = m->group;
    a->frames = m->frames;
    a->stage = m->stage;
    memcpy(a->palette, m->palette, sizeof a->palette);
    size_t end = offsetof(KiFallAsset, stage) + sizeof a->stage;
    memset((uint8_t *)a + end, 0, sizeof *a - end);
    return 1;
}

const uint16_t *ki_fall_background_pixels(const KiFallAsset *a, const KiProjectedFallScene *s) {
    if (!a || !s || !s->disabled || !s->initialized || s->draw_background > 1 ||
        s->draw_scroll < 0 || s->draw_scroll > 240 || s->draw_shake % 2) {
        return NULL;
    }
    const uint16_t *base = s->draw_background ? a->second + 6 * 320 : a->first;
    int shift = s->draw_scroll * 320 + s->draw_shake / 2;
    int lower = s->draw_background ? -6 * 320 : 0,
        upper = s->draw_background ? (240 + 25) * 320 : 480 * 320;
    if (shift < lower || shift + 320 * 240 > upper) {
        return NULL;
    }
    return base + shift;
}

int ki_fall_background(uint16_t *p, const KiFallAsset *a, const KiProjectedFallScene *s) {
    const uint16_t *source = ki_fall_background_pixels(a, s);
    if (!p || !source) {
        return 0;
    }
    memcpy(p, source, 320 * 240 * sizeof(*p));
    return 1;
}

static int fall_overlay(uint16_t *p, const KiFallAsset *a, const KiProjectedFallScene *s,
                        int rgba) {
    if (!p || !a || !s || !s->disabled) {
        return 0;
    }
    if (!s->draw_overlay) {
        return 1;
    }
    if (s->draw_overlay_frame < 0 || (unsigned)s->draw_overlay_frame >= a->frames - 1) {
        return 0;
    }
    size_t at = a->group + le32(a->packet + a->group + 8 + s->draw_overlay_frame * 4);
    if (at > a->bytes || a->bytes - at < 8) {
        return 0;
    }
    const KiProjectedFallParameters *q = ki_projected_fall_parameters(a->stage);
    KiHitEffectVisual v = {170 * 65536, q->overlay_y * 65536, 5376, 5376, 1, 0};
    ki_hit_effect_draw_rect_format(p, &v, a->packet + at, a->palette, 0, 320, 240, rgba);
    return 1;
}

int ki_fall_overlay(uint16_t *p, const KiFallAsset *a, const KiProjectedFallScene *s) {
    return fall_overlay(p, a, s, 0);
}

int ki_fall_overlay_rgba(uint16_t *p, const KiFallAsset *a, const KiProjectedFallScene *s) {
    return fall_overlay(p, a, s, 1);
}
