extern "C" bool ki_n64_audio_flat_active;
// Optional N64 backend. Assets contain256 PRE-overlap samples per DCS240-sample
// frame, with one alignment-prefix sample and255 final padding samples,
// exported with constant q_ref=32768, shift_ref=0. Original VM and global
// overlap window remain in the decoder. Lossy VADPCM and time-domain mixing are
// explicit fidelity differences; never a silent CPU fallback mid-stream.
#include "audio_vadpcm.h"
#include <libdragon.h>
#include <cstdio>
#include <cstring>
#ifdef KI_N64_ALT_MUSIC
#include "music-bank.h"
#else
#include "audio-vadpcm-bank.h"
#endif
#include "audio_logpcm_kernel.h"

extern "C" void mixer_poll_async(int16_t *, int);
static volatile unsigned qa_control_overlap = 3;
static bool control_pending;
static uint16_t *control_output, *control_overlap;
static const uint16_t *control_coeff;
static int control_shift;
static unsigned control_issued, control_completed;
static uint64_t control_begin, control_ticks, control_wait_ticks;
extern "C" void ki_n64_dcs_control_complete(void);

static struct Voice {
    wav64_t wav;
    unsigned key, next;
    bool opened, active;
} voices[8];

static bool initialized, cpu_required;
extern "C" {
bool ki_audio_mixer_direct_enabled = false;
}
static unsigned direct_windows;

extern "C" bool ki_audio_mixer_direct_set(unsigned enabled) {
    if (initialized || enabled > 1) {
        return false;
    }
    ki_audio_mixer_direct_enabled = enabled != 0;
    return true;
}

static unsigned policy_catalogue = 80;

extern "C" bool ki_n64_audio_catalogue_set(unsigned n) {
    if (initialized || (n != 74 && n != 78 && n != 80)) {
        return false;
    }
    policy_catalogue = n;
    return true;
}

extern "C" unsigned ki_n64_audio_catalogue_get(void) {
    return policy_catalogue;
}

static unsigned windows, starts, loops, active_peak, fallback_frames, mixed_rails, output_clamps,
    selected_frames;
static uint64_t mix_us;
alignas(16) static int16_t mixed[512];

extern "C" {
volatile unsigned ki_logpcm_mode = 3;
extern unsigned ki_audio_dac_stride;
}

struct LogPCMVoice {
    pi_addr_t rom;
    unsigned key, next, block;
    bool opened;
    alignas(16) uint8_t data[1024];
};

static LogPCMVoice logpcm_voices[8];
static int32_t logpcm_sum[128];
static unsigned logpcm_active, logpcm_reads, logpcm_bytes, logpcm_windows;

extern "C" bool ki_n64_audio_transform_overlap;

struct PendingLogPCMVoice {
    LogPCMVoice *voice;
    unsigned frame, gain;
};

static PendingLogPCMVoice pending_logpcm[sizeof logpcm_voices / sizeof *logpcm_voices];
static unsigned pending_logpcm_count;

static inline void mix_logpcm_voice(LogPCMVoice &v, unsigned frame, unsigned gain) {
    unsigned block = frame / 8;
    if (v.block != block) {
        data_cache_hit_writeback_invalidate(v.data, sizeof v.data);
        dma_read(v.data, v.rom + block * 1024, sizeof v.data);
        data_cache_hit_invalidate(v.data, sizeof v.data);
        v.block = block;
        ++logpcm_reads;
        logpcm_bytes += 1024;
    }
    logpcm_accumulate(logpcm_sum, v.data + (frame % 8) * 128, gain);
}

extern "C" void ki_n64_audio_mix_pending_logpcm(void) {
    for (unsigned i = 0; i < pending_logpcm_count; ++i) {
        const auto &entry = pending_logpcm[i];
        mix_logpcm_voice(*entry.voice, entry.frame, entry.gain);
    }
    pending_logpcm_count = 0;
}

static bool logpcm_voice(unsigned ch, unsigned key, unsigned frame, unsigned gain, unsigned index) {
    auto &v = logpcm_voices[ch];
    assertf(frame < ki_vadpcm_bank[index].frames, "Log PCM asset too short");
    if (!v.opened || v.key != key || frame == 0) {
        assertf(frame == 0, "Log PCM changed midstream");
        if (!v.opened || v.key != key) {
            char path[64];
            std::snprintf(path, sizeof path, "/logpcm/%06x.pcm", key);
            v.rom = dfs_rom_addr(path);
            unsigned size = (ki_vadpcm_bank[index].frames * 128 + 1023) & ~1023u;
            assertf(v.rom && dfs_rom_size(path) == (int)size, "Log PCM file mismatch");
            v.opened = true;
            v.key = key;
            v.block = ~0u;
        } else {
            ++loops;
        }
        v.next = 0;
        ++starts;
    }
    assertf(v.next == frame, "Log PCM frame discontinuity");
    ++v.next;
    if (ki_n64_audio_transform_overlap) {
        assertf(pending_logpcm_count < sizeof pending_logpcm / sizeof *pending_logpcm,
                "Too many deferred LogPCM voices in one block");
        pending_logpcm[pending_logpcm_count++] = {&v, frame, gain};
    } else {
        mix_logpcm_voice(v, frame, gain);
    }
    ++logpcm_active;
    return true;
}

static void logpcm_prepare() {
    if (pending_logpcm_count) {
        ki_n64_audio_mix_pending_logpcm();
    }
    for (unsigned i = 0; i < 128; ++i) {
        int32_t value = logpcm_sum[i];
        if (value < -32768 || value > 32767) {
            ++output_clamps;
        }
        mixed[2 * i] = (int16_t)(value < -32768 ? -32768 : value > 32767 ? 32767 : value);
        mixed[2 * i + 1] = 0;
    }
    if (logpcm_active > active_peak) {
        active_peak = logpcm_active;
    }
    selected_frames += logpcm_active;
    ++windows;
    ++logpcm_windows;
}

static void logpcm_expand() {
    for (int i = 255; i >= 0; --i) {
        mixed[2 * i] = mixed[2 * (i / 2)];
        mixed[2 * i + 1] = 0;
    }
}

static void reset_counters(void) {
    windows = starts = loops = active_peak = fallback_frames = mixed_rails = output_clamps =
        selected_frames = direct_windows = 0;
    mix_us = 0;
}

extern "C" void ki_n64_dcs_vadpcm_init(void) {
    assertf(!initialized, "VADPCM initialized twice");
    mixer_init(8);
    initialized = true;
    // Mixer uses the exact device frequency. Each DCS frame consumes precisely
    // 256 asset samples and still emits240 samples through the original overlap.
    for (int i = 0; i < 8; ++i) {
        mixer_ch_set_limits(i, 16, 31250, 4096);
    }
    reset_counters();
    debugf("VADPCM_INIT voices=8 window=256 output=240 source_rate=31250 lossy=1\n");
}

static void clear_voices(void) {
    assertf(!control_pending && !pending_logpcm_count,
            "Closing mixer with pending control overlap");
    memset(logpcm_voices, 0, sizeof logpcm_voices);
    for (int i = 0; i < 8; ++i) {
        mixer_ch_stop(i);
        if (voices[i].opened) {
            wav64_close(&voices[i].wav);
        }
    }
    memset(voices, 0, sizeof voices);
}

extern "C" void ki_n64_dcs_vadpcm_close(void) {
    if (!initialized) {
        return;
    }
    clear_voices();
    mixer_close();
    initialized = false;
}

extern "C" void ki_n64_dcs_vadpcm_reset(void) {
    assertf(initialized, "VADPCM reset before initialization");
    clear_voices();
    reset_counters();
}

extern "C" void ki_n64_dcs_vadpcm_begin(void) {
    assertf(initialized && !control_pending && !pending_logpcm_count,
            "VADPCM begins before prior output completed");
    for (auto &v : voices) {
        v.active = false;
    }
    cpu_required = false;
    if (ki_logpcm_mode & 1u) {
        logpcm_active = 0;
        memset(logpcm_sum, 0, sizeof logpcm_sum);
    }
}

static int ki_audio_catalogue_index(unsigned key) {
    if (policy_catalogue == 74 &&
        (key == 0x31f52a || key == 0x607e14 || key == 0x60000e || key == 0x62b560)) {
        return -1;
    }
    if (policy_catalogue != 80 && (key == 0x77834e || key == 0x40ac1c)) {
        return -1;
    }
    unsigned lo = 0, hi = sizeof ki_vadpcm_bank / sizeof *ki_vadpcm_bank;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (ki_vadpcm_bank[mid].key < key) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo == sizeof ki_vadpcm_bank / sizeof *ki_vadpcm_bank || ki_vadpcm_bank[lo].key != key) {
        return -1;
    }
    return lo;
}

extern "C" bool ki_n64_dcs_logpcm_frame_count(unsigned key, uint16_t *frames) {
    if (!initialized || !(ki_logpcm_mode & 1u)) {
        return false;
    }
    int index = ki_audio_catalogue_index(key);
    if (index < 0) {
        return false;
    }
    *frames = ki_vadpcm_bank[index].frames;
    return true;
}

extern "C" bool ki_n64_dcs_vadpcm_voice(unsigned ch, unsigned key, unsigned frame, unsigned gain) {
    assertf(ch < 8 && gain <= 65535, "Invalid VADPCM voice");
    int lo = ki_audio_catalogue_index(key);
    if (lo < 0) {
        cpu_required = true;
        ++fallback_frames;
        return false;
    }
    if (ki_logpcm_mode & 1u) {
        return logpcm_voice(ch, key, frame, gain, lo);
    }
    auto &v = voices[ch];
    v.active = true;
    if (!v.opened || v.key != key || frame == 0) {
        mixer_ch_stop(ch);
        if (!v.opened || v.key != key) {
            if (v.opened) {
                wav64_close(&v.wav);
            }
            char path[64];
            std::snprintf(path, sizeof path, "rom:/vadpcm/%06x.wav64", key);
            wav64_open(&v.wav, path);
            v.opened = true;
            v.key = key;
            assertf(v.wav.wave.channels == 1 &&
                        (unsigned)v.wav.wave.len == (ki_vadpcm_bank[lo].frames + 1) * 256,
                    "VADPCM window asset mismatch");
        } else {
            ++loops;
        }
        assertf(frame == 0, "VADPCM voice changed midstream");
        wav64_play(&v.wav, ch);
        mixer_ch_set_pos(ch, 0);
        mixer_ch_set_freq(ch, audio_get_frequency());
        v.next = 0;
        ++starts;
        /* Per-stream USB printing disabled in this normal playable. */
    }
    assertf(v.next == frame, "VADPCM frame discontinuity ch=%u expected=%u got=%u", ch, v.next,
            frame);
    assertf(frame * 256 < (unsigned)v.wav.wave.len, "VADPCM asset too short");
    float vol = gain / 65536.0f;
    mixer_ch_set_vol_ramp(ch, vol, vol, 0);
    ++v.next;
    return true;
}

extern "C" bool ki_n64_dcs_vadpcm_cpu_required(void) {
    return cpu_required;
}

extern "C" void ki_n64_dcs_vadpcm_finish(uint16_t *frame, int shift, const int *order) {
    if (ki_logpcm_mode & 1u) {
        logpcm_prepare();
        logpcm_expand();
    } else {
        unsigned active = 0;
        for (int i = 0; i < 8; ++i) {
            if (!voices[i].active) {
                mixer_ch_stop(i);
            } else {
                ++active;
            }
        }
        if (active > active_peak) {
            active_peak = active;
        }
        auto start = get_ticks();
        if (active) {
            // RSP DMA writes physical RAM; mixer_poll does not manage CPU output
            // cache lines. Never read an earlier window from a cached alias.
            data_cache_hit_writeback_invalidate(mixed, sizeof mixed);
            mixer_poll(mixed, 256);
            data_cache_hit_invalidate(mixed, sizeof mixed);
        } else {
            memset(mixed, 0, sizeof mixed);
        }
        selected_frames += active;
        mix_us += TIMER_MICROS(get_ticks() - start);
        ++windows;
    }
    // mixer q/65536 relative to export q_ref32768: restore factor2, then
    // original common exponent. Shared decoder applies its global overlap.
    for (int i = 0; i < 256; i += 2) {
        int p = order[i];
        int a = ((int)mixed[2 * i] * 2) >> shift, b = ((int)mixed[2 * i + 2] * 2) >> shift;
        if (cpu_required) {
            a += (int16_t)frame[p];
            b += (int16_t)frame[p + 1];
        }
        if (mixed[2 * i] == 32767 || mixed[2 * i] == -32768) {
            ++mixed_rails;
        }
        if (mixed[2 * i + 2] == 32767 || mixed[2 * i + 2] == -32768) {
            ++mixed_rails;
        }
        if (a < -32768 || a > 32767) {
            ++output_clamps;
        }
        if (b < -32768 || b > 32767) {
            ++output_clamps;
        }
        a = a < -32768 ? -32768 : a > 32767 ? 32767 : a;
        b = b < -32768 ? -32768 : b > 32767 ? 32767 : b;
        frame[p] = (uint16_t)a;
        frame[p + 1] = (uint16_t)b;
    }
}

extern "C" void ki_n64_dcs_vadpcm_report(unsigned frame, unsigned tick) {
    debugf("LOGPCM frame=%u tick=%u enabled=%u width=128 bits=8 channels=8 cache_bytes=8192 "
           "reads=%u bytes=%u windows=%u\n",
           frame, tick, (unsigned)(ki_logpcm_mode & 1u), logpcm_reads, logpcm_bytes,
           logpcm_windows);
    assertf(!control_pending, "Reporting incomplete audio block");
    debugf("AUDIO_CONTROL_OVERLAP frame=%u tick=%u enabled=%u issued=%u completed=%u pending=%u "
           "control_ticks=%llu wait_ticks=%llu ticks_per_second=%u\n",
           frame, tick, (unsigned)(qa_control_overlap & 1u), control_issued, control_completed,
           (unsigned)control_pending, (unsigned long long)control_ticks,
           (unsigned long long)control_wait_ticks, (unsigned)TICKS_PER_SECOND);
    debugf("VADPCM_DIRECT frame=%u tick=%u enabled=%u direct_windows=%u\n", frame, tick,
           (unsigned)ki_audio_mixer_direct_enabled, direct_windows);
    debugf("VADPCM frame=%u tick=%u windows=%u starts=%u loops=%u active_peak=%u "
           "fallback_frames=%u selected_frames=%u mixed_rails=%u output_clamps=%u mix_us=%llu\n",
           frame, tick, windows, starts, loops, active_peak, fallback_frames, selected_frames,
           mixed_rails, output_clamps, (unsigned long long)mix_us);
}

#include "audio_mixer_direct.h"
extern "C" void ki_n64_dcs_vadpcm_finish_direct(uint16_t *, uint16_t *, int, const uint16_t *);
extern "C" bool ki_audio_mixer_direct_enabled;

extern "C" void ki_n64_dcs_vadpcm_finish_direct(uint16_t *output, uint16_t *overlap, int shift,
                                                const uint16_t *coeff) {
    assertf(!cpu_required && shift >= 0 && shift <= 8,
            "Direct output requires fully-selected voices");
    if (ki_logpcm_mode & 1u) {
        assertf(ki_audio_dac_stride == 2, "Log PCM trial requires half DAC");
        logpcm_prepare();
        logpcm_half_finish(mixed, shift, output, overlap, coeff, &mixed_rails, &output_clamps);
        ++direct_windows;
        return;
    }

    unsigned active = 0;
    for (int i = 0; i < 8; ++i) {
        if (!voices[i].active) {
            mixer_ch_stop(i);
        } else {
            ++active;
        }
    }
    if (active > active_peak) {
        active_peak = active;
    }
    auto start = get_ticks();
    if (active) {
        // RSP DMA writes physical RAM; mixer_poll does not manage CPU output
        // cache lines. Never read an earlier window from a cached alias.
        data_cache_hit_writeback_invalidate(mixed, sizeof mixed);
        if (qa_control_overlap & 1u) {
            mixer_poll_async(mixed, 256);
        } else {
            mixer_poll(mixed, 256);
            data_cache_hit_invalidate(mixed, sizeof mixed);
        }
    } else {
        memset(mixed, 0, sizeof mixed);
    }
    selected_frames += active;
    mix_us += TIMER_MICROS(get_ticks() - start);
    ++windows;
    if (active && (qa_control_overlap & 1u)) {
        assertf(!control_pending, "Overwriting outstanding mixer block");
        control_output = output;
        control_overlap = overlap;
        control_coeff = coeff;
        control_shift = shift;
        control_pending = true;
        ++control_issued;
        control_begin = get_ticks();
        return;
    }
    ki_audio_mixer_direct(mixed, shift, output, overlap, coeff, &mixed_rails, &output_clamps);
    ++direct_windows;
}

extern "C" void ki_n64_dcs_control_complete(void) {
    if (!control_pending) {
        return;
    }
    uint64_t start = get_ticks();
    control_ticks += start - control_begin;
    rspq_highpri_sync();
    data_cache_hit_invalidate(mixed, sizeof mixed);
    uint64_t elapsed = get_ticks() - start;
    control_wait_ticks += elapsed;
    mix_us += TIMER_MICROS(elapsed);
    ki_audio_mixer_direct(mixed, control_shift, control_output, control_overlap, control_coeff,
                          &mixed_rails, &output_clamps);
    ++direct_windows;
    ++control_completed;
    control_pending = false;
}

extern "C" bool ki_n64_audio_fused_logpcm(const uint16_t *frame, int shift, const int *order,
                                          uint16_t *output, uint16_t *overlap,
                                          const uint16_t *coeff) {
    if (!ki_n64_audio_flat_active || !(ki_logpcm_mode & 1u) || ki_audio_dac_stride != 2) {
        return false;
    }
    if (pending_logpcm_count) {
        ki_n64_audio_mix_pending_logpcm();
    }
    unsigned rails = 0, clamps = 0;
    auto pair = [&](unsigned i, int32_t &a, int32_t &b) {
        const int32_t value = logpcm_sum[i / 2];
        const int32_t clamped = value < -32768 ? -32768 : value > 32767 ? 32767 : value;
        clamps += value != clamped;
        rails += 2u * (clamped == 32767 || clamped == -32768);
        const int32_t source = (clamped * 2) >> shift;
        const unsigned j = order[i];
        a = source + (static_cast<int16_t>(frame[j]) >> shift);
        b = source + (static_cast<int16_t>(frame[j + 1]) >> shift);
        clamps += a < -32768 || a > 32767;
        clamps += b < -32768 || b > 32767;
        a = a < -32768 ? -32768 : a > 32767 ? 32767 : a;
        b = b < -32768 ? -32768 : b > 32767 ? 32767 : b;
    };
    for (unsigned i = 0; i < 16; i += 2) {
        int32_t a, b;
        pair(i, a, b);
        const int32_t first = a * coeff[i] + static_cast<int16_t>(overlap[i]) * coeff[15 - i];
        const int32_t second =
            b * coeff[i + 1] + static_cast<int16_t>(overlap[i + 1]) * coeff[14 - i];
        output[i] = static_cast<uint16_t>((first + 16384) >> 15);
        output[i + 1] = static_cast<uint16_t>((second + 16384) >> 15);
    }
    for (unsigned i = 16; i < 240; i += 2) {
        int32_t a, b;
        pair(i, a, b);
        output[i] = a;
        output[i + 1] = b;
    }
    for (unsigned i = 240; i < 256; i += 2) {
        int32_t a, b;
        pair(i, a, b);
        overlap[i - 240] = a;
        overlap[i - 239] = b;
    }
    if (logpcm_active > active_peak) {
        active_peak = logpcm_active;
    }
    selected_frames += logpcm_active;
    ++windows;
    ++logpcm_windows;
    mixed_rails += rails;
    output_clamps += clamps;
    return true;
}
