#include "flat_stage_load_audio.h"
#include "core/stages.h"
/* Private selected-sampling adapter. Original full decoder remains the off path. */
#include <libdragon.h>
#include <string.h>
#include "flat_stage.h"
#include "stage_decode_rsp.h"
DEFINE_RSP_UCODE(rsp_gather);
DEFINE_RSP_UCODE(rsp_gather_serial);
#include "background_controls.h"
static unsigned np_overlay_kind = ~0u;
static uint32_t np_overlay;
static unsigned np_bank_live, np_enabled = 0, np_active, np_bank_ok, np_last_mode = ~0u,
                              np_stats[8];
static const void *np_bank;
static KiStage *np_owner;
static unsigned np_bank_arena = ~0u;
static uint32_t np_fingerprint;

static uint32_t np_fnv(const void *p, unsigned n) {
    return ki_stage_load_bank_fingerprint(p, n);
}

static uint32_t np_expected(unsigned arena, unsigned bytes) {
    static const struct {
        unsigned arena, bytes;
        uint32_t fingerprint;
    } banks[] = {{3, 2342864, 0x180dcf49u},  {12, 2342864, 0x0ee575f1u}, {0, 2342864, 0x12657cefu},
                 {15, 2342864, 0x6d99d699u}, {10, 2342864, 0x77b78175u}, {14, 2342864, 0xd263a014u},
                 {1, 2342864, 0xa01a8c6fu},  {11, 2342864, 0x158cee35u}, {4, 2255120, 0x5c7fc041u},
                 {13, 1425984, 0x881d55c2u}, {2, 2344064, 0x8f17903du}};

    for (unsigned i = 0; i < 11; ++i) {
        if (banks[i].arena == arena && banks[i].bytes == bytes) {
            return banks[i].fingerprint;
        }
    }
    return 0;
}

extern void skull_chamber_exact_bank(KiStage *);
extern void skull_chamber_exact_close(void);
extern void skull_chamber_exact_apply(const KiStage *);

void nearest_stage_bank(KiStage *s) {
    ki_n64_bg_controls_loaded();
    skull_chamber_exact_bank(s);
    np_bank_live = 0;
    np_bank = s->cache;
    np_bank_arena = s->arena;
    uint32_t expected = np_expected(s->arena, s->cache_bytes);
    np_fingerprint = expected ? np_fnv(s->cache, s->cache_bytes) : 0;
    np_bank_ok = expected && ki_stage_load_matches_fingerprint(np_fingerprint, expected);
    np_bank_live = 1;
    ++np_stats[np_bank_ok ? 3 : 4];
}

void nearest_stage_init(void) {
    if (!np_enabled || !np_bank_ok) {
        return;
    }
    unsigned kind = ki_n64_bg_controls_get(KI_BG_PIPELINE);
    if (np_overlay && np_overlay_kind != kind) {
        rspq_wait();
        rspq_overlay_unregister(np_overlay);
        np_overlay = 0;
    }
    if (!np_overlay) {
        rspq_init();
        np_overlay = rspq_overlay_register(kind ? &rsp_gather : &rsp_gather_serial);
        np_overlay_kind = kind;
    }
}

void ki_stage_nearest_enable(unsigned enabled) {
    rspq_wait();
    np_enabled = enabled != 0;
}

unsigned ki_stage_nearest_active(void) {
    return np_active;
}

void ki_stage_nearest_stats(unsigned *out, unsigned n) {
    assert(n <= 8);
    memcpy(out, np_stats, n * sizeof(*out));
}

unsigned ki_stage_nearest_available(const KiStage *s) {
    return np_bank_live && s && s->arena == np_bank_arena && s->cache && s->cache == np_bank &&
           np_expected(s->arena, s->cache_bytes) && np_bank_ok;
}

void nearest_stage_sync(KiStage *s) {
    if (s->arena == KI1_STAGE_SKULL_CHAMBER) {
        skull_chamber_exact_apply(s);
    }
    unsigned active = np_enabled && ki_stage_nearest_available(s);
    if (np_owner != s || np_last_mode != active) {
        s->frame = s->scroll = -1;
        ++np_stats[5];
    }
    np_owner = s;
    np_last_mode = np_active = active;
}

static void np_relinquish(uint16_t *out) {
    uint8_t *p = CachedAddr(out);
    if ((uintptr_t)p & 15) {
        data_cache_hit_writeback(p - 8, 16);
        data_cache_hit_writeback(p + 153600 - 8, 16);
        data_cache_hit_invalidate(p - 8, 153616);
    } else if (np_bank_arena == KI1_STAGE_CASTLE_ENTRANCE ||
               np_bank_arena == KI1_STAGE_MOUNTAIN_TEMPLE ||
               np_bank_arena == KI1_STAGE_MOUNTAIN_SHRINE || np_bank_arena == KI1_STAGE_ALTAR ||
               np_bank_arena == KI1_STAGE_LAVA_BRIDGE ||
               np_bank_arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE) {
        /* Decode overwrites the whole aligned plane. Sweep resident cache lines
         * and publish dirty neighbors before submitting the decoder DMA. */
        data_cache_writeback_invalidate_all();
    } else {
        data_cache_hit_invalidate(p, 153600);
    }
}

void nearest_stage_decode(const uint16_t *keys, const uint32_t *refs, uint16_t *raw,
                          uint16_t *half) {
    if (!np_active) {
        ++np_stats[1];
        stage_decode_rsp_decode(keys, refs, raw, half);
        return;
    }
    ++np_stats[0];
    nearest_stage_init();
    ki_n64_bg_controls_decode(1, 3, np_overlay_kind, 6);
    assert(np_overlay && !((uintptr_t)raw & 7) && !((uintptr_t)refs & 7));
    data_cache_hit_writeback((void *)refs, 19200);
    np_relinquish(raw);
    for (unsigned band = 0; band < 60; ++band) {
        unsigned neighbor = band < 59 ? refs[(band + 1) * 80] : refs[4799] + 963;
        rspq_write(np_overlay, 6, PhysicalAddr(keys), PhysicalAddr(refs + band * 80),
                   PhysicalAddr(raw + band * 1280), PhysicalAddr(half + band * 1280),
                   keys[neighbor]);
    }
    rspq_flush();
}

void nearest_stage_close(void) {
    rspq_wait();
    skull_chamber_exact_close();
    np_bank_live = 0;
    if (np_overlay) {
        rspq_overlay_unregister(np_overlay);
        np_overlay = 0;
        ++np_stats[6];
    }
    np_owner = NULL;
    np_last_mode = ~0u;
    np_active = 0;
    stage_decode_rsp_close();
}

uint32_t ki_stage_nearest_validated_fingerprint(void) {
    return np_bank_ok ? np_fingerprint : 0u;
}
