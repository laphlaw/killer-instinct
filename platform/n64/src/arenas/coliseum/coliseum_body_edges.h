#pragma once

#include <stddef.h>

/* Reinterpret the existing patch storage without changing the backend ABI.
 * The packed word holds a 17-bit framebuffer offset, a 9-bit column for
 * mirrored draws, and two 2-bit coverage values in painter order. */
typedef struct __attribute__((may_alias)) {
    uint32_t geometry;
    uint16_t first;
    uint16_t second;
} ColiseumBodyEdge;

_Static_assert(sizeof(ColiseumBodyEdge) == 8, "compact edge ABI");
_Static_assert(sizeof(ColiseumBodyEdge) <= sizeof(KiN64BodyPatch), "edge plan fits patch storage");
_Static_assert(_Alignof(ColiseumBodyEdge) <= _Alignof(KiN64BodyTexture),
               "compact edge storage alignment");
_Static_assert(offsetof(KiN64BodyTexture, patches) % _Alignof(ColiseumBodyEdge) == 0,
               "compact edge storage offset");

static inline uint16_t coliseum_edge_source_term(unsigned native, unsigned coverage) {
    native &= 0xfffe;
    if (coverage == 1) {
        return (native & 0xe738) >> 2;
    }
    if (coverage == 2) {
        return (native & 0xf7bc) >> 1;
    }
    return native - ((native & 0xe738) >> 2);
}

static inline unsigned coliseum_edge_destination_term(unsigned native, unsigned coverage) {
    native &= 0xfffe;
    if (coverage == 1) {
        return native - ((native & 0xe738) >> 2);
    }
    if (coverage == 2) {
        return (native & 0xf7bc) >> 1;
    }
    return (native & 0xe738) >> 2;
}

static inline uint32_t coliseum_edge_geometry(unsigned line, unsigned col, unsigned alpha) {
    return (line + col) | (col << 17) | (alpha << 26);
}

static bool coliseum_body_plan_edges(KiN64BodyTexture *t, const uint8_t *raw, unsigned bytes,
                                     const uint16_t *palette, unsigned width, unsigned height) {
    t->ready = false;
    t->patch_count = 0;
    if (!raw || !palette || bytes < 8 || !width || width > 318 || !height || height > 240) {
        return false;
    }
    const unsigned pitch = (width + 9) & ~7u;
    if (pitch * height > KI_N64_BODY_PIXELS) {
        return false;
    }
    t->width = width + 2;
    t->height = height;
    t->pitch = pitch;
    t->facing = 1;
    memset(t->palette, 0, sizeof t->palette);
    for (unsigned i = 0; i < 128; ++i) {
        t->palette[i] = ki_body_rgba(palette[i]);
    }
    const uint8_t *p = raw + 8, *limit = raw + bytes;
    ColiseumBodyEdge *records = (ColiseumBodyEdge *)t->patches;
    unsigned used = 0, legacy_used = 0;
    for (unsigned src = 0; src < height; ++src) {
        if (p >= limit || !*p || *p > (unsigned)(limit - p)) {
            return false;
        }
        const uint8_t *end = p + *p;
        ++p;
        const unsigned line = (height - 1 - src) * 320;
        unsigned x = 0, previous_color = 0;
        bool previous = false, trailing = false;
        while (p < end) {
            if (end - p < 4) {
                return false;
            }
            const unsigned flags = p[0], skip = p[1], n = p[2];
            x += skip;
            if (!n || n > (unsigned)(end - p - 3) || x + n > width ||
                legacy_used + 2 > KI_N64_BODY_PATCHES) {
                return false;
            }
            const unsigned leading = (flags >> 1) & 3, tail = (flags >> 4) & 3;
            /* The reference leaves canceled edges in the patch array.
             * Retain its capacity check using the separate legacy count. */
            if (previous && !skip && trailing) {
                --used;
            }
            if (leading) {
                unsigned ci = p[3] >> 1;
                if (previous && skip == 1 && trailing) {
                    records[used - 1].geometry |= leading << 28;
                    records[used - 1].second = coliseum_edge_source_term(t->palette[ci], leading);
                } else {
                    if (previous && !skip) {
                        unsigned c = ki_fighter_body_blend(palette[ci], previous_color, leading);
                        records[used++] = (ColiseumBodyEdge){coliseum_edge_geometry(line, x, 0),
                                                             ki_body_rgba(c), 0};
                    } else {
                        records[used++] = (ColiseumBodyEdge){
                            coliseum_edge_geometry(line, x, leading),
                            coliseum_edge_source_term(t->palette[ci], leading), 0};
                    }
                    ++legacy_used;
                }
            }
            unsigned ci = p[2 + n] >> 1;
            trailing = tail != 0;
            if (tail) {
                records[used++] =
                    (ColiseumBodyEdge){coliseum_edge_geometry(line, x + n + 1, tail),
                                       coliseum_edge_source_term(t->palette[ci], tail), 0};
                ++legacy_used;
            }
            previous_color = palette[ci] & 32767;
            previous = true;
            x += n;
            p += 3 + n;
        }
    }
    t->patch_count = used;
    t->ready = true;
    return true;
}

static inline __attribute__((always_inline)) void
coliseum_body_replay_interior(uint16_t *origin, const ColiseumBodyEdge *p,
                              const ColiseumBodyEdge *end, bool reverse) {
    for (; p != end; ++p) {
        const unsigned word = p->geometry;
        int offset = (int)(word & 131071u);
        if (reverse) {
            offset -= 2 * (int)((word >> 17) & 511);
        }
        uint16_t *dst = origin + offset;
        unsigned a = (word >> 26) & 3;
        unsigned result = p->first;
        if (a) {
            result += coliseum_edge_destination_term(*dst, a);
            unsigned b = (word >> 28) & 3;
            if (b) {
                result = p->second + coliseum_edge_destination_term(result, b);
            }
        }
        *dst = result | 1;
    }
}

static void coliseum_body_draw_edges(KiN64BodyTexture *t, uint16_t *pixels, int x0, int y0,
                                     int facing) {
    const ColiseumBodyEdge *p = (const ColiseumBodyEdge *)t->patches, *end = p + t->patch_count;
    const int left = x0 + (facing < 0 ? 1 : -1), top = y0 - (int)t->height + 1;
    const int other = left + facing * ((int)t->width - 1);
    if (top >= 0 && y0 < 240 && (unsigned)left < 320 && (unsigned)other < 320) {
        uint16_t *origin = pixels + top * 320 + left;
        if (facing > 0) {
            coliseum_body_replay_interior(origin, p, end, false);
        } else {
            coliseum_body_replay_interior(origin, p, end, true);
        }
        return;
    }
    for (; p != end; ++p) {
        unsigned word = p->geometry, col = (word >> 17) & 511;
        int x = left + facing * (int)col, y = top + (int)(((word & 131071u) - col) / 320);
        if ((unsigned)x >= 320 || (unsigned)y >= 240) {
            continue;
        }
        uint16_t *dst = pixels + y * 320 + x;
        unsigned a = (word >> 26) & 3, result = p->first;
        if (a) {
            result += coliseum_edge_destination_term(*dst, a);
            unsigned b = (word >> 28) & 3;
            if (b) {
                result = p->second + coliseum_edge_destination_term(result, b);
            }
        }
        *dst = result | 1;
    }
}
