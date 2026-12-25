#include "flat_stage_load_audio.h"
#include <string.h>
#define stage_decode_rsp_decode original_stage_decode_rsp_decode
#include "stage_decode_rsp.h"
#include "platform/n64/src/diagnostics/boot_trace.h"
#include "core/stages.h"
#include <libdragon.h>

DEFINE_RSP_UCODE(rsp_stage_decode);
DEFINE_RSP_UCODE(rsp_original);
DEFINE_RSP_UCODE(rsp_fast);
#include "background_controls.h"

static uint32_t overlay_id;
static unsigned domain_fast;
static const uint16_t *domain_keys;
static unsigned bg_overlay_kind = ~0u;

static unsigned bg_requested_kernel(void) {
    unsigned h = ki_n64_bg_controls_get(KI_BG_HALF_MODE);
    return h == 0 ? 0 : h == 1 ? 1 : ki_n64_bg_controls_get(KI_BG_PIPELINE) ? 2 : 1;
}

static unsigned stage_decode_command(const uint16_t *k) {
    return ki_n64_bg_controls_get(KI_BG_HALF_MODE) == 2 && domain_fast && k == domain_keys ? 6 : 0;
}

void stage_decode_rsp_domain_set(const uint16_t *keys, unsigned enabled) {
    domain_keys = keys;
    domain_fast = enabled != 0;
}

static void bg_select_overlay(unsigned kind) {
    if (overlay_id && bg_overlay_kind == kind) {
        return;
    }
    rspq_init();
    if (overlay_id) {
        rspq_wait();
        rspq_overlay_unregister(overlay_id);
    }
    overlay_id = rspq_overlay_register(kind == 0   ? &rsp_original
                                       : kind == 1 ? &rsp_fast
                                                   : &rsp_stage_decode);
    bg_overlay_kind = kind;
}

void stage_decode_rsp_init(void) {
    bg_select_overlay(bg_requested_kernel());
}

void stage_decode_rsp_credits_half(const uint16_t *source, uint16_t *output) {
    assertf(!(((uintptr_t)source | (uintptr_t)output) & 15), "Unaligned credits canvas");
    bg_select_overlay(2);
    data_cache_writeback_invalidate_all();
    rspq_write(overlay_id, 7, PhysicalAddr(source), PhysicalAddr(output));
    rspq_wait();
}

static void stage_decode_reset(void) {
    domain_fast = 0;
    domain_keys = NULL;
}

#include "stage_decode.inc"

void stage_decode_rsp_rows_rgba(const uint16_t *source, uint16_t *output, const uint8_t rows[240],
                                KiRspRowsStats *stats) {
    enum { ROW_BYTES = 640, BYTES = 153600 };

    assertf(source && output && rows && stats, "Selected conversion requires buffers and rows");
    uintptr_t src = PhysicalAddr(source), dst = PhysicalAddr(output);
    assertf(!((src | dst) & 15), "Selected conversion buffers must be16-byte aligned");
    uintptr_t distance = src > dst ? src - dst : dst - src;
    assertf(distance >= BYTES, "Selected conversion requires disjoint buffers");
    *stats = (KiRspRowsStats){0};
    /* Each full640-byte row starts and ends on a16-byte cache line. Source
     * writeback preserves dirty composed input; destination WBInv prevents
     * later dirty evictions from overwriting DMA. Unselected lines stay owned
     * by the CPU. Use CachedAddr even when the API is passed a KSEG1 alias. */
    uint64_t start = get_ticks();
    for (unsigned y = 0; y < 240;) {
        if (!rows[y]) {
            ++y;
            continue;
        }
        unsigned first = y;
        while (y < 240 && rows[y]) {
            ++y;
        }
        unsigned bytes = (y - first) * ROW_BYTES;
        data_cache_hit_writeback(CachedAddr(source + first * 320), bytes);
        data_cache_hit_writeback_invalidate(CachedAddr(output + first * 320), bytes);
        stats->rows += y - first;
    }
    stats->cache_us = TIMER_MICROS(get_ticks() - start);
    if (!stats->rows) {
        return;
    }
    stage_decode_rsp_init();
    start = get_ticks();
    for (unsigned y = 0; y < 240;) {
        if (!rows[y]) {
            ++y;
            continue;
        }
        unsigned first = y;
        while (y < 240 && rows[y] && y - first < 4) {
            ++y;
        }
        rspq_write(overlay_id, 3, src + first * ROW_BYTES, dst + first * ROW_BYTES, y - first);
        ++stats->commands;
    }
    rspq_wait();
    stats->queue_us = TIMER_MICROS(get_ticks() - start);
}

static int copy_frame(const uint16_t *source, uint16_t *output, bool full_cache) {
    enum { BYTES = 320 * 240 * sizeof(uint16_t) };

    if (!source || !output) {
        return 0;
    }
    uintptr_t src = PhysicalAddr(source), dst = PhysicalAddr(output);
    uintptr_t distance = src > dst ? src - dst : dst - src;
    if (((src | dst) & 15) || distance < BYTES) {
        return 0;
    }
    stage_decode_rsp_init();
    if (full_cache) {
        /* Scanning the small physical cache once also publishes a just-decoded
         * backdrop. Each image spans far more lines than can be cached. */
        data_cache_writeback_invalidate_all();
    } else {
        data_cache_hit_writeback(CachedAddr(source), BYTES);
        data_cache_hit_writeback_invalidate(CachedAddr(output), BYTES);
    }
    rspq_write(overlay_id, 4, src, dst);
    rspq_wait();
    return 1;
}

int stage_decode_rsp_copy_frame(const uint16_t *source, uint16_t *output) {
    return copy_frame(source, output, false);
}

int stage_decode_rsp_copy_canvas(const uint16_t *source, uint16_t *output) {
    return copy_frame(source, output, true);
}

/* Exact command5; caller has validated complete physical ranges/cache owners. */
void stage_decode_rsp_panorama_queue(uintptr_t source, uintptr_t destination, unsigned rows,
                                     unsigned pan) {
    stage_decode_rsp_init();
    rspq_write(overlay_id, 5, source, destination, rows, pan);
}

void stage_decode_rsp_panorama_wait(void) {
    rspq_wait();
}

#undef stage_decode_rsp_decode
static unsigned observed_commands[3];
static void skull_chamber_exact_note_dispatch(const uint16_t *);

void stage_decode_rsp_decode(const uint16_t *k, const uint32_t *r, uint16_t *p, uint16_t *h) {
    stage_decode_rsp_init();
    unsigned command = stage_decode_command(k);
    ki_n64_bg_controls_decode(0,
                              bg_overlay_kind == 0 ? 0
                              : command == 6       ? 2
                                                   : 1,
                              bg_overlay_kind == 2 && command == 6, command);
    skull_chamber_exact_note_dispatch(k);
    ++observed_commands[command == 6 ? 1 : 0];
    original_stage_decode_rsp_decode(k, r, p, h);
}

void decoder_probe(unsigned out[3]) {
    memcpy(out, observed_commands, sizeof observed_commands);
}

#include "flat_stage.h"
static KiStage *sd_owner;
static const uint8_t *sd_bank;
static unsigned sd_bytes, sd_valid, sd_requested;
static unsigned sd_checks, sd_rejected, sd_frames, sd_load_sequence, sd_dispatch_noted;

static unsigned sd_hash(const void *p, unsigned n) {
    return ki_stage_load_bank_fingerprint(p, n);
}

static unsigned sd_live(void) {
    /* sd_bytes keeps the owner's int cache_bytes as unsigned. */
    return sd_valid && sd_owner && sd_owner->arena == KI1_STAGE_SKULL_CHAMBER &&
           sd_owner->cache == sd_bank && (unsigned)sd_owner->cache_bytes == sd_bytes;
}

void skull_chamber_exact_enable(unsigned on) {
    sd_requested = on != 0;
    unsigned live = sd_live();
    stage_decode_rsp_domain_set(live ? (const uint16_t *)(sd_bank + ((const uint32_t *)sd_bank)[7])
                                     : NULL,
                                sd_requested && live);
}

void skull_chamber_exact_bank(KiStage *s) {
    ++sd_load_sequence;
    sd_dispatch_noted = 0;
    sd_owner = s;
    sd_bank = s->cache;
    sd_bytes = s->cache_bytes;
    sd_valid = 0;
    ++sd_checks;
    if (s->arena != KI1_STAGE_SKULL_CHAMBER || sd_bytes != 1425984 ||
        !ki_stage_load_matches_fingerprint(sd_hash(sd_bank, sd_bytes), 0x881d55c2u)) {
        ++sd_rejected;
        return;
    }
    const uint32_t *h = (const uint32_t *)sd_bank;
    assert(h[3] == 320 && h[4] == 240 && h[5] == 8 && h[6] == 20 && h[11] == 20 && h[13] == 2700);
    const uint16_t *keys = (const uint16_t *)(sd_bank + h[7]);
    const bool service = ki_n64_audio_load_yields();
    for (unsigned i = 0; i < 307200; ++i) {
        if (service && i && !(i % (KI_STAGE_LOAD_SCAN_BYTES / sizeof *keys))) {
            ki_n64_audio_load_service();
        }
        unsigned p = keys[i];
        if ((p >> 11) == 31 || ((p >> 6) & 31) == 31 || ((p >> 1) & 31) == 31) {
            ++sd_rejected;
            return;
        }
    }
    for (unsigned f = 0; f < 20; ++f) {
        const uint32_t *d = (const uint32_t *)(sd_bank + h[9]) + f * 4;
        unsigned bit = 0, word = 0;
        const uint32_t *w = d[1] ? (const uint32_t *)(sd_bank + d[1]) : NULL;
        unsigned last = 0;
        assert(d[0] < 4 && ((!d[1] && !d[2]) || (d[2] == 2700 && d[1] + 10800 <= sd_bytes)));
        for (unsigned i = 0; i < 4800; ++i) {
            unsigned ref;
            if (w) {
                ref = (w[word] << bit) >> 14;
                if (bit >= 15) {
                    ref |= w[word + 1] >> (46 - bit);
                }
                bit += 18;
                if (bit >= 32) {
                    bit -= 32;
                    ++word;
                }
            } else {
                ref = (i / 80) * 1280 + (i % 80) * 4;
            }
            ref += d[0] * 76800;
            if (ref + 963 >= 307200) {
                ++sd_rejected;
                return;
            }
            last = ref; /* Every next-band first reference is included here; final lookahead is
                           last+963. */
        }
        assert(last + 963 < 307200);
        ++sd_frames;
        if (service) {
            ki_n64_audio_load_service();
        }
    }
    sd_valid = 1;
}

void skull_chamber_exact_close(void) {
    sd_dispatch_noted = 0;
    stage_decode_rsp_domain_set(NULL, 0);
    sd_valid = 0;
    sd_owner = NULL;
    sd_bank = NULL;
    sd_bytes = 0;
    sd_requested = 0;
}

void skull_chamber_exact_stats(unsigned out[3]) {
    out[0] = sd_checks;
    out[1] = sd_rejected;
    out[2] = sd_frames;
}

/* Reapply only for the current validated owner after init/reset, at prepare. */
void skull_chamber_exact_apply(const KiStage *s) {
    skull_chamber_exact_enable(ki_n64_bg_controls_get(KI_BG_SKULL_CHAMBER) && s == sd_owner &&
                               sd_live());
}

/* Count full decoder selection once per load. Nearest whole-pixel sampling bypasses it. */
static void skull_chamber_exact_note_dispatch(const uint16_t *k) {
    if (!sd_dispatch_noted && sd_live() && stage_decode_command(k) == 6 && k == domain_keys &&
        k == (const uint16_t *)(sd_bank + ((const uint32_t *)sd_bank)[7])) {
        sd_dispatch_noted = 1;
        debugf("SKULL_EXACT_DISPATCH load=%u arena=13 decoded_bytes=%u command=6 full_decoder=1\n",
               sd_load_sequence, sd_bytes);
    }
}

/* Device-to-device transfer for an already published backdrop and a clean
 * display owner. The caller completes any RDP writes to the retained image
 * and keeps CPU framebuffer invalidation at its normal painter boundary. */
bool stage_decode_rsp_queue_published_copy(const uint16_t *source, uint16_t *output,
                                           rspq_syncpoint_t *completion) {
    enum { frame_bytes = 320 * 240 * 2, rdram_bytes = 8 * 1024 * 1024 };

    const uintptr_t src = PhysicalAddr(source), dst = PhysicalAddr(output);
    const uintptr_t distance = src < dst ? dst - src : src - dst;
    if (((src | dst) & 15) || !src || !dst || distance < frame_bytes ||
        src > rdram_bytes - frame_bytes || dst > rdram_bytes - frame_bytes) {
        return false;
    }
    stage_decode_rsp_init();
    rspq_write(overlay_id, 4, src, dst);
    if (completion) {
        /* CopyFrame's last DMAOut completes before this queue marker. */
        *completion = rspq_syncpoint_new();
    }
    return true;
}
