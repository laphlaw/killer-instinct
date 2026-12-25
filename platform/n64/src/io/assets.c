#include "assets.h"
#include "platform/n64/src/diagnostics/boot_trace.h"
#include "platform/n64/src/audio/audio.h"
#include "cart64_stage.h"
#include "cold_assets.h"
#include <libdragon.h>
#include <stdio.h>
#include <limits.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "files.inc"

static void asset_source_init(void) {
    // Standalone checkpoint must not silently choose the older SD package.
    use_sd = false;
    debugf("ASSETS source=rom sd_mounted=0 package=0 standalone=1\n");
}

/* The full SDK decode can occupy the CPU past the outgoing cue's next
 * buffer deadline. Keep the original asset bytes and decode in slices
 * while the match loader owns the audio clock. */
static bool asset_stream_into(const char *path, void *out, unsigned capacity, int *bytes) {
    char full[256];
    path_for(full, sizeof full, path);
    int decoded = 0;
    FILE *stream = asset_fopen(full, &decoded);
    if (!stream) {
        return false;
    }
    bool ok = decoded > 0 && (unsigned)decoded <= capacity;
    for (unsigned offset = 0; ok && offset < (unsigned)decoded;) {
        unsigned count = (unsigned)decoded - offset;
        if (count > 8192) {
            count = 8192;
        }
        ok = fread((uint8_t *)out + offset, 1, count, stream) == count;
        offset += count;
        ki_n64_audio_load_service();
    }
    if (fclose(stream)) {
        ok = false;
    }
    if (ok) {
        *bytes = decoded;
    }
    return ok;
}

/* SDK whole-file raw/LZ4 load into the caller's existing phase bank. The packer
 * checks actual codec in-place margin against that capacity; no second bank. */
bool ki_n64_asset_load_into(const char *path, void *buffer, unsigned capacity, int *bytes) {
    return ki_n64_asset_load_stage(path, buffer, capacity, bytes, NULL);
}

bool ki_n64_asset_load_stage(const char *path, void *buffer, unsigned capacity, int *bytes,
                             const KiStagePreload *preload) {
    if (!buffer || ((uintptr_t)buffer & 15) || !bytes || capacity > INT_MAX) {
        return false;
    }
    /* The reserved phase bank has room for the SDK's in-place decode.
     * Streaming LZ4 needs a separate contiguous 64 KiB history window. */
    ki_n64_audio_load_service();
    FILE *file = ki_n64_asset_fopen(path);
    if (!file) {
        return false;
    }
    struct stat info;
    bool ok = fstat(fileno(file), &info) == 0 && info.st_size > 0 && info.st_size <= INT_MAX;
    if (ok) {
        int length = (int)info.st_size, available = (int)capacity;
        uint8_t magic[4];
        ok = fread(magic, 1, sizeof magic, file) == sizeof magic && fseek(file, 0, SEEK_SET) == 0;
        if (ok &&
            (!memcmp(magic, "KIS3", 4) || !memcmp(magic, "KIS4", 4) || !memcmp(magic, "KIL1", 4))) {
            ok = ki_n64_cold_asset_load(file, length, buffer, capacity, bytes, preload);
            length = ok ? *bytes : 0;
        } else if (ok && !memcmp(magic, "KIZ1", sizeof magic)) {
            ok = ki_n64_cart64_stage_load(file, length, buffer, capacity, bytes);
            length = ok ? *bytes : 0;
        } else if (ok && !memcmp(magic, "DCA5", sizeof magic) &&
                   !strcmp(path, "/canyon/cache.bin") && ki_n64_audio_load_active()) {
            if (fclose(file)) {
                return false;
            }
            return asset_stream_into(path, buffer, capacity, bytes);
        } else if (ok) {
            ok = asset_loadf_into(file, &length, buffer, &available);
        }
        if (ok) {
            *bytes = length;
        }
    }
    if (fclose(file)) {
        ok = false;
    }
    ki_n64_audio_load_service();
    return ok;
}
