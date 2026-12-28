/* Decodes, mixes, and schedules game audio for the N64 output device. */
#include "boxing_gym_native_audio.h"
#include "platform/n64/n64_error.h"
extern "C" {
bool ki_n64_audio_spectral_rom_lineage = false;
}
extern "C" {
extern volatile unsigned ki_logpcm_mode;
}
extern "C" {
unsigned ki_audio_dac_stride = 1;
}
static unsigned quality_requested = 1, quality_applied;

extern "C" unsigned ki_n64_audio_quality_get() {
    return quality_applied;
}

extern "C" bool ki_n64_audio_quality_request(unsigned n) {
    if (n != 1) {
        return false;
    }
    quality_requested = n;
    return true;
}

#include "audio.h"
#include "audio_device.h"
#include "audio_handoff_trace.h"
extern "C" {
#include "ultra64_voice.h"
}
#include "audio_vadpcm.h"
#include "platform/n64/src/io/assets.h"
#include "platform/n64/src/diagnostics/boot_trace.h"
#include "audio_rom_cache_policy.h"
#include "audio_stream_source.h"
#include "audio_clock.h"
#include "platform/audio_events.h"
#include "platform/pause_cue.h"
#include "DCSDecoderNative.h"
#include "build/generated/audio_data.h"
#include <libdragon.h>
#include <cstdio>
#include <cstdlib>
#include <new>

class KiN64Decoder final : public DCSDecoderNative {
  public:
    using DCSDecoderNative::DCSDecoderNative;

    struct RomVersion {
        HWVersion hardware;
        OSVersion software;
        uint16_t nominal;
    };

    RomVersion rom_version() const {
        return {hwVersion, osVersion, nominalVersion};
    }

    void use_rom_version(RomVersion version) {
        hwVersion = version.hardware;
        osVersion = version.software;
        nominalVersion = version.nominal;
    }
};

static DCSDecoder::MinHost host;
static KiN64Decoder *decoder;
static KiAudioRomCache cache;

static struct Rom {
    unsigned chip;
    int handle;
} rom[8];

static constexpr unsigned source_chips[] = {10, 11, 12, 13, 33, 34, 35, 36};
static KiAudioStreamSource sd_stream;
static bool single_stream;
static uint8_t *resident;
static KiAudioEventMapper mapper;
static KiCharacterSoundDataView view;
/* The second decoder and the initial arena load share RDRAM. Keep over
 * 250 ms of software staging at the fixed DAC rate. */
static constexpr unsigned RING = 4096;
#define PREBUFFER (4096u / ki_audio_dac_stride)
static int16_t ring[RING];
static unsigned written, read_at, events, missing, source_silent, gaps;
static unsigned practice_name_end;
static unsigned minimum_queued = UINT32_MAX, maximum_decode_us;
static uint32_t pcm_hash = 2166136261u;
static uint64_t samples, decode_us, backpressure_us;
static unsigned backpressure_waits;
static KiN64AudioClock output_clock;
static bool device_initialized, started, gap_latched;
static bool movie_audio_restart;
/* A pause-only decoder keeps the stage music frozen and leaves the heap
 * available for the opening logos and movie decoders outside the menu. */
static KiN64Decoder *pause_decoder;
static constexpr unsigned PAUSE_CUE_COMMAND = 14;
static bool pause_cue_active;
static unsigned pause_cue_samples, pause_cue_nonzero, pause_cue_min_queued, pause_cue_gaps;
#define AUDIO_INIT_FAIL(code)                                                                      \
    do {                                                                                           \
        KI_BOOT_AUDIO_TRACE("11Z: Audio init failed", code);                                       \
        return false;                                                                              \
    } while (0)

static int open_sd_stream(void *, unsigned chip) {
    char path[48];
    std::snprintf(path, sizeof path, "/audio/u%u-l1", source_chips[chip]);
    return ki_n64_asset_open(path);
}

static bool read_sd_stream(void *, int handle, uint32_t offset, uint8_t *out, size_t bytes) {
    return ki_n64_asset_read_at(handle, offset, out, bytes);
}

static void close_sd_stream(void *, int handle) {
    ki_n64_asset_close(handle);
}

static bool read_source(void *, unsigned chip, uint32_t offset, uint8_t *out, size_t bytes) {
    return single_stream ? sd_stream.read(chip, offset, out, bytes)
                         : chip < 8 && ki_n64_asset_read_at(rom[chip].handle, offset, out, bytes);
}

static bool read_rom(void *context, uint32_t offset, uint8_t *out, size_t bytes) {
    auto *r = static_cast<Rom *>(context);
    return cache.read(r->chip, offset, out, bytes);
}

extern "C" bool ki_n64_audio_can_borrow_page(DCSDecoder::ROMReadCallback reader) {
    return reader == read_rom;
}

extern "C" const uint8_t *ki_n64_audio_borrow_page(DCSDecoder::ROMReadCallback reader,
                                                   void *context, uint32_t offset,
                                                   unsigned *length) {
    assertf(reader == read_rom, "Unsupported native audio page reader");
    const auto *chip = static_cast<const Rom *>(context);
    const auto *data = cache.borrow(chip->chip, offset);
    if (data) {
        *length = KiAudioRomCache::PAGE - offset % KiAudioRomCache::PAGE;
    }
    return data;
}

static void rom_error(const DCSDecoder::ROMReadError &e) {
    ki_n64_fatal("Audio ROM read failed chip=%d offset=%lu bytes=%u", e.chipSelect,
                 (unsigned long)e.offset, (unsigned)e.bytes);
}

extern "C" {
unsigned warehouse_shake_phase;
extern bool ki_n64_audio_flat_active, ki_n64_audio_transform_overlap;
}
static unsigned deferred_samples;
static void flush_deferred_audio();

// Queued commands are ordered by their sample position, including ties and counter wrap.
struct TimedCommand {
    unsigned sample, command;
};

static constexpr unsigned command_slots = 16;
static TimedCommand pending_commands[command_slots];
static unsigned commands_read, commands_written;

static void deliver_command(unsigned command) {
    decoder->WriteDataPort(command >> 8);
    decoder->WriteDataPort(command & 255);
}

static void send(unsigned command) {
    if (deferred_samples && commands_written - commands_read == command_slots) {
        flush_deferred_audio();
    }
    if (deferred_samples) {
        pending_commands[commands_written++ % command_slots] = {written + deferred_samples,
                                                                command};
        return;
    }
    deliver_command(command);
}

static bool configure_decoder_once(KiN64Decoder &target,
                                   const KiN64Decoder::RomVersion *validated_version = nullptr);

extern "C" void ki_n64_audio_begin_pause_cue(void) {
    flush_deferred_audio();
    pause_cue_active = true;
    pause_cue_samples = pause_cue_nonzero = pause_cue_gaps = 0;
    pause_cue_min_queued = UINT32_MAX;
}

extern "C" void ki_n64_audio_end_pause_cue(void) {
    if (pause_decoder) {
        debugf("PAUSE_CUE_END samples=%u nonzero=%u minimum_queued=%u gaps=%u\n", pause_cue_samples,
               pause_cue_nonzero, pause_cue_min_queued, pause_cue_gaps);
    }
    delete pause_decoder;
    pause_decoder = nullptr;
    pause_cue_active = false;
}

static void skip_pause_cue_for_memory(unsigned end) {
    delete pause_decoder;
    pause_decoder = nullptr;
    /* Keep the fight mixer paused until the menu closes. */
    pause_cue_samples = end;
    debugf("PAUSE_CUE_SKIPPED reason=memory\n");
}

extern "C" void ki_n64_audio_service_pause_cue(void) {
    if (!pause_cue_active) {
        return;
    }
    const unsigned rate = audio_get_frequency();
    const unsigned end = ki_pause_cue_length(rate);
    if (pause_cue_samples >= end) {
        return;
    }
    /* Use the existing DAC buffer pool as headroom for fight redraws.
     * The gameplay mixer keeps its own staging buffer and decoder state. */
    const unsigned queue_target = audio_get_num_buffers();
    unsigned queued = audio_get_queued_buffers();
    if (pause_decoder) {
        if (queued < pause_cue_min_queued) {
            pause_cue_min_queued = queued;
        }
        if (!queued) {
            ++pause_cue_gaps;
        }
    }
    if (queued >= queue_target || !audio_can_write()) {
        return;
    }
    try {
        const bool starting = !pause_decoder;
        if (starting) {
            const auto version = decoder->rom_version();
            pause_decoder = new (std::nothrow) KiN64Decoder(&host);
            if (!pause_decoder) {
                skip_pause_cue_for_memory(end);
                return;
            }
            if (!configure_decoder_once(*pause_decoder, &version)) {
                ki_n64_fatal("Pause cue decoder initialization failed");
            }
            DCSDecoder::TrackInfo track;
            if (!(pause_decoder->GetTrackInfo(PAUSE_CUE_COMMAND, track) && track.looping &&
                  track.time)) {
                ki_n64_fatal("Missing initials cue in audio ROM");
            }
            pause_decoder->WriteDataPort(PAUSE_CUE_COMMAND >> 8);
            pause_decoder->WriteDataPort(PAUSE_CUE_COMMAND & 255);
        }
        const unsigned count = audio_get_buffer_length();
        do {
            const unsigned remaining = end - pause_cue_samples;
            const unsigned cue_count = remaining < count ? remaining : count;
            int16_t mono[count];
            pause_decoder->GetNextSamples(mono, cue_count);
            assertf(pause_decoder->IsRunning(), "Pause cue decoder stopped");
            int16_t *out = audio_write_begin();
            for (unsigned i = 0; i < count; ++i) {
                const int16_t sample =
                    i < cue_count ? ki_pause_cue_sample(mono[i], pause_cue_samples + i, rate) : 0;
                out[2 * i] = out[2 * i + 1] = sample;
                pause_cue_nonzero += sample != 0;
            }
            audio_write_end();
            pause_cue_samples += cue_count;
        } while (pause_cue_samples < end &&
                 static_cast<unsigned>(audio_get_queued_buffers()) < queue_target &&
                 audio_can_write()); // libdragon counts buffers in an int
        if (starting) {
            debugf("PAUSE_CUE command=%u rate=%u queue_target=%u\n", PAUSE_CUE_COMMAND, rate,
                   queue_target);
        }
    } catch (const std::bad_alloc &) {
        skip_pause_cue_for_memory(end);
    } catch (const DCSDecoder::ROMReadError &e) {
        rom_error(e);
    }
}

static unsigned audio_overrides;
static bool replaced_breaker_burst;
static unsigned last_breaker_tick;

#ifdef KI_N64_ALT_MUSIC
static void end_music_override() {
    ki_n64_music_stop();
    if (decoder) {
        decoder->SetAudibleChannels(0xff);
    }
}

extern "C" void ki_n64_audio_select_music(bool enable) {
    end_music_override();
    if (enable && (audio_overrides & KI_AUDIO_SELECT_MUSIC) && decoder &&
        ki_n64_music_start(false)) {
        // Command 9 runs on channel 0. Keep names and UI effects audible.
        decoder->SetAudibleChannels(0xfe);
    }
}
#endif

static bool device_reset() {
    ki_n64_combo_voices_stop();
#ifdef KI_N64_ALT_MUSIC
    end_music_override();
#endif
    replaced_breaker_burst = false;
    KI_BOOT_AUDIO_TRACE("12A: Before device close", device_initialized);
    const bool reuse_device = device_initialized && quality_applied == quality_requested;
    if (reuse_device) {
        /* The arena can leave too little contiguous heap to recreate the
         * DAC pool. Drain the previous cue before resetting the mixer clock. */
        ki_n64_ultra64_stop();
        // The SDK rounds the pool to whole buffers. Allow one extra buffer
        // period for the last DMA completion interrupt.
        const unsigned drain_ms = (audio_get_queued_buffers() + 1) * audio_get_buffer_length() *
                                  1000u / audio_get_frequency();
        const uint64_t deadline = get_ticks() + TICKS_FROM_MS(drain_ms);
        // The SDK can still count the last submitted buffer after AI goes idle.
        while (ki_n64_audio_dma_busy() && get_ticks() < deadline) {
        }
    }
    if (!reuse_device) {
        ki_n64_dcs_vadpcm_close();
    } else {
        ki_n64_dcs_vadpcm_reset();
    }
    quality_applied = quality_requested;
    ki_audio_dac_stride = 1u << quality_applied;
    if (!reuse_device) {
        if (device_initialized) {
            audio_close();
        }
        KI_BOOT_AUDIO_TRACE("12B: Before device open", 31250);
        audio_init(31250 / ki_audio_dac_stride, AUDIO_INIT_LATENCY_MS(160));
        device_initialized = true;
    }
    if (!reuse_device) {
        ki_n64_dcs_vadpcm_init();
        audio_set_buffer_granularity(512 / ki_audio_dac_stride);
    }
    KI_BOOT_AUDIO_TRACE("12C: Device open returned", audio_get_frequency());
    KI_AUDIO_TRACE(reset());
    if (!reuse_device) {
        KI_AUDIO_TRACE(device_open());
    }
    written = read_at = 0;
    started = gap_latched = false;
    movie_audio_restart = false;
    minimum_queued = UINT32_MAX;
    return reuse_device;
}

/* SoftBoot does not clear native channel/mixer/overlap history. A lab match
 * reset is an explicit cold restart, reusing immutable resident ROM/file handles. */
static bool configure_decoder_once(KiN64Decoder &target,
                                   const KiN64Decoder::RomVersion *validated_version) {
    KI_BOOT_AUDIO_TRACE("11G: Before resident bind", 0x80000);
    target.AddROM(2, resident, 0x80000);
    for (unsigned i = 1; i < 8; ++i) {
        KI_BOOT_AUDIO_TRACE("11H: Before reader bind", i + 2);
        if (!target.AddROMReader(i + 2, 0x80000, read_rom, &rom[i])) {
            AUDIO_INIT_FAIL(0x100 + i);
        }
    }
    if (validated_version) {
        /* Restoring the detected versions also keeps SoftBoot from checking
         * the same resident ROM and file readers again. */
        target.use_rom_version(*validated_version);
    } else {
        KI_BOOT_AUDIO_TRACE("11I: Before ROM checksums", 8);
        unsigned status = target.CheckROMs();
        KI_BOOT_AUDIO_TRACE("11K: ROM checks returned", status);
        if (status != 1) {
            AUDIO_INIT_FAIL(0x200 + status);
        }
    }
    target.SetDefaultVolume(210);
    KI_BOOT_AUDIO_TRACE("11L: Before decoder hardboot", 0);
    target.HardBoot();
    KI_BOOT_AUDIO_TRACE("11M: Before decoder softboot", 0);
    target.SoftBoot();
    bool running = target.IsRunning();
    KI_BOOT_AUDIO_TRACE("11N: Decoder ready", running);
    return running;
}

/* SD metadata/stdio ownership stays bounded to one live audio file. Failed
 * startup validation may retry only from fresh file/cache/decoder ownership;
 * every attempt still requires the original complete ROM self-check. */
static bool configure_decoder(void) {
    const unsigned attempts = single_stream ? 3u : 1u;
    for (unsigned attempt = 0; attempt < attempts; ++attempt) {
        if (attempt) {
            KI_BOOT_AUDIO_TRACE("11T: Fresh SD validation retry", attempt + 1);
            sd_stream.close();
            cache.reset(read_source, nullptr);
            delete decoder;
            decoder = new (std::nothrow) KiN64Decoder(&host);
            if (!decoder) {
                AUDIO_INIT_FAIL(1);
            }
        }
        try {
            if (configure_decoder_once(*decoder)) {
                return true;
            }
        } catch (const DCSDecoder::ROMReadError &e) {
            if (!single_stream) {
                throw;
            }
            KI_BOOT_AUDIO_TRACE("11R: SD reader failed", ((unsigned)e.chipSelect << 24) | e.offset);
            KI_BOOT_AUDIO_TRACE("11Z: Audio init failed", 0x400u + (unsigned)e.chipSelect);
        }
    }
    if (single_stream) {
        sd_stream.close();
    }
    return false;
}

extern "C" bool ki_n64_audio_init(void) {
    single_stream = ki_n64_assets_source()[0] == 's';
    ki_n64_audio_spectral_rom_lineage = !single_stream && !strcmp(ki_n64_assets_source(), "rom");
    if (single_stream) {
        sd_stream.reset(open_sd_stream, read_sd_stream, close_sd_stream, nullptr);
    }
    KI_BOOT_AUDIO_TRACE("11A: Before decoder allocation", sizeof(KiN64Decoder));
    decoder = new (std::nothrow) KiN64Decoder(&host);
    if (!decoder) {
        AUDIO_INIT_FAIL(1);
    }
    KI_BOOT_AUDIO_TRACE("11B: Decoder allocated", sizeof(DCSDecoderNative));
    view.entries = ki_audio_entries;
    view.entry_count = sizeof ki_audio_entries / sizeof *ki_audio_entries;
    view.commands = ki_audio_commands;
    view.command_count = sizeof ki_audio_commands / sizeof *ki_audio_commands;
    view.ranges = ki_audio_ranges;
    view.range_count = sizeof ki_audio_ranges / sizeof *ki_audio_ranges;
    cache.reset(read_source, nullptr);
    try {
        KI_BOOT_AUDIO_TRACE("11C: Before U10 file load", 0x80000);
        int bytes;
        resident = static_cast<uint8_t *>(ki_n64_asset_load("/audio/u10-l1", &bytes));
        KI_BOOT_AUDIO_TRACE("11D: U10 load returned", resident ? bytes : 0);
        if (!resident || bytes != 0x80000) {
            AUDIO_INIT_FAIL(2);
        }
        // The compressed asset loader reserves scratch beyond the decoded
        // bank. Return it before setting up the mixer and decoder resets.
        if (auto *trimmed = static_cast<uint8_t *>(std::realloc(resident, bytes))) {
            resident = trimmed;
        }
        for (unsigned i = 1; i < 8; ++i) {
            char path[48];
            std::snprintf(path, sizeof path, "/audio/u%u-l1", source_chips[i]);
            KI_BOOT_AUDIO_TRACE("11E: Before audio file open", source_chips[i]);
            KI_BOOT_CLEAR_ERROR();
            int handle = ki_n64_asset_open(path);
            // Only the boot diagnostics build reads errno; others read zero.
            [[maybe_unused]] const unsigned open_errno = KI_BOOT_ERROR();
            KI_BOOT_AUDIO_TRACE("11F: Audio open returned", handle);
            if (handle < 0) {
                // Preserve the original OS error before progress rendering.
                AUDIO_INIT_FAIL((open_errno << 16) | (0x10 + i));
            }
            if (single_stream) {
                ki_n64_asset_close(handle);
                rom[i] = {i, -1};
            } else {
                rom[i] = {i, handle};
            }
        }
        if (!configure_decoder()) {
            return false;
        }
    } catch (const DCSDecoder::ROMReadError &e) {
        rom_error(e);
        return false;
    }
    debugf("AUDIO_SOURCE single_stream=%u validation_limit=%u\n", single_stream,
           single_stream ? 3u : 1u);
    debugf("AUDIO_INIT source_rate=31250 resident_rom=524288 cache_bytes=%u decoder_bytes=%u "
           "asset_source=%s\n",
           (unsigned)(sizeof cache + cache.active_slots * sizeof(KiAudioRomCache::Page)),
           (unsigned)sizeof *decoder, ki_n64_assets_source());
    return true;
}

static bool reset_audio(const uint8_t music[4], bool reuse_validated_roms) {
    ki_n64_boxing_gym_audio_leave();
    const bool reused_device = device_reset();
    samples = decode_us = backpressure_us = 0;
    backpressure_waits = 0;
    events = missing = source_silent = gaps = maximum_decode_us = 0;
    pcm_hash = 2166136261u;
    ki_audio_event_mapper_reset(&mapper, music);
    try {
        KI_BOOT_AUDIO_TRACE("12D: Before decoder restart", 0);
        const bool reuse_version = reuse_validated_roms && decoder;
        const auto version = reuse_version ? decoder->rom_version() : KiN64Decoder::RomVersion{};
        delete decoder;
        decoder = new (std::nothrow) KiN64Decoder(&host);
        KI_BOOT_AUDIO_TRACE("12E: Decoder reallocated", decoder != nullptr);
        if (!(decoder &&
              (reuse_version ? configure_decoder_once(*decoder, &version) : configure_decoder()))) {
            ki_n64_fatal("Native audio cold reset failed");
        }
        KI_BOOT_AUDIO_TRACE("12F: Before decoder softboot", 0);
        decoder->SoftBoot();
        KI_BOOT_AUDIO_TRACE("12G: Before music command", music[0]);
        send(music[0]);
        KI_BOOT_AUDIO_TRACE("12H: Music command returned", music[0]);
    } catch (const DCSDecoder::ROMReadError &e) {
        rom_error(e);
    }
    unsigned clock = get_tv_type() == TV_PAL    ? 49656530u
                     : get_tv_type() == TV_MPAL ? 48628322u
                                                : 48681818u;
    unsigned divisor = ((2 * clock / 31250) + 1) / 2;
    if (!ki_n64_audio_clock_init(&output_clock, clock, divisor)) {
        ki_n64_fatal("Unsupported audio device clock");
    }
    assertf(((2 * clock / (31250 / ki_audio_dac_stride)) + 1) / 2 == divisor * ki_audio_dac_stride,
            "Audio quality clock mismatch");
    output_clock.denominator *= ki_audio_dac_stride;
    output_clock.divider *= ki_audio_dac_stride;
    divisor *= ki_audio_dac_stride;
    debugf("AUDIO_QUALITY applied=%u dac_stride=%u requested_rate=%u source_rate=31250 "
           "buffer_samples=%u prebuffer_samples=%u original_assets=%u\n",
           quality_applied, ki_audio_dac_stride, 31250 / ki_audio_dac_stride,
           audio_get_buffer_length(), PREBUFFER, (unsigned)!(ki_logpcm_mode & 1u));
    debugf(
        "AUDIO_RESET command=%u source_rate=31250 requested_rate=%u reported_rate=%d dac_clock=%u "
        "dac_divisor=%u buffer_samples=%d buffers=%d prebuffer_samples=%u pacing=device_exact\n",
        music[0], 31250 / ki_audio_dac_stride, audio_get_frequency(), clock, divisor,
        audio_get_buffer_length(), audio_get_num_buffers(), PREBUFFER);
    return reused_device;
}

extern "C" void ki_n64_audio_reset(const uint8_t music[4]) {
    flush_deferred_audio();
    reset_audio(music, false);
}

static void stop_playback(const char *label) {
    flush_deferred_audio();
    const unsigned discarded = ki_n64_audio_discard_unsubmitted();
    const uint8_t silence[4] = {};
    const bool reused_device = reset_audio(silence, true);
    debugf("%s ring=%u queued=%d dma_busy=%u reused_device=%u discarded=%u\n", label,
           written - read_at, audio_get_queued_buffers(), (unsigned)ki_n64_audio_dma_busy(),
           (unsigned)reused_device, discarded);
}

extern "C" void ki_n64_audio_leave_fight(void) {
    stop_playback("FIGHT_AUDIO_FLUSH");
}

extern "C" void ki_n64_audio_switch_movie(void) {
    ki_n64_ultra64_stop();
    stop_playback("MOVIE_AUDIO_FLUSH");
    movie_audio_restart = true;
}

extern "C" void ki_n64_audio_discard_pending_pcm(void) {
    flush_deferred_audio();
    /* Keep the decoder in place while the movie owns the fighter workspace. */
    read_at = written;
    ki_n64_audio_discard_unsubmitted();
}

extern "C" void ki_n64_audio_restart_practice(const uint8_t music[4]) {
    flush_deferred_audio();
    reset_audio(music, true);
}

extern "C" void ki_n64_audio_stage_music(const uint8_t music[4], unsigned tick) {
#ifdef KI_N64_ALT_MUSIC
    end_music_override();
#endif
    ki_audio_event_mapper_stage_music(&mapper, music);
    KiSoundEvent event = {};
    event.tick = tick;
    event.source = 0x880007e4;
    event.direct = 1;
    event.value = music[0];
    ki_n64_audio_event(nullptr, &event);
}

extern "C" bool ki_n64_audio_2013_announcer(void) {
    return audio_overrides & KI_AUDIO_ANNOUNCER;
}

extern "C" void ki_n64_audio_set_overrides(unsigned flags) {
    audio_overrides = flags;
}

extern "C" void ki_n64_audio_event(void *, const KiSoundEvent *event) {
    auto result = ki_audio_event_map(&mapper, &view, event);
    if (result.status == KI_AUDIO_EVENT_SOURCE_SILENT) {
        ++source_silent;
        return;
    }
    if (result.status == KI_AUDIO_EVENT_MISSING) {
        ++missing;
        debugf("AUDIO_MISSING tick=%u source=%08lx character=%u selector=%u\n",
               (unsigned)event->tick, (unsigned long)event->source, event->character, event->value);
        return;
    }
    assertf(result.status != KI_AUDIO_EVENT_INVALID_DATA, "Invalid audio table view");
    if (result.status != KI_AUDIO_EVENT_COMMAND) {
        return;
    }
    if (event->direct && result.command == 0) {
        ki_n64_combo_voices_stop();
#ifdef KI_N64_ALT_MUSIC
        end_music_override();
#endif
        replaced_breaker_burst = false;
    }
#ifdef KI_N64_ALT_MUSIC
    // The credits start with 77. Keep channel 1 muted for the percussion
    // that 78 adds later, without restarting the replacement recording.
    if (event->direct && event->source == 0x8802a4dc && result.command == 77 &&
        (audio_overrides & KI_AUDIO_CREDITS_MUSIC) && decoder && ki_n64_music_start(true)) {
        decoder->SetAudibleChannels(0xfc);
    }
#endif
    if (ki_n64_audio_2013_announcer() && event->direct && event->source == 0x8800b760 &&
        result.command == 5354 && ki_n64_ultra_combo_start(event->tick)) {
        ++events;
        return;
    }
    if (event->direct && event->source == 0x8800b760 && result.command == 5358) {
        // The arcade cue repeats every eight ticks. Replace the whole burst with one clip.
        if (!replaced_breaker_burst || event->tick - last_breaker_tick > 8) {
            replaced_breaker_burst =
                ki_n64_audio_2013_announcer() && ki_n64_combo_breaker_start(event->tick);
        }
        last_breaker_tick = event->tick;
        if (replaced_breaker_burst) {
            ++events;
            return;
        }
    }
    try {
        send(result.command);
    } catch (const DCSDecoder::ROMReadError &e) {
        rom_error(e);
    }
    ++events;
    /* Per-event USB printing disabled during normal play. */
}

static unsigned name_track_frames(unsigned command, int channel) {
    DCSDecoder::TrackInfo track;
    const bool found = decoder->GetTrackInfo(command, track);
    assertf(found && track.type == 1 && track.channel == channel && track.time && !track.looping,
            "Invalid fighter name command %u", command);
    return track.time;
}

static unsigned name_samples(unsigned frames) {
    /* One additional DCS frame covers a command queued partway through the
     * decoder's current block. `written` counts stereo frames at DAC rate. */
    return (frames + 1) * 240 / ki_audio_dac_stride;
}

extern "C" unsigned ki_n64_audio_name_ticks(unsigned command, unsigned side) {
    const unsigned count = name_samples(name_track_frames(command, side ? 1 : 2));
    /* The VS cue shares the right name's channel. It can be queued once
     * the name has been mixed, even while the DAC is playing the tail. */
    return (count * output_clock.denominator + output_clock.numerator - 1) / output_clock.numerator;
}

extern "C" void ki_n64_audio_mark_practice_name(unsigned command, unsigned tick) {
    const unsigned frames = name_track_frames(command, 1);
    practice_name_end = written + name_samples(frames);
    debugf("PRACTICE_NAME_AUDIO start tick=%u command=%u frames=%u end=%u\n", tick, command, frames,
           practice_name_end);
}

extern "C" bool ki_n64_audio_practice_name_played(unsigned tick) {
    /* SDK buffers stay full until DMA finishes. Counting whole buffers is
     * conservative for the buffer currently playing. */
    const unsigned queued = audio_get_queued_buffers() * audio_get_buffer_length();
    const unsigned played = read_at - queued;
    if ((int32_t)(played - practice_name_end) < 0) {
        return false;
    }
    debugf("PRACTICE_NAME_AUDIO done tick=%u played=%u\n", tick, played);
    return true;
}

extern "C" unsigned ki_n64_audio_gap_count(void) {
    return gaps;
}

extern "C" unsigned ki_n64_audio_pending_us(void) {
    const unsigned pending =
        written - read_at + audio_get_queued_buffers() * audio_get_buffer_length();
    return (uint64_t)pending * 1000000u / audio_get_frequency();
}

extern "C" void ki_n64_audio_pump(void) {
    if (pause_cue_active) {
        ki_n64_audio_service_pause_cue();
        return;
    }
    unsigned available = written - read_at;
    unsigned count = audio_get_buffer_length();
    /* The viewer has cleared its old PCM. Queue one extra buffer because a
     * DAC buffer can finish before the next simulation tick supplies audio. */
    if (!started && available < (movie_audio_restart ? 2 * count : PREBUFFER)) {
        return;
    }
    unsigned queued = audio_get_queued_buffers();
    if (started && queued < minimum_queued) {
        minimum_queued = queued;
    }
    if (started && !queued && !gap_latched) {
        ++gaps;
        gap_latched = true;
        debugf("AUDIO_GAP source_sample=%llu ring=%u\n", (unsigned long long)samples, available);
    }
    while (written - read_at >= count && audio_can_write()) {
        int16_t *out = audio_write_begin();
        for (unsigned i = 0; i < count; ++i) {
            out[2 * i] = out[2 * i + 1] = ring[(read_at + i) % RING];
        }
        read_at += count;
        audio_write_end();
        started = true;
        gap_latched = false;
    }
}

static void render_sample_span(unsigned count) {
    assertf(count <= RING, "Audio tick exceeds ring capacity");
    if (count > RING - (written - read_at)) {
        uint64_t wait_begin = get_ticks();
        ++backpressure_waits;
        /* Slow media/file work can leave a burst of fixed simulation ticks to
         * catch up. Retain every generated sample and let the actual DAC make
         * room; never overrun the ring or discard/duplicate/resample PCM. */
        do {
            ki_n64_audio_pump();
        } while (count > RING - (written - read_at));
        backpressure_us += TIMER_MICROS(get_ticks() - wait_begin);
    }
    uint64_t begin = get_ticks();
    try {
        // Span boundaries preserve ring wrapping and all PCM/hash work.
        unsigned remaining = count;
        while (remaining) {
            unsigned pos = written % RING, n = RING - pos;
            if (n > remaining) {
                n = remaining;
            }
            int16_t *span = ring + pos;
            if (ki_audio_exact_flags & 4) {
                decoder->GetNextSamples(span, n);
            } else {
                for (unsigned i = 0; i < n; ++i) {
                    span[i] = decoder->GetNextSample();
                }
            }
#ifdef KI_N64_ALT_MUSIC
            ki_n64_music_mix(span, n);
#endif
            ki_n64_combo_voices_mix(span, n);
            for (unsigned i = 0; i < n; ++i) {
                uint16_t bits = (uint16_t)span[i];
                pcm_hash = (pcm_hash ^ (bits & 255)) * 16777619u;
                pcm_hash = (pcm_hash ^ (bits >> 8)) * 16777619u;
            }
            written += n;
            remaining -= n;
        }
    } catch (const DCSDecoder::ROMReadError &e) {
        rom_error(e);
    }
    samples += count;
    unsigned elapsed = TIMER_MICROS(get_ticks() - begin);
    decode_us += elapsed;
    if (elapsed > maximum_decode_us) {
        maximum_decode_us = elapsed;
    }
    assertf(decoder->IsRunning(), "Native audio decoder stopped");
    ki_n64_audio_pump();
}

/* Deliver each sound command at exactly the sample it followed on the game
 * clock, including adjacent commands on the same simulation tick. */
static void render_queued_audio(unsigned count) {
    while (commands_read != commands_written) {
        const auto next = pending_commands[commands_read % command_slots];
        unsigned distance = next.sample - written;
        if (distance > count) {
            break;
        }
        if (distance) {
            render_sample_span(distance);
        }
        count -= distance;
        ++commands_read;
        deliver_command(next.command);
    }
    render_sample_span(count);
}

static void flush_deferred_audio() {
    if (!deferred_samples) {
        return;
    }
    unsigned n = deferred_samples;
    deferred_samples = 0;
    bool flat = ki_n64_audio_flat_active, overlap = ki_n64_audio_transform_overlap;
    ki_n64_audio_flat_active = true;
    ki_n64_audio_transform_overlap = ki_audio_dac_stride == 2 && (ki_logpcm_mode & 1u);
    render_queued_audio(n);
    ki_n64_audio_flat_active = flat;
    ki_n64_audio_transform_overlap = overlap;
}

extern "C" void ki_n64_audio_tick(void) {
    if (pause_cue_active) {
        return;
    }
    if (!ki_n64_audio_flat_active) {
        flush_deferred_audio();
    }
    unsigned count = ki_n64_audio_clock_next(&output_clock);
    if (ki_n64_audio_flat_active && started) {
        if (warehouse_shake_phase || deferred_samples) {
            const unsigned queued_us = ki_n64_audio_pending_us();
            constexpr unsigned defer_queue_min_us = 70000;
            constexpr unsigned catch_up_queue_threshold_us = 55000;
            constexpr unsigned gradual_catch_up_min_us = 50000;
            constexpr unsigned max_deferred_samples = 780;
            constexpr unsigned gradual_catch_up_samples = 64;
            constexpr unsigned last_defer_shake_phase = 2;

            // The device already has queued PCM. Keep at least 70 ms before
            // deferring work, counting the currently playing SDK buffer.
            const bool early_shake =
                warehouse_shake_phase && warehouse_shake_phase <= last_defer_shake_phase;
            if (early_shake && queued_us >= defer_queue_min_us &&
                deferred_samples < max_deferred_samples) {
                unsigned samples_to_defer = count;
                if (samples_to_defer > max_deferred_samples - deferred_samples) {
                    samples_to_defer = max_deferred_samples - deferred_samples;
                }
                deferred_samples += samples_to_defer;
                count -= samples_to_defer;
            } else if (deferred_samples &&
                       (!warehouse_shake_phase || queued_us < catch_up_queue_threshold_us)) {
                unsigned samples_to_render = deferred_samples;
                if (samples_to_render > gradual_catch_up_samples &&
                    queued_us >= gradual_catch_up_min_us) {
                    samples_to_render = gradual_catch_up_samples;
                }
                deferred_samples -= samples_to_render;
                count += samples_to_render;
            }
        }
    } else {
        flush_deferred_audio();
    }
    render_queued_audio(count);
}

extern "C" void ki_n64_audio_report(unsigned frame, unsigned tick) {

    ki_n64_dcs_vadpcm_report(frame, tick);
    debugf("AUDIO frame=%u tick=%u samples=%llu events=%u missing=%u source_silent=%u gaps=%u "
           "ring=%u queued=%d minimum_queued=%u decode_us=%llu max_decode_us=%u cache_hits=%u "
           "cache_misses=%u cache_bytes=%u cache_errors=%u pcm_fnv=%08lx backpressure_waits=%u "
           "backpressure_us=%llu started=%u\n",
           frame, tick, (unsigned long long)samples, events, missing, source_silent, gaps,
           written - read_at, audio_get_queued_buffers(),
           minimum_queued == UINT32_MAX ? 0 : minimum_queued, (unsigned long long)decode_us,
           maximum_decode_us, (unsigned)cache.hits, (unsigned)cache.misses, (unsigned)cache.bytes,
           (unsigned)cache.errors, (unsigned long)pcm_hash, backpressure_waits,
           (unsigned long long)backpressure_us, started);
}

static unsigned policy_audio_error;
extern "C" unsigned ki_n64_fighter_group_slots_get(void);

extern "C" void ki_n64_audio_policy_stop(void) {
    // This transition discards the old decoder and its PCM. Drop its timeline alongside it.
    deferred_samples = commands_read = commands_written = warehouse_shake_phase = 0;
    ki_n64_boxing_gym_audio_leave();
    ki_n64_combo_voices_stop();
#ifdef KI_N64_ALT_MUSIC
    end_music_override();
#endif
    ki_n64_dcs_vadpcm_close();
    if (device_initialized) {
        audio_close();
    }
    device_initialized = false;
    written = read_at = 0;
    started = gap_latched = false;
    delete decoder;
    decoder = nullptr;
}

extern "C" unsigned ki_n64_audio_cache_pages_get(void) {
    return cache.active_slots;
}

extern "C" unsigned ki_n64_audio_cache_required(unsigned n) {
    return (n == 1 || n == KiAudioRomCache::SLOTS) ? n * sizeof(KiAudioRomCache::Page) : 0;
}

extern "C" unsigned ki_n64_audio_policy_error(void) {
    return policy_audio_error;
}

extern "C" bool ki_n64_audio_cache_pages_set(unsigned n, unsigned reserve) {
    policy_audio_error = 0;
    if (n != 1 && n != KiAudioRomCache::SLOTS) {
        policy_audio_error = 1;
        return false;
    }
    if (n == KiAudioRomCache::SLOTS && ki_n64_fighter_group_slots_get() == 3) {
        policy_audio_error = 2;
        return false;
    }
    if (decoder || device_initialized) {
        policy_audio_error = 3;
        return false;
    }
    if (n == cache.active_slots && cache.pages) {
        return true;
    }
    heap_stats_t h;
    sys_get_heap_stats(&h);
    if (h.free < 0 || ki_n64_audio_cache_required(n) > (unsigned)h.free ||
        reserve > (unsigned)h.free - ki_n64_audio_cache_required(n) || !cache.configure(n)) {
        policy_audio_error = 4;
        return false;
    }
    return true;
}

extern "C" {
unsigned ki_audio_exact_flags = 0;
}

extern "C" bool ki_audio_exact_set(unsigned flags) {
    if ((flags & ~7u) || decoder || device_initialized) {
        return false;
    }
    ki_audio_exact_flags = flags;
    return true;
}

extern "C" {
bool ki_n64_audio_flat_active = false;
}

extern "C" {
bool ki_n64_audio_transform_overlap = false;
}

extern "C" void ki_n64_audio_tick_flat(void) {
    assertf(!ki_n64_audio_transform_overlap && !ki_n64_audio_flat_active, "Nested flat audio tick");
    ki_n64_audio_flat_active = true;
    ki_n64_audio_transform_overlap = ki_audio_dac_stride == 2 && (ki_logpcm_mode & 1u);
    ki_n64_audio_tick();
    ki_n64_audio_transform_overlap = false;
    ki_n64_audio_flat_active = false;
}

extern "C" void ki_n64_audio_spectral_admitted(void) {
    static bool noted;
    if (!noted) {
        noted = true;
        debugf(
            "AUDIO_SPECTRAL_ACTIVE prefix_frames=32 exact_gain=1 exact_cursor=1 exact_bands=1\n");
    }
}

extern "C" void ki_n64_audio_tick_coliseum(void) {
    ki_n64_audio_tick_flat();
}
