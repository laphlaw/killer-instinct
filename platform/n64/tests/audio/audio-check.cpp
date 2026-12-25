/* Isolated native DCS feasibility check: no game or AI output device.
 * L01/L02/L05/L07/L11: exact existing PCM, pinned inputs, bounded timing;
 * source decoder parity does not establish natural commands or DAC playback. */
#include "DCSDecoderNative.h"
#include "audio-check-data.h"
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#ifdef N64
#include <libdragon.h>
#define CHECK_LOG debugf

static uint64_t now_us() {
    return TIMER_MICROS(get_ticks());
}

static void heap_log(const char *phase) {
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    CHECK_LOG("AUDIO_HEAP phase=%s used=%d free=%d fragmented=%d\n", phase, heap.used, heap.free,
              heap.fragmented);
}
#else
#include <chrono>
#define CHECK_LOG std::printf

static uint64_t now_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

static void heap_log(const char *) {}
#endif

static uint32_t hash_byte(uint32_t hash, unsigned value) {
    return (hash ^ (value & 255)) * UINT32_C(16777619);
}

int main(int argc, char **argv) {
#ifdef N64
    (void)argc;
    (void)argv;
    debug_init_isviewer();
    timer_init();
    assertf(get_memory_size() == 8 * 1024 * 1024, "8 MiB Expansion Pak required");
    dfs_init(DFS_DEFAULT_LOCATION);
    const char *assets = "rom:/audio", *expected_path = "rom:/audio-expected.pcm";
#else
    if (argc != 3) {
        return 2;
    }
    const char *assets = argv[1], *expected_path = argv[2];
#endif
    heap_log("before");
    DCSDecoder::MinHost host;
    DCSDecoderNative decoder(&host);
    static uint8_t *roms[8];
    const unsigned chips[] = {10, 11, 12, 13, 33, 34, 35, 36};
    uint64_t load_start = now_us();
    for (unsigned i = 0; i < 8; ++i) {
        char path[2048];
        std::snprintf(path, sizeof(path), "%s/u%u-l1", assets, chips[i]);
        std::FILE *file = std::fopen(path, "rb");
        if (!file) {
            CHECK_LOG("AUDIO_FAIL missing_rom=%u\n", chips[i]);
            return 3;
        }
        roms[i] = static_cast<uint8_t *>(std::malloc(0x80000));
        if (!roms[i] || std::fread(roms[i], 1, 0x80000, file) != 0x80000 ||
            std::fgetc(file) != EOF) {
            CHECK_LOG("AUDIO_FAIL invalid_rom=%u\n", chips[i]);
            return 4;
        }
        std::fclose(file);
        decoder.AddROM(i + 2, roms[i], 0x80000);
    }
    unsigned rom_load_us = static_cast<unsigned>(now_us() - load_start);
    heap_log("roms");
    uint64_t boot_start = now_us();
    if (decoder.CheckROMs() != 1) {
        CHECK_LOG("AUDIO_FAIL rom_checksums=1\n");
        return 5;
    }
    decoder.SetDefaultVolume(255);
    decoder.HardBoot();
    decoder.SoftBoot();
    if (!decoder.IsRunning()) {
        CHECK_LOG("AUDIO_FAIL boot=1\n");
        return 6;
    }
    unsigned boot_us = static_cast<unsigned>(now_us() - boot_start);
    heap_log("booted");
    std::FILE *expected = std::fopen(expected_path, "rb");
    if (!expected) {
        CHECK_LOG("AUDIO_FAIL missing_expected=1\n");
        return 7;
    }
    CHECK_LOG("AUDIO_READY source_rate=31250 rom_bytes=4194304 samples=%u events=%u rom_load_us=%u "
              "boot_us=%u decoder_bytes=%u\n",
              KI_AUDIO_CHECK_SAMPLES, KI_AUDIO_CHECK_EVENTS, rom_load_us, boot_us,
              static_cast<unsigned>(sizeof(decoder)));
    static int16_t generated[960];
    static uint8_t reference[sizeof(generated)];
    unsigned event = 0, mismatches = 0, first_mismatch = UINT32_MAX;
    uint32_t actual_hash = UINT32_C(2166136261), expected_hash = actual_hash;
    uint64_t decode_us = 0, read_us = 0;
    unsigned worst_chunk_us = 0;
    for (unsigned sample = 0; sample < KI_AUDIO_CHECK_SAMPLES;) {
        unsigned count = KI_AUDIO_CHECK_SAMPLES - sample;
        if (count > 960) {
            count = 960;
        }
        uint64_t start = now_us();
        if (std::fread(reference, 2, count, expected) != count) {
            CHECK_LOG("AUDIO_FAIL short_expected=%u\n", sample);
            return 8;
        }
        read_us += now_us() - start;
        start = now_us();
        for (unsigned i = 0; i < count; ++i) {
            if (event < KI_AUDIO_CHECK_EVENTS &&
                sample + i >= ki_audio_check_schedule[event].sample) {
                unsigned command = ki_audio_check_schedule[event++].command;
                decoder.WriteDataPort(command >> 8);
                decoder.WriteDataPort(command & 255);
            }
            generated[i] = decoder.GetNextSample();
        }
        unsigned elapsed = static_cast<unsigned>(now_us() - start);
        decode_us += elapsed;
        if (elapsed > worst_chunk_us) {
            worst_chunk_us = elapsed;
        }
        for (unsigned i = 0; i < count; ++i) {
            uint16_t actual = static_cast<uint16_t>(generated[i]);
            unsigned want = reference[2 * i] | static_cast<unsigned>(reference[2 * i + 1]) << 8;
            actual_hash = hash_byte(hash_byte(actual_hash, actual), actual >> 8);
            expected_hash = hash_byte(hash_byte(expected_hash, want), want >> 8);
            if (actual != want) {
                if (first_mismatch == UINT32_MAX) {
                    first_mismatch = sample + i;
                }
                if (mismatches < 4) {
                    CHECK_LOG("AUDIO_MISMATCH sample=%u actual=%u expected=%u\n", sample + i,
                              actual, want);
                }
                ++mismatches;
            }
        }
        sample += count;
        if (sample % 120000 == 0) {
            CHECK_LOG("AUDIO_PROGRESS samples=%u decode_us=%llu\n", sample,
                      static_cast<unsigned long long>(decode_us));
        }
    }
    if (std::fgetc(expected) != EOF) {
        CHECK_LOG("AUDIO_FAIL extra_expected=1\n");
        return 9;
    }
    std::fclose(expected);
    heap_log("complete");
    unsigned passed = !mismatches && event == KI_AUDIO_CHECK_EVENTS && decoder.IsRunning();
    CHECK_LOG(
        "AUDIO_COMPLETE passed=%u samples=%u events=%u mismatches=%u first_mismatch=%u fnv=%08lx "
        "expected_fnv=%08lx decode_us=%llu worst_chunk_us=%u expected_read_us=%llu error=%u\n",
        passed, KI_AUDIO_CHECK_SAMPLES, event, mismatches, first_mismatch,
        static_cast<unsigned long>(actual_hash), static_cast<unsigned long>(expected_hash),
        static_cast<unsigned long long>(decode_us), worst_chunk_us,
        static_cast<unsigned long long>(read_us), !decoder.IsRunning());
#ifdef N64
    for (;;) {
    }
#else
    return passed ? 0 : 10;
#endif
}
