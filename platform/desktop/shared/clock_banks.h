#pragma once
#include "runtime/ai_clock/bout.h"
#include <limits.h>

static KiClockBank castleBank(const char *path) {
    int size = 0;
    const uint8_t *data = ki_asset_load(path, &size);
    if (!data || size <= 0) {
        fprintf(stderr, "Missing Castle clock bank %s\n", path);
        return (KiClockBank){0};
    }
    return (KiClockBank){.data = data, .size = (size_t)size};
}

/* Body and glow are consumed serially, including after a restore. Seek
 * independently of the renderer and never retain a borrowed frame. */
static const uint8_t *castleReadFrame(void *context, size_t offset, size_t bytes) {
    static uint8_t frame[12 * 1024];
    int handle = *(const int *)context;
    if (bytes > sizeof frame || offset > INT_MAX || ki_asset_seek(handle, (int)offset, SEEK_SET) ||
        ki_asset_read(frame, 1, (int)bytes, handle) != (int)bytes) {
        return NULL;
    }
    return frame;
}

static KiClockBank castleStream(const char *path, int *handle, const char *magic) {
    *handle = ki_asset_open(path);
    uint8_t header[16];
    if (*handle < 0 || ki_asset_read(header, 1, sizeof header, *handle) != sizeof header ||
        memcmp(header, magic, 4)) {
        fprintf(stderr, "Invalid clock stream %s\n", path);
        return (KiClockBank){0};
    }
    size_t bytes =
        (size_t)header[12] << 24 | (size_t)header[13] << 16 | (size_t)header[14] << 8 | header[15];
    return (KiClockBank){.size = bytes, .read = castleReadFrame, .context = handle};
}

static bool loadClockBanks(KiCastleBanks *banks) {
    static int body, glow;
    static bool attempted;
    if (!attempted) {
        attempted = true;
        *banks = (KiCastleBanks){.stream = castleStream("/fighter-stream.bin", &body, "KIFB"),
                                 .glow = castleStream("/fighter-effects.bin", &glow, "KIFE"),
                                 .effects = castleBank("/hit-effects.bin"),
                                 .hud = castleBank("/hud.bin"),
                                 .combo = castleBank("/combo.bin"),
                                 .castle_runs = ki_castle_runs};
    }
    return banks->stream.read && banks->glow.read && banks->effects.data &&
           banks->hud.data && banks->combo.data;
}

#include <inttypes.h>
/* The headless session records requests without opening an audio device. */
static void castleSound(void *context, const KiSoundEvent *event) {
    const KiArcadeAi *driver = context;
    fprintf(driver->trace, "CASTLE_SOUND %u %x %u %u %u %u %u\n", event->tick, event->source,
            event->value, event->character, event->side, event->direct, event->suppression);
}

static void traceFlatClock(KiArcadeAi *driver, const KiBoutClock *live, KiBoutScratch *scratch,
                           unsigned t, uint64_t frame) {
    bool fight = t >= KI_SESSION_CPU_START;
    KiArcadeAiTrial *trial = &scratch->flat.update;
    if (!fight) {
        fprintf(driver->trace, "CASTLE_READY %u %" PRIx64 " %" PRIx64 " %x\n", t, frame,
                scratch->flat.ready_gate, driver->rng_state);
    } else {
        if (live->stage == KI1_STAGE_CASTLE_INTERIOR) {
            fprintf(driver->trace, "CASTLE_TIMER %u %" PRIx64 " %" PRIx64 " %x\n", t,
                    live->time.phase.timer.earliest,
                    live->time.phase.timer.latest,
                    live->time.phase.timer.tick);
        }
        fprintf(driver->trace,
                "CASTLE_ACTIVE %u %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 " %x\n",
                t, frame, trial->engine.entry_cycles, trial->engine.return_cycles,
                trial->next.gate_before, trial->next.gate_after, driver->rng_state);
    }
}
