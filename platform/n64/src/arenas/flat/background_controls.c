#include <libdragon.h>
#include <string.h>
#include "background_controls.h"
static unsigned requested[KI_BG_OPTION_COUNT] = {KI_BG_HALF_DOMAIN7, 1, 1, 1, 1};
extern bool ki_n64_bg_raw_storage(unsigned);
static unsigned refusal;
static unsigned epoch = 1, load_sequence, last[5], noted_epoch, noted_load, noted_signature = ~0u;

unsigned ki_n64_bg_controls_get(unsigned option) {
    assert(option < KI_BG_OPTION_COUNT);
    return requested[option];
}

bool ki_n64_bg_controls_try_set(unsigned option, unsigned value) {
    assert(option < KI_BG_OPTION_COUNT);
    assert(value < (option == KI_BG_HALF_MODE ? 3u : 2u));
    /* RAW is locked off. Refuse it before allocating, as a full heap always has:
     * the refusal, not the off state alone, selects the half-plane warp in
     * stage_interpolate. Remove "value||" to let free memory decide again. */
    if (option == KI_BG_RAW && (value || !ki_n64_bg_raw_storage(value))) {
        refusal = 1;
        if (requested[option]) {
            requested[option] = 0;
            ++epoch;
        }
        debugf("BG_OPTION_REFUSED option=%u value=%u bytes=32896 actual=0 epoch=%u\n", option,
               value, epoch);
        return false;
    }
    refusal = 0;
    if (requested[option] == value) {
        return true;
    }
    rspq_wait();
    requested[option] = value;
    ++epoch;
    debugf("BG_OPTION option=%u value=%u epoch=%u\n", option, value, epoch);
    return true;
}

void ki_n64_bg_controls_set(unsigned option, unsigned value) {
    (void)ki_n64_bg_controls_try_set(option, value);
}

unsigned ki_n64_bg_controls_error(void) {
    return refusal;
}

void ki_n64_bg_controls_preset(unsigned recommended) {
    /* Release the old renderer's allocation before a caller expands cache owners.
     * Root may retry recommended RAW after its coupled memory preset shrinks. */
    if (!recommended) {
        ki_n64_bg_controls_set(KI_BG_RAW, 0);
    }
    ki_n64_bg_controls_set(KI_BG_HALF_MODE, recommended ? 2 : 0);
    for (unsigned i = 1; i < KI_BG_OPTION_COUNT; ++i) {
        if (i != KI_BG_RAW) {
            ki_n64_bg_controls_set(i, recommended != 0);
        }
    }
    if (recommended) {
        ki_n64_bg_controls_set(KI_BG_RAW, 1);
    }
    debugf("BG_PRESET recommended=%u raw_actual=%u epoch=%u\n", recommended != 0,
           requested[KI_BG_RAW], epoch);
}

unsigned ki_n64_bg_controls_epoch(void) {
    return epoch;
}

unsigned ki_n64_bg_controls_actual(unsigned field) {
    assert(field < 5);
    return last[field];
}

void ki_n64_bg_controls_loaded(void) {
    ++load_sequence;
}

void ki_n64_bg_controls_decode(unsigned nearest, unsigned half, unsigned pipeline,
                               unsigned command) {
    last[0] = half;
    last[1] = pipeline;
    last[2] = nearest;
    last[3] = command;
    last[4] = load_sequence;
    unsigned signature = nearest | (half << 1) | (pipeline << 3) | (command << 4);
    if (noted_epoch != epoch || noted_load != load_sequence || noted_signature != signature) {
        noted_epoch = epoch;
        noted_load = load_sequence;
        noted_signature = signature;
        debugf("BG_DISPATCH load=%u epoch=%u nearest=%u half=%u pipeline=%u command=%u\n",
               load_sequence, epoch, nearest, half, pipeline, command);
    }
}

static unsigned fingerprint(const uint16_t *p, unsigned n) {
    unsigned h = 2166136261u;
    const uint8_t *b = (const uint8_t *)p;
    for (unsigned i = 0; i < n * 2; ++i) {
        h = (h ^ b[i]) * 16777619u;
    }
    return h;
}

static uint16_t half_original(uint16_t a, uint16_t b) {
    unsigned x = ((a >> 11) & 31) | ((a >> 1) & 992) | ((a & 62) << 9),
             y = ((b >> 11) & 31) | ((b >> 1) & 992) | ((b & 62) << 9);
    unsigned v = (((x + 0x421) & 0x7bde) + (y & 0x7bde)) >> 1;
    return ((v & 31) << 11) | ((v & 992) << 1) | ((v >> 9) & 62) | 1;
}

void ki_n64_bg_controls_audit(const KiStage *s) {
    if (!s || s->frame < 0 || !s->image.buffer || !s->half_pixels) {
        return;
    }
    rspq_wait();
    const uint16_t *p = CachedAddr(s->image.buffer), *h = s->half_pixels + 64;
    data_cache_hit_invalidate((void *)p, 153600);
    data_cache_hit_invalidate((void *)h, 153600);
    unsigned errors = 0;
    if (!last[2]) {
        for (unsigned i = 0; i < 76800; ++i) {
            errors += h[i] != half_original(p[i], p[i < 76799 ? i + 1 : i]);
        }
    }
    debugf("BG_AUDIT arena=%u frame=%d scroll=%d coarse=%08x half=%08x nearest=%u half_errors=%u "
           "epoch=%u\n",
           s->arena, s->frame, s->scroll, fingerprint(p, 76800), fingerprint(h, 76800), last[2],
           errors, epoch);
}
