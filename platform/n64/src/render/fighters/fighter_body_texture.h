#pragma once
#include "core/fighter_body.h"

enum {
    KI_N64_BODY_STANDARD_PIXELS = 24576,
    KI_N64_BODY_PIXELS = 24864,
    KI_N64_BODY_PATCHES = 1132,
};

typedef struct {
    uint16_t row, col, color0, color1, value;
    uint8_t coverage0, coverage1;
} KiN64BodyPatch;

typedef struct {
    _Alignas(16) uint8_t pixels[KI_N64_BODY_PIXELS];
    _Alignas(16) uint16_t palette[256];
    KiN64BodyPatch patches[KI_N64_BODY_PATCHES];
    unsigned width, height, pitch, patch_count;
    int facing;
    bool ready;
} KiN64BodyTexture;

void ki_n64_body_textures_bind(KiN64BodyTexture *storage);

static inline uint16_t ki_body_rgba(unsigned c) {
    return ((c & 31) << 11) | ((c & 992) << 1) | ((c >> 9) & 62) | 1;
}

static inline unsigned ki_body_bgr(unsigned c) {
    return ((c >> 11) & 31) | ((c >> 1) & 992) | ((c & 62) << 9);
}

bool ki_n64_body_texture_plan_raw(KiN64BodyTexture *, const uint8_t *, unsigned, const uint16_t *,
                                  unsigned, unsigned);
void ki_n64_body_texture_patch(KiN64BodyTexture *, uint16_t *, int, int, int);
