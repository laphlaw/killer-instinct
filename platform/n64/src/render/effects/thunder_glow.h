#pragma once

/* Spans store native palette offsets and no transparent lanes.
 * Draw four RGBA5551 pixels while preserving original BGR carries. */
static inline __attribute__((always_inline)) uint64_t
ki_thunder_glow_gather(const uint8_t *p, const uint16_t *palette, int d) {
#if defined(__mips__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    uintptr_t a, b, c, e;
    uint64_t result;
    if (d == 1) {
        __asm__(".set push\n\t"
                ".set noreorder\n\t"
                "lbu %[a],0(%[p])\n\t"
                "lbu %[b],1(%[p])\n\t"
                "lbu %[c],2(%[p])\n\t"
                "lbu %[e],3(%[p])\n\t"
                ".set pop"
                : [a] "=&r"(a), [b] "=&r"(b), [c] "=&r"(c), [e] "=&r"(e)
                : [p] "r"(p)
                : "memory");
    } else {
        __asm__(".set push\n\t"
                ".set noreorder\n\t"
                "lbu %[a],0(%[p])\n\t"
                "lbu %[b],-1(%[p])\n\t"
                "lbu %[c],-2(%[p])\n\t"
                "lbu %[e],-3(%[p])\n\t"
                ".set pop"
                : [a] "=&r"(a), [b] "=&r"(b), [c] "=&r"(c), [e] "=&r"(e)
                : [p] "r"(p)
                : "memory");
    }
    __asm__(".set push\n\t"
            ".set noreorder\n\t"
            "addu %[a],%[a],%[pal]\n\t"
            "addu %[b],%[b],%[pal]\n\t"
            "addu %[c],%[c],%[pal]\n\t"
            "addu %[e],%[e],%[pal]\n\t"
            "lhu %[a],0(%[a])\n\t"
            "lhu %[b],0(%[b])\n\t"
            "lhu %[c],0(%[c])\n\t"
            "lhu %[e],0(%[e])\n\t"
            "dsll32 %[a],%[a],16\n\t"
            "dsll32 %[b],%[b],0\n\t"
            "dsll %[c],%[c],16\n\t"
            "or %[a],%[a],%[b]\n\t"
            "or %[c],%[c],%[e]\n\t"
            "or %[result],%[a],%[c]\n\t"
            ".set pop"
            : [a] "+&r"(a), [b] "+&r"(b), [c] "+&r"(c), [e] "+&r"(e), [result] "=&r"(result)
            : [pal] "r"(palette)
            : "memory");
    return result & UINT64_C(0x7fff7fff7fff7fff);
#else
    uint64_t a = ki_group6_palette_byte(palette, p[0]);
    uint64_t b = ki_group6_palette_byte(palette, p[d]);
    uint64_t c = ki_group6_palette_byte(palette, p[d * 2]);
    uint64_t e = ki_group6_palette_byte(palette, p[d * 3]);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return ((a << 48) | (b << 32) | (c << 16) | e) & UINT64_C(0x7fff7fff7fff7fff);
#else
    return ((e << 48) | (c << 32) | (b << 16) | a) & UINT64_C(0x7fff7fff7fff7fff);
#endif
#endif
}

static inline __attribute__((always_inline)) void
ki_thunder_glow_rows(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *packed,
                     const uint16_t *palette, int lo, int hi, int bottom, int d) {
    const int x = (((v->screen_x_q16 >> 8) + 128) >> 8) - d * (int16_t)ki_fx_le16(packed);
    int y = (((v->screen_y_q16 >> 8) + 128) >> 8) + (int16_t)ki_fx_le16(packed + 2);
    const unsigned height = ki_fx_le16(packed + 6);
    const uint8_t *row = packed + 8;
    for (unsigned i = 0; i < height && y >= 0; ++i, --y) {
        const uint8_t *next = row + 2 + ki_fx_le16(row);
        if (y < bottom && y < 240) {
            uint16_t *dst = pixels + y * 320;
            for (const uint8_t *span = row + 2; span < next;) {
                const int origin = ki_fx_le16(span), count = ki_fx_le16(span + 2);
                const uint8_t *src = span + 4;
                span = src + count;
                const int first = d == 1 ? x + origin : x - origin - count + 1;
                const int last = first + count;
                int left = first > lo ? first : lo;
                const int right = last < hi ? last : hi;
                if (left >= right) {
                    continue;
                }
                src += d == 1 ? left - first : last - left - 1;
                while (left < right && (left & 3)) {
                    dst[left] =
                        ki_group6_edge_one(ki_group6_palette_byte(palette, *src), dst[left]);
                    ++left;
                    src += d;
                }
                for (; left + 3 < right; left += 4, src += d * 4) {
                    KiGroup6Quad *quad = (KiGroup6Quad *)(dst + left);
                    *quad = ki_group6_add_quad_swap(ki_thunder_glow_gather(src, palette, d), *quad);
                }
                for (; left < right; ++left, src += d) {
                    dst[left] =
                        ki_group6_edge_one(ki_group6_palette_byte(palette, *src), dst[left]);
                }
            }
        }
        row = next;
    }
}

typedef struct {
    uint32_t frame_mask;
    unsigned offset, compressed_bytes, decoded_bytes;
} KiThunderGlowPose;

#include "thunder_glow_data.h"

static const KiThunderGlowPose *ki_thunder_glow_cached_pose;
static pi_addr_t ki_thunder_glow_rom;
static unsigned ki_thunder_glow_rom_bytes;

enum { KI_THUNDER_GLOW_PREFIX = KI_EFFECT_FRAME_LINES * KI_EFFECT_FRAME_BYTES };

extern int ki_n64_media_lz4(const uint8_t *, size_t, uint8_t *, size_t);

static inline __attribute__((always_inline)) const uint8_t *
ki_thunder_glow_load(GroupSlot *slot, unsigned capacity, unsigned frame) {
    if (frame >= 32) {
        return NULL;
    }
    const uint32_t frame_bit = UINT32_C(1) << frame;
    const unsigned output_at = KI_THUNDER_GLOW_PREFIX + (-(uintptr_t)slot->data & 15u);
    const unsigned input_at = output_at + KI_THUNDER_GLOW_SCRATCH;
    for (unsigned i = 0; i < sizeof ki_thunder_glow_poses / sizeof *ki_thunder_glow_poses; ++i) {
        const KiThunderGlowPose *pose = &ki_thunder_glow_poses[i];
        if (!(pose->frame_mask & frame_bit)) {
            continue;
        }
        const unsigned transfer = (pose->compressed_bytes + 8 + 1) & ~1u;
        const unsigned cache_bytes = (transfer + 15) & ~15u;
        if (capacity < input_at + cache_bytes) {
            return NULL;
        }
        if (!ki_thunder_glow_rom) {
            const char *path = "/zz-thunder-glow.bin";
            const pi_addr_t address = dfs_rom_addr(path);
            const int size = dfs_rom_size(path);
            if (!address || (address & 1) || size <= 0) {
                return NULL;
            }
            ki_thunder_glow_rom = address;
            ki_thunder_glow_rom_bytes = (unsigned)size;
        }
        if (pose->offset + transfer > ki_thunder_glow_rom_bytes) {
            return NULL;
        }
        uint8_t *output = slot->data + output_at;
        if (pose == ki_thunder_glow_cached_pose) {
            return output;
        }

        /* Preserve the three frame-cache lines. A resident whole group can
         * extend beyond them and must give up ownership before we write. */
        if (slot->group && slot->group->bytes > KI_THUNDER_GLOW_PREFIX) {
            slot->group = NULL;
        }
        frost_resident = false;
        uint8_t *input = slot->data + input_at;
        data_cache_hit_writeback_invalidate(input, cache_bytes);
        const uint64_t ticket = dma_read_async(input, ki_thunder_glow_rom + pose->offset, transfer);
        dma_wait_started(ticket);
        const int decoded =
            ki_n64_media_lz4(input, pose->compressed_bytes, output, pose->decoded_bytes);
        dma_wait_finished(ticket);
        ki_assert(decoded == (int)pose->decoded_bytes, "Thunder glow span decompression failed");
        ki_thunder_glow_cached_pose = pose;
        return output;
    }
    return NULL;
}

static inline bool ki_thunder_glow_draw(uint16_t *pixels, const KiHitEffectVisual *visual,
                                        const KiFighterGroup *group, unsigned frame,
                                        const uint16_t *palette, int left, int right, int bottom) {
    if (group->offset != KI_THUNDER_GLOW_GROUP_OFFSET ||
        group->bytes != KI_THUNDER_GLOW_GROUP_BYTES || visual->scale_x != 4096 ||
        visual->scale_y != 4096 || !ki_n64_additive_rect_supported(visual)) {
        return false;
    }
    const uint8_t *pose = ki_thunder_glow_load(&effect_slots[0], effect_group_capacity, frame);
    if (!pose) {
        return false;
    }
    if (left < 0) {
        left = 0;
    }
    if (right > 320) {
        right = 320;
    }
    if (visual->facing > 0) {
        ki_thunder_glow_rows(pixels, visual, pose, palette, left, right, bottom, 1);
    } else {
        ki_thunder_glow_rows(pixels, visual, pose, palette, left, right, bottom, -1);
    }
    return true;
}

static const uint8_t *load_effect_frame(const KiFighterGroup *group, unsigned frame);

/* Resolve the packed pose before fetching original sprite data. Keep the
 * wide painter out of the ordinary fighter instruction layout. */
static __attribute__((noipa, section("keep.text.ki_thunder_glow_or_unity"))) void
ki_thunder_glow_or_unity(uint16_t *pixels, const KiHitEffectVisual *visual,
                         const KiFighterGroup *group, unsigned frame, const uint16_t *palette,
                         int left, int right, int bottom, bool large_ordinary_glow) {
    if (!coliseum_body_scope &&
        ki_thunder_glow_draw(pixels, visual, group, frame, palette, left, right, bottom)) {
        return;
    }
    const uint8_t *pose = load_effect_frame(group, frame);
    if (large_ordinary_glow &&
        ki_large_fighter_glow_draw(pixels, visual, pose, palette, left, right, bottom)) {
        return;
    }
    ki_n64_flat_glow_unity(pixels, visual, pose, palette, left, right, bottom);
}
