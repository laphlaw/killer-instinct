/* Danger tint, screen flash and the RSP effect tint. Private section of raw_fighters.c. */

/* Keep the original low-word-first lane order, including cross-pixel borrows. */
static inline uint64_t ki_pass_reverse_words(uint64_t x) {
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return (x << 48) | ((x & UINT64_C(0x00000000ffff0000)) << 16) |
           ((x >> 16) & UINT64_C(0x00000000ffff0000)) | (x >> 48);
#else
    return x;
#endif
}

static inline uint64_t ki_pass_pack(const uint16_t *p, unsigned bgr) {
    uint64_t x;
    memcpy(&x, p, 8);
    x = ki_pass_reverse_words(x);
    if (bgr) {
        return x;
    }
    return ((x >> 11) & UINT64_C(0x001f001f001f001f)) | ((x >> 1) & UINT64_C(0x03e003e003e003e0)) |
           ((x << 9) & UINT64_C(0x7c007c007c007c00));
}

static inline void ki_pass_store(uint16_t *p, uint64_t x, unsigned bgr) {
    if (!bgr) {
        x = ((x & UINT64_C(0x001f001f001f001f)) << 11) | ((x & UINT64_C(0x03e003e003e003e0)) << 1) |
            ((x & UINT64_C(0x7c007c007c007c00)) >> 9) | UINT64_C(0x0001000100010001);
    }
    x = ki_pass_reverse_words(x);
    memcpy(p, &x, 8);
}

/* 017e4/0153c packed subtraction before actors; retain cross-pixel borrows. */
DEFINE_RSP_UCODE(rsp_effect_tint);
static uint32_t effect_tint_overlay;

void ki_n64_effect_tint_release(void) {
    if (!effect_tint_overlay) {
        return;
    }
    rspq_wait();
    rspq_overlay_unregister(effect_tint_overlay);
    effect_tint_overlay = 0;
}

static bool effect_tint_available(void) {
    return effect_tint_overlay || ki_n64_rsp_overlay_slot_available();
}

static bool effect_tint_init(void) {
    if (!effect_tint_overlay) {
        if (!effect_tint_available()) {
            return false;
        }
        rspq_init();
        effect_tint_overlay = rspq_overlay_register(&rsp_effect_tint);
    }
    return true;
}

static bool effect_tint_rsp(KiSurface *frame, uint16_t *pixels, unsigned delta) {
    if (ki_feedback_region_mode || !delta || ((uintptr_t)pixels & 15) || frame->width != 320 ||
        frame->height != 240 || frame->stride != 640) {
        return false;
    }
    if (!effect_tint_init()) {
        return false;
    }
    unsigned step = delta >> 10;
    const bool equal_green_blue = step && delta == step * 0x420;
    unsigned mode = 0;
    if (equal_green_blue) {
        if (!surface_bgr) {
            mode = 1;
        } else if (step <= 7) {
            mode = 6;
        }
    }
    rspq_write(effect_tint_overlay, 0, PhysicalAddr(pixels),
               delta | (surface_bgr << 16) | (mode << 17), PhysicalAddr(pixels));
    rspq_wait();
    return true;
}

bool ki_n64_flash_convert_allowed(const uint16_t *bgr, const uint16_t *rgba, unsigned level) {
    uintptr_t src = PhysicalAddr(bgr), dst = PhysicalAddr(rgba);
    uintptr_t distance = src > dst ? src - dst : dst - src;
    return level && level < 29 && !ki_feedback_region_mode && !((src | dst) & 15) &&
           distance >= 320 * 240 * 2 && effect_tint_available();
}

void ki_n64_flash_convert(const uint16_t *bgr, uint16_t *rgba, unsigned level) {
    assert(ki_n64_flash_convert_allowed(bgr, rgba, level));
    bool registered = effect_tint_init();
    assert(registered);
    data_cache_hit_writeback(CachedAddr(bgr), 320 * 240 * 2);
    data_cache_hit_writeback_invalidate(CachedAddr(rgba), 320 * 240 * 2);
    rspq_write(effect_tint_overlay, 0, PhysicalAddr(bgr), level | (1U << 16) | (3U << 17),
               PhysicalAddr(rgba));
    rspq_wait();
}

bool ki_n64_bgr_danger_to_rgba(const uint16_t *source, uint16_t *destination, unsigned level) {
    enum { frame_bytes = 320 * 240 * 2 };

    const uintptr_t src = PhysicalAddr(source), dst = PhysicalAddr(destination);
    const uintptr_t distance = src > dst ? src - dst : dst - src;
    if (ki_feedback_region_mode || !level || level > 7 || ((src | dst) & 15) ||
        distance < frame_bytes) {
        return false;
    }
    if (!effect_tint_init()) {
        return false;
    }
    data_cache_hit_writeback(CachedAddr(source), frame_bytes);
    data_cache_hit_writeback_invalidate(CachedAddr(destination), frame_bytes);
    rspq_write(effect_tint_overlay, 0, src, level * 0x420 | (1U << 16) | (7U << 17), dst);
    rspq_wait();
    return true;
}

bool ki_n64_danger_tint_queue(const uint16_t *source, uint16_t *destination, unsigned level) {
    uintptr_t src = PhysicalAddr(source), dst = PhysicalAddr(destination);
    uintptr_t distance = src > dst ? src - dst : dst - src;
    if (ki_feedback_region_mode || !level || level > 7 || ((src | dst) & 15) ||
        (src != dst && distance < 153600)) {
        return false;
    }
    if (!effect_tint_init()) {
        return false;
    }
    /* Both surfaces are GPU-owned, and the caller waits for the stage
     * producer before queueing the tint. The source is read-only. */
    data_cache_hit_invalidate(CachedAddr(destination), 153600);
    rspq_write(effect_tint_overlay, 0, src, level * 0x420 | (1U << 17), dst);
    rspq_flush();
    return true;
}

bool ki_n64_danger_tint_to(const uint16_t *source, uint16_t *destination, unsigned level) {
    if (!ki_n64_danger_tint_queue(source, destination, level)) {
        return false;
    }
    rspq_wait();
    return true;
}

static bool effect_flash_fill(KiSurface *frame, uint16_t *pixels, unsigned level) {
    if (ki_feedback_region_mode || ((uintptr_t)pixels & 63) || frame->width != 320 ||
        frame->height != 240 || frame->stride != 640) {
        return false;
    }
    data_cache_hit_invalidate(pixels, 320 * 240 * 2);
    surface_t target = surface_make_linear(pixels, FMT_RGBA16, 320, 240);
    rdpq_attach(&target, NULL);
    rdpq_set_mode_fill(color_from_packed16(from_bgr(level)));
    rdpq_fill_rectangle(0, 0, 320, 240);
    rdpq_detach_wait();
    return true;
}

static void tint_pixels(KiSurface *frame, unsigned delta, bool saturate_danger) {
    surface_bgr = KI_SURFACE_BGR(frame);
    uint16_t *pixels = ki_cpu_address(frame->buffer);
    ki_cpu_read_begin(pixels, frame->stride * frame->height);
    /* Riptor holds a maximum subtraction after the actors. Even with an
     * incoming borrow every 15-bit color goes to opaque black. */
    if (delta == 0x7fff && !surface_bgr && effect_flash_fill(frame, pixels, 0)) {
        return;
    }
    unsigned command = delta ? delta : (1U << 19);
    if (delta && saturate_danger && !surface_bgr) {
        /* Native RGBA saturation avoids the packed cross-pixel borrow.
         * During Danger it can lower green or blue by one step. */
        command |= 8U << 17;
    }
    if (effect_tint_rsp(frame, pixels, command)) {
        return;
    }
    if (!delta) {
        /* The original zero-strength pass still normalizes the unused bit. */
        const uint64_t keep = surface_bgr ? UINT64_C(0x7fff7fff7fff7fff) : UINT64_MAX;
        const uint64_t set = surface_bgr ? 0 : UINT64_C(0x0001000100010001);
        for (int y = 0; y < frame->height; ++y) {
            if (!ki_feedback_region_row(y)) {
                continue;
            }
            for (int x = 0; x < 320; x += 4) {
                uint16_t *p = pixels + y * 320 + x;
                uint64_t word;
                memcpy(&word, p, sizeof word);
                word = (word & keep) | set;
                memcpy(p, &word, sizeof word);
            }
        }
    } else {
        const uint64_t sub = delta * UINT64_C(0x0001000100010001);
        const uint64_t lanes = UINT64_C(0x7bdf7bdf7bdf7bdf);
        for (int y = 0; y < frame->height; ++y) {
            if (!ki_feedback_region_row(y)) {
                continue;
            }
            for (int x = 0; x < 320; x += 4) {
                uint16_t *p = pixels + y * 320 + x;
                uint64_t src = ki_pass_pack(p, surface_bgr);
                uint64_t out = src - sub;
                uint64_t carry = ~((src ^ sub ^ out) | lanes);
                out += ~(carry | lanes);
                out &= carry - (carry >> 5);
                ki_pass_store(p, out, surface_bgr);
            }
        }
    }
    ki_cpu_write_end(pixels, frame->stride * frame->height);
}

static void draw_tint(KiSurface *frame, const KiFinishingState *f, unsigned danger,
                      bool saturate_danger) {
    unsigned level = f->tint, mask = f->tint_mask;
    if (level > 32) {
        return;
    }
    if (!level && !f->tint_target) {
        if (!danger) {
            return;
        }
        level = danger & 63;
        if (level >= 32) {
            level ^= 63;
        }
        mask = 0x7fe0;
    }
    const bool ordinary_danger = !f->tint && !f->tint_target && !f->type && !f->scene.phase &&
                                 !f->flash && !f->flash_draw && !f->cinematic[0].remaining &&
                                 !f->cinematic[1].remaining;
    tint_pixels(frame, ki_fighter_tint_delta(level, mask), saturate_danger && ordinary_danger);
}

void ki_fighters_tint_after_actors(KiSurface *frame, const KiFinishingState *f) {
    tint_pixels(frame, ki_fighter_tint_delta(f->tint, f->tint_mask), false);
}

void ki_fighters_tint(KiSurface *frame, const KiFinishingState *f, unsigned danger) {
    draw_tint(frame, f, danger, false);
}

void ki_n64_fighters_tint_native(KiSurface *frame, const KiFinishingState *f, unsigned danger) {
    draw_tint(frame, f, danger, true);
}

unsigned ki_fighter_frame(unsigned p) {
    return visual_frame[p];
}

/* 015ec: after the actor/particle pass, blue-channel saturating packed add;
 * levels29..31 replace the framebuffer with the original BGR555 value. */
static inline __attribute__((always_inline)) void effect_flash_rows(uint16_t *pixels,
                                                                    unsigned level, bool aligned) {
    if (aligned) {
        pixels = __builtin_assume_aligned(pixels, 8);
    }
    const uint64_t add = (uint64_t)level * UINT64_C(0x0001000100010001);
    const uint64_t lanes = UINT64_C(0x8420842084208420);
    if (level >= 29) {
        uint16_t color = from_bgr(level);
        uint64_t fill = color * UINT64_C(0x0001000100010001);
        for (int y = 0; y < 240; ++y) {
            if (!ki_feedback_region_row(y)) {
                continue;
            }
            for (int x = 0; x < 320; x += 4) {
                memcpy(pixels + y * 320 + x, &fill, sizeof fill);
            }
        }
    } else if (surface_bgr) {
        /* Original BGR buffers can contain bit 15. Keep their lane order and
         * any resulting cross-pixel carries. */
        for (int y = 0; y < 240; ++y) {
            if (!ki_feedback_region_row(y)) {
                continue;
            }
            for (int x = 0; x < 320; x += 4) {
                uint16_t *p = pixels + y * 320 + x;
                uint64_t src = ki_pass_pack(p, 1);
                uint64_t sum = src + add;
                uint64_t carry = (src ^ add ^ sum) & lanes;
                ki_pass_store(p, sum | (carry - (carry >> 5)), 1);
            }
        }
    } else {
        /* RGBA unpacks to 15 bits per pixel. Adding at most 28 cannot carry
         * out of a 16-bit lane, so host word order gives the same pixels. */
        for (int y = 0; y < 240; ++y) {
            if (!ki_feedback_region_row(y)) {
                continue;
            }
            for (int x = 0; x < 320; x += 4) {
                uint16_t *p = pixels + y * 320 + x;
                uint64_t word;
                memcpy(&word, p, sizeof word);
                uint64_t src = ((word >> 11) & UINT64_C(0x001f001f001f001f)) |
                               ((word >> 1) & UINT64_C(0x03e003e003e003e0)) |
                               ((word << 9) & UINT64_C(0x7c007c007c007c00));
                uint64_t sum = src + add;
                uint64_t carry = (src ^ add ^ sum) & lanes;
                uint64_t out = sum | (carry - (carry >> 5));
                word = ((out & UINT64_C(0x001f001f001f001f)) << 11) |
                       ((out & UINT64_C(0x03e003e003e003e0)) << 1) |
                       ((out & UINT64_C(0x7c007c007c007c00)) >> 9) | UINT64_C(0x0001000100010001);
                memcpy(p, &word, sizeof word);
            }
        }
    }
}

/* A solid flash replaces the whole aligned plane, including its alpha bits. */
void ki_fighters_flash(KiSurface *frame, unsigned level) {
    surface_bgr = KI_SURFACE_BGR(frame);
    if (!level) {
        return;
    }

    uint16_t *pixels = ki_cpu_address(frame->buffer);
    if (level >= 29 && effect_flash_fill(frame, pixels, level)) {
        return;
    }
    ki_cpu_read_begin(pixels, 320 * 240 * 2);
    if (level >= 29 && effect_tint_rsp(frame, pixels, from_bgr(level) | (5U << 17))) {
        return;
    }
    if (level < 29 && effect_tint_rsp(frame, pixels, level | (1U << 18))) {
        return;
    }
    if ((uintptr_t)pixels & 7) {
        effect_flash_rows(pixels, level, false);
    } else {
        effect_flash_rows(pixels, level, true);
    }
    ki_cpu_write_end(pixels, 320 * 240 * 2);
}
