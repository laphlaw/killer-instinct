/* Loads and presents the N64 title, selection, ladder, and attract screens. */
#include "platform/n64/n64_error.h"
#include "platform/n64/src/audio/boxing_gym_native_audio.h"
#include "platform/n64/src/frontend/frontend.h"
#include "platform/n64/src/frontend/local_selection.h"
#include "platform/n64/src/frontend/records_frontend.h"
#include "platform/n64/src/frontend/selection_background.h"
#include "runtime/cabinet_ui.h"
#include "runtime/records_ui.h"
#include "platform/n64/src/io/assets.h"
#include "platform/n64/src/io/cold_assets.h"
#include "platform/n64/src/audio/audio.h"
#include "home_title_logo.h"
#include "menu_draw.h"
#include "platform/n64/src/audio/ultra64_voice.h"
#include "platform/n64/src/frontend/media/arcade_opening.h"
#include "sound_test_smoke.h"
#include "title_storm.h"
#include "core/render/fighters.h"
#include "core/effects/hit_effects_render.h"
#include "platform/n64/src/arenas/flat/stage_decode_rsp.h"
#include "platform/n64/src/render/display/frame_color.h"
#include "platform/n64/src/render/fighters/fighter_runtime.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static void cue(unsigned tick, unsigned source, unsigned command, unsigned ch, unsigned side) {
    if (command == 231 || command == 1416 || command == 1388) {
        ki_n64_audio_handoff_cue(command, tick);
    }
    KiSoundEvent e = {.tick = tick,
                      .source = source,
                      .value = command,
                      .character = ch,
                      .side = side,
                      .direct = 1};
    ki_n64_audio_event(NULL, &e);
}

static void title_music(unsigned tick) {
    const unsigned command = 9;
    cue(tick, 0x88022e6c, command, 0, 0);
    debugf("TITLE_MUSIC tick=%u command=%u\n", tick, command);
}

static void attract_audio(const KiN64Frontend *f) {
    KiSoundSink sink = ki_n64_ultra64_event;
    const KiSession *s = &f->session;
    if (s->home_attract) {
        ki_attract_arcade_events(NULL, s->attract_cycle, s->phase_ticks, s->ticks, sink, NULL);
    } else {
        ki_attract_sound_events(s->attract_cycle, s->phase_ticks, s->ticks, sink, NULL);
    }
}

/* Keep device delivery alive during file I/O. No interrupt performs decoding or
 * filesystem operations. Reads remain exact and use the selected asset backend. */
static void *load(const char *name, int *bytes, void *buffer, unsigned capacity) {
    int h = ki_n64_asset_open(name);
    assertf(h >= 0, "UI asset open failed: %s", name);
    int n = ki_n64_asset_size(h);
    assertf(n > 0, "UI asset length failed: %s", name);
    assertf(!buffer || (unsigned)n <= capacity, "UI bank capacity exceeded: %s", name);
    uint8_t *p = buffer ? buffer : malloc(n);
    assertf(p, "UI allocation failed: %s (%d bytes)", name, n);
    for (unsigned at = 0; at < (unsigned)n;) {
        unsigned count = (unsigned)n - at;
        if (count > 16384) {
            count = 16384;
        }
        if (!ki_n64_asset_read_at(h, at, p + at, count)) {
            ki_n64_fatal("UI asset read failed: %s", name);
        }
        at += count;
        /* While the last victory frame is on screen, the next menu can
         * spend hundreds of milliseconds reading this bank. */
        ki_n64_audio_pump();
    }
    ki_n64_asset_close(h);
    *bytes = n;
    return p;
}

static void release_media(KiN64Frontend *f) {
    ki_n64_opening_release();
    ki_n64_movie_frames_close(f->frames);
    ki_n64_media_frames_close(f->media);
    f->frames = NULL;
    f->media = NULL;
    f->media_kind = 0;
}

enum { SELECTION_PAGE = 16384 };

extern int ki_n64_media_lz4(const uint8_t *, size_t, uint8_t *, size_t);

static void selection_flash_release(KiN64Frontend *f) {
    if (!f->selection_flash_frames[0]) {
        return;
    }
    ki_n64_fighter_selection_release();
    memset(f->selection_flash_frames, 0, sizeof f->selection_flash_frames);
    f->selection_flash_ready = 0;
}

static uint16_t *selection_flash_prepare(KiN64Frontend *f, unsigned frame) {
    assertf(frame > 0 && frame <= 4, "Invalid selection flash frame");
    if (!f->selection_flash_frames[0]) {
        ki_n64_fighter_selection_acquire(f->selection_flash_frames);
    }
    uint16_t *pixels = f->selection_flash_frames[frame - 1];
    if (!(f->selection_flash_ready & (1u << frame))) {
        ki_selection_backdrop_draw(&f->selection, pixels, frame);
        f->selection_flash_ready |= 1u << frame;
    }
    return pixels;
}

static void selection_preload_clear(KiN64Frontend *f) {
    if (f->selection_file) {
        ki_n64_asset_close(f->selection_file - 1);
    }
    f->selection_file = f->selection_asset = f->selection_received = 0;
}

static bool selection_preload_chunk(KiN64Frontend *f) {
    static const char *const paths[] = {"/selection-ui.bin", "/selection-art.bin"};
    const unsigned asset = f->selection_asset;
    if (asset >= 2 || f->selection_paged_unavailable) {
        return false;
    }
    const unsigned offset = asset ? ((unsigned)f->selection_sizes[0] + 15u) & ~15u : 0;
    if (!f->selection_file) {
        int handle = ki_n64_asset_open(paths[asset]);
        uint32_t header[4];
        if (!(handle >= 0 && ki_n64_asset_read_at(handle, 0, header, sizeof header))) {
            ki_n64_fatal("Missing selection asset");
        }
        if (asset == 0 && header[0] != 0x4b495531) {
            ki_n64_asset_close(handle);
            f->selection_paged_unavailable = true;
            return false;
        }
        int length = ki_n64_asset_size(handle);
        unsigned pages = (header[1] + SELECTION_PAGE - 1) / SELECTION_PAGE;
        assertf(header[0] == 0x4b495531 && header[3] == SELECTION_PAGE && header[1] > 0 &&
                    offset <= f->bank_bytes && header[1] <= f->bank_bytes - offset && length > 0 &&
                    header[2] == 16 + ((pages * 8 + 15) & ~15u) && header[2] < (unsigned)length,
                "Invalid paged selection asset");
        f->selection_file = handle + 1;
        f->selection_file_bytes = (unsigned)length;
        f->selection_sizes[asset] = header[1];
        f->selection_payload = header[2];
    }

    const int handle = f->selection_file - 1;
    const unsigned page = f->selection_received / SELECTION_PAGE;
    unsigned count = (unsigned)f->selection_sizes[asset] - f->selection_received;
    if (count > SELECTION_PAGE) {
        count = SELECTION_PAGE;
    }
    uint32_t record[2];
    const unsigned extent = f->selection_file_bytes - f->selection_payload;
    if (!(ki_n64_asset_read_at(handle, 16 + page * sizeof record, record, sizeof record) &&
          record[1] > 0 && record[1] <= count && record[0] <= extent &&
          record[1] <= extent - record[0])) {
        ki_n64_fatal("Invalid selection page");
    }
    const unsigned position = f->selection_payload + record[0];
    uint8_t *destination = (uint8_t *)f->bank + offset + f->selection_received;
    if (record[1] == count) {
        if (!ki_n64_asset_read_at(handle, position, destination, count)) {
            ki_n64_fatal("Short raw selection page");
        }
    } else {
        uint8_t *input = f->ending_metadata_scratch;
        /* Each page can read the previous 64 KiB already decoded in this bank.
         * The media decoder bounds the final run to this page's end, and
         * returns the bytes it wrote as an int. */
        if (!(input && ki_n64_asset_read_at(handle, position, input, record[1]) &&
              (unsigned)ki_n64_media_lz4(input, record[1], destination, count) == count)) {
            ki_n64_fatal("Selection page decode failed");
        }
    }
    f->selection_received += count;
    if (f->selection_received == (unsigned)f->selection_sizes[asset]) {
        ki_n64_asset_close(handle);
        f->selection_file = f->selection_received = 0;
        ++f->selection_asset;
    }
    return true;
}

bool ki_n64_frontend_preload_after_victory(KiN64Frontend *f) {
    return f->media_kind == 2 && f->session.phase == KI_SESSION_VICTORY_MOVIE &&
           selection_preload_chunk(f);
}

static void release_ui(KiN64Frontend *f) {
    if (f->stage_preload) {
        ki_n64_stage_preload_stop(f->stage_preload);
        f->stage_preload = NULL;
    }
    f->stage_preload_attempted = false;
    f->selection_flash_borrowed = false;
    selection_flash_release(f);
    selection_preload_clear(f);
    f->records_art_loaded = false;
    f->selection_backdrop_cached = false;
    ki_n64_selection_background_release();
    f->title_break.ready = false;
    ki_records_attract_bind(NULL);
    if (!f->bank) {
        free(f->art);
        free(f->ui);
    }
    f->art = f->ui = NULL;
    memset(&f->selection, 0, sizeof f->selection);
}

static void load_ui(KiN64Frontend *f) {
    if (f->ui) {
        return;
    }
    int a, b;
    assertf(f->bank, "UI requires reserved arena/menu bank");
    const uint64_t start = get_ticks();
    const uint64_t denominator = (uint64_t)TICKS_PER_SECOND * 1000000;
    const unsigned prefetched =
        (f->selection_asset ? (unsigned)f->selection_sizes[0] : 0) +
        (f->selection_asset == 2 ? (unsigned)f->selection_sizes[1] : f->selection_received);
    const bool service_audio = f->ui_audio_allowed && !ki_n64_audio_load_active() &&
                               (f->media_kind == 2 || f->session.phase == KI_SESSION_LADDER);
    unsigned delivered = 0;
    while (selection_preload_chunk(f)) {
        if (service_audio) {
            unsigned due = (get_ticks() - start) * 58981183ULL / denominator;
            while (delivered < due) {
                ki_n64_audio_tick_flat();
                ++delivered;
            }
            ki_n64_audio_pump();
        } else {
            ki_n64_audio_load_service();
        }
    }
    if (f->selection_asset == 2) {
        b = f->selection_sizes[0];
        a = f->selection_sizes[1];
        f->ui = f->bank;
        f->art = (uint8_t *)f->bank + (((unsigned)b + 15u) & ~15u);
        if (f->media_kind == 2) {
            debugf("CART_SELECTION_PRELOAD bytes=%u total=%u finish_us=%u\n", prefetched, a + b,
                   TIMER_MICROS(get_ticks() - start));
        }
        selection_preload_clear(f);
    } else {
        if (!ki_n64_asset_load_into("/selection-ui.bin", f->bank, f->bank_bytes, &b)) {
            ki_n64_fatal("Cartridge selection UI load failed");
        }
        const unsigned art_offset = ((unsigned)b + 15u) & ~15u;
        f->ui = f->bank;
        f->art = (uint8_t *)f->bank + art_offset;
        if (!(art_offset <= f->bank_bytes &&
              ki_n64_asset_load_into("/selection-art.bin", f->art, f->bank_bytes - art_offset,
                                     &a))) {
            ki_n64_fatal("Cartridge selection art load failed");
        }
    }
    /* The cartridge files and their reserved addresses are fixed. Validate
     * the original records on first bind and restore the clean descriptor
     * after each exact page reload. */
    if (f->selection_template.data == f->ui && f->selection_template.art.bytes == f->art) {
        f->selection = f->selection_template;
    } else {
        if (!ki_selection_init(&f->selection, f->art, a, f->ui, b)) {
            ki_n64_fatal("Malformed original selection assets");
        }
        f->selection_template = f->selection;
    }
    /* Debug character/stage shortcuts leave the selection/session path before
     * capture_palettes. Morphs and projectiles still need the original bank
     * after arena loading reuses the UI buffer. Own the immutable colors now. */
    memcpy(f->source_palettes, f->selection.palettes, sizeof f->source_palettes);
    ki_fighters_source_palettes(f->source_palettes, 67);
    ki_selection_feedback(&f->selection, f->session.palettes, f->session.confirmed);
    ki_selection_step(&f->selection, &f->session);
}

static KiN64TitleStorm *title_storm(KiN64Frontend *f) {
    /* Reuse the unused tail of the selection bank while the home title is open. */
    const size_t bytes = (sizeof(KiN64TitleStorm) + 15u) & ~15u;
    assertf(f->bank_bytes >= bytes, "Title storm workspace unavailable");
    uint8_t *storage = (uint8_t *)f->bank + ((f->bank_bytes - bytes) & ~15u);
    assertf(f->selection.art.bytes + f->selection.art.size <= storage,
            "Title storm workspace overlaps selection art");
    return (KiN64TitleStorm *)storage;
}

static void load_home_title(KiN64Frontend *f) {
    int bytes = 0;
    f->records_art_loaded = false;
    f->selection_backdrop_cached = false;
    f->title_break.ready = false;
    f->title_storm_loaded = false;
    f->title_presented = NULL;
    ki_records_attract_bind(NULL);
    assertf(f->records_scratch && f->media_scratch && f->media_scratch_bytes >= 153600,
            "Title image scratch unavailable");
    if (!ki_n64_asset_load_into("/cabinet-title.bin", f->records_scratch, 153600, &bytes)) {
        ki_n64_fatal("Title image load failed");
    }
    const uint8_t *packet = (const uint8_t *)f->records_scratch;
    assertf(bytes >= 23 && !memcmp(packet, "KICT\1\0\0\0", 8), "Invalid title image");
    unsigned count = 0;
    uint16_t *image = f->media_scratch;
    for (int at = 20; at < bytes; at += 3) {
        assertf(bytes - at >= 3, "Truncated title image");
        unsigned run = packet[at] + 1, color = (unsigned)packet[at + 1] << 8 | packet[at + 2];
        assertf(run <= 320 * 240 - count, "Title image exceeds canvas");
        for (unsigned i = 0; i < run; ++i) {
            image[count++] = (uint16_t)color;
        }
    }
    assertf(count == 320 * 240, "Incomplete title image");

    const int bank = ki_n64_asset_open("/title-storm.bin");
    if (bank < 0) {
        return;
    }
    load_ui(f);
    KiN64TitleStorm *storm = title_storm(f);
    const int size = ki_n64_asset_size(bank);
    assertf(size >= TITLE_STORM_HEADER && (unsigned)size <= sizeof storm->asset &&
                ki_n64_asset_read_at(bank, 0, storm->asset, size),
            "Invalid title storm asset");
    ki_n64_asset_close(bank);
    const uint8_t *header = storm->asset;
    storm->matte_bytes = (unsigned)header[4] << 24 | (unsigned)header[5] << 16 |
                         (unsigned)header[6] << 8 | header[7];
    assertf(!memcmp(header, "KIT3", 4) && storm->matte_bytes <= TITLE_MAX_MATTE &&
                TITLE_STORM_HEADER + storm->matte_bytes == (unsigned)size,
            "Invalid title storm header");
    unsigned pixels = 0;
    for (unsigned i = 0; i < storm->matte_bytes; ++i) {
        pixels += (storm->asset[TITLE_STORM_HEADER + i] & 127) + 1;
    }
    assertf(pixels == 320 * 240, "Invalid title logo matte");
    stage_decode_rsp_to_rgba(image, image);
    ki_selection_art_background(&f->selection.art, f->records_scratch);
    stage_decode_rsp_to_rgba(f->records_scratch, f->records_scratch);
    data_cache_hit_writeback(f->records_scratch, 320 * 240 * sizeof(uint16_t));
    storm->started = get_ticks();
    storm->rng = (unsigned)storm->started;
    storm->next_flash = 0;
    title_storm_schedule(storm);
    f->title_storm_start = f->session.ticks;
    f->title_storm_loaded = true;
}

static KiN64MediaFrames *open_media(KiN64Frontend *f, const char *path, const unsigned *counts,
                                    unsigned clips) {
    return f->media_scratch ? ki_n64_media_frames_open_buffer(path, counts, clips, f->media_scratch,
                                                              f->media_scratch_bytes)
                            : ki_n64_media_frames_open(path, counts, clips);
}

static void load_versus(KiN64Frontend *f) {
    unsigned side = ki_session_fight_side(&f->session, 0);
    const unsigned characters[2] = {f->session.characters[side], f->session.characters[side ^ 1]};
    if (f->media_kind == 1 && f->media_characters[0] == characters[0] &&
        f->media_characters[1] == characters[1]) {
        return;
    }
    release_media(f);
    f->frames = f->media_scratch
                    ? ki_n64_movie_frames_open_buffer(f->media_scratch, f->media_scratch_bytes)
                    : ki_n64_movie_frames_open();
    /* All514 original frames are verified on both target sides by the
     * maintained cache diagnostic. Keep format/extent checks live, but
     * avoid rehashing every decoded byte on every ordinary presentation. */
    ki_n64_movie_frames_set_verify(f->frames, false);
    f->media_kind = 1;
    memcpy(f->media_characters, characters, sizeof f->media_characters);
    /* Records and versus never run together. Ladder presentation uses the
     * separate interpolation plane for its backdrop during versus pre-roll. */
    if (f->records_scratch) {
        ki_n64_cart64_versus_picture_workspace(f->frames, f->records_scratch, 320 * 240 * 2);
    }
    if (f->session.phase != KI_SESSION_MATCH_LOAD &&
        (f->session.phase != KI_SESSION_LADDER || !f->records_scratch)) {
        ki_n64_cart64_versus_prime(f->frames, characters);
    }
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("UI_MEDIA victory=0 character1=%u character2=%u clip1=0 clip2=0 canvas=154112 "
           "heap_free=%d cached_frames=1\n",
           characters[0], characters[1], heap.free);
}

static unsigned movie_catalog_entries(void) {
    const int bytes = dfs_rom_size("/fmv/index.bin");
    return bytes > 0 ? bytes / KI_N64_CART_MOVIE_ENTRY_BYTES : 0;
}

static bool has_eyedol_victory(void) {
    return movie_catalog_entries() == KI_N64_CART_EYEDOL_VICTORY + 1;
}

static void load_victory(KiN64Frontend *f, unsigned character) {
    unsigned characters[2] = {character, f->session.characters[1]};
    if (f->media_kind == 2 && f->media_characters[0] == characters[0]) {
        return;
    }
    release_media(f);
    unsigned counts[KI_CHARACTER_COUNT];
    const unsigned clips = KI_CHARACTER_COUNT - !has_eyedol_victory();
    for (unsigned ch = 0; ch < clips; ++ch) {
        counts[ch] = ki_movie_victory_frames(ch);
    }
    f->media = open_media(f, "/victory-frames.bin", counts, clips);
    /* The full target diagnostic verifies every source frame and seek. */
    ki_n64_media_frames_set_verify(f->media, false);
    f->media_kind = 2;
    memcpy(f->media_characters, characters, sizeof characters);
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("UI_MEDIA victory=1 character1=%u character2=%u clip1=0 clip2=0 canvas=154624 "
           "heap_free=%d cached_frames=1\n",
           characters[0], characters[1], heap.free);
}

static void load_attract(KiN64Frontend *f) {
    if (f->media_kind == 3) {
        return;
    }
    release_media(f);
    unsigned counts[KI_ATTRACT_SCENES];
    for (unsigned i = 0; i < KI_ATTRACT_SCENES; ++i) {
        counts[i] = ki_attract_scenes[i].frames;
    }
    if (f->records_scratch) {
        // Attract owns the image plane while the arena and records are inactive.
        assertf(!f->records_backdrop, "Attract directory overlaps records backdrop");
        f->media = ki_n64_media_frames_open_workspaces(
            "/attract-frames.bin", counts, KI_ATTRACT_SCENES, f->media_scratch,
            f->media_scratch_bytes, f->records_scratch, 320 * 240 * sizeof(uint16_t));
    } else {
        f->media = open_media(f, "/attract-frames.bin", counts, KI_ATTRACT_SCENES);
    }
    /* Full target diagnostic checks all1536 original clean frames. */
    ki_n64_media_frames_set_verify(f->media, false);
    f->media_kind = 3;
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("UI_ATTRACT_CACHE cycle=%u canvas=154624 heap_free=%d\n", f->session.attract_cycle,
           heap.free);
}

/* Exact metadata prefix; logical length remains that of the original KIEDv2
 * bank even when the ROM stores no compressed movie payloads. */
enum { ENDING_CACHE_KIND = 4 };

static unsigned ending_movie_clips(void) {
    return movie_catalog_entries() >= KI_N64_CART_EYEDOL_VICTORY ? KI_ENDING_MOVIE_CLIPS
                                                                 : KI_N64_CART_LEGACY_ENDINGS;
}

static bool ending_phase(KiSessionPhase phase) {
    return phase == KI_SESSION_BOSS_MOVIE || phase == KI_SESSION_ENDING_MOVIE ||
           phase == KI_SESSION_CREDITS;
}

static void release_endings(KiN64Frontend *f) {
    if (f->ending_metadata != f->ending_metadata_scratch) {
        free(f->ending_metadata);
    }
    f->endings = NULL;
    f->ending_metadata = NULL;
    f->credits_base_tick = 0;
}

static void load_ending_metadata(KiN64Frontend *f) {
    if (!f->endings) {
        int bytes;
        f->ending_metadata = f->ending_metadata_scratch;
        if (!f->ending_metadata) {
            f->ending_metadata = malloc(KI_ENDINGS_DIRECTORY_BYTES);
        }
        assertf(f->ending_metadata, "Ending metadata prefix allocation failed");
        load("/ending-metadata.bin", &bytes, f->ending_metadata, KI_ENDINGS_DIRECTORY_BYTES);
        assertf(bytes >= KI_ENDINGS_LEGACY_DIRECTORY_BYTES,
                "Ending metadata prefix length invalid");
        const uint8_t *p = f->ending_metadata;
        const unsigned logical =
            (unsigned)p[8] | (unsigned)p[9] << 8 | (unsigned)p[10] << 16 | (unsigned)p[11] << 24;
        f->endings = &f->ending_view;
        if (!ki_endings_view_init(f->endings, f->ending_metadata, bytes, logical)) {
            ki_n64_fatal("Malformed original ending metadata");
        }
    }
}

static void load_endings(KiN64Frontend *f) {
    load_ending_metadata(f);
    if (f->session.phase == KI_SESSION_CREDITS) {
        release_media(f);
        return;
    }
    if (f->media_kind == ENDING_CACHE_KIND) {
        return;
    }
    release_media(f);
    const unsigned clips = ending_movie_clips();
    assertf(clips == KI_N64_CART_LEGACY_ENDINGS || clips == KI_ENDING_MOVIE_CLIPS,
            "Ending cache scene count invalid");
    unsigned counts[KI_ENDING_MOVIE_CLIPS];
    for (unsigned i = 0; i < clips; ++i) {
        counts[i] = ki_ending_clip(i)->frames;
    }
    /* Credits close the movie before the initials backdrop uses this plane. */
    if (f->records_scratch) {
        assertf(!f->records_backdrop, "Ending directory overlaps records backdrop");
        f->media = ki_n64_media_frames_open_workspaces(
            "/ending-frames.bin", counts, clips, f->media_scratch, f->media_scratch_bytes,
            f->records_scratch, 320 * 240 * sizeof(uint16_t));
    } else {
        f->media = open_media(f, "/ending-frames.bin", counts, clips);
    }
    ki_n64_media_frames_set_verify(f->media, false);
    f->media_kind = ENDING_CACHE_KIND;
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("UI_ENDING_CACHE metadata=%u state=%u canvas=154624 directory=38676 heap_free=%d\n",
           KI_ENDINGS_DIRECTORY_BYTES, (unsigned)sizeof *f->endings, heap.free);
}

static void ending_events(KiN64Frontend *f) {
    KiSession *s = &f->session;
    if (!f->active) {
        f->ending_event_valid = f->ending_exit_pending = false;
        return;
    }
    if (f->ending_exit_pending) {
        cue(s->ticks, 0x8802bdd8, 0, 0, 0);
        f->ending_exit_pending = false;
        if (s->phase == KI_SESSION_TITLE) {
            title_music(s->ticks);
        }
    }
    if (!ending_phase(s->phase)) {
        f->ending_event_valid = false;
        return;
    }
    if (f->ending_event_valid && f->ending_event_tick == s->ticks &&
        f->ending_event_local == s->phase_ticks && f->ending_event_phase == s->phase) {
        return;
    }
    assertf(f->endings, "Ending events require live metadata");
    if (s->phase == KI_SESSION_BOSS_MOVIE) {
        ki_boss_view_events(f->endings, s->boss_movie_kind, s->phase_ticks, s->ticks,
                            ki_n64_audio_event, NULL);
    } else if (s->phase == KI_SESSION_ENDING_MOVIE) {
        ki_endings_view_events(f->endings, s->characters[0], s->phase_ticks, s->ticks,
                               ki_n64_audio_event, NULL);
    } else {
        ki_credits_events(s->phase_ticks, s->ticks, ki_n64_audio_event, NULL);
    }
    f->ending_event_tick = s->ticks;
    f->ending_event_local = s->phase_ticks;
    f->ending_event_phase = s->phase;
    f->ending_event_valid = true;
}

enum {
    EXTRA_LEFT = KI_FMV_HOLD_LEFT,
    EXTRA_RIGHT = KI_FMV_HOLD_RIGHT,
    EXTRA_UP = 4,
    EXTRA_DOWN = 8,
    EXTRA_B = 16,
    EXTRA_A = 128
};

static const KiEndingSceneInfo *extras_ending_scene(const KiN64Frontend *f, unsigned tick,
                                                    unsigned *local) {
    return ki_fmv_ending(ki_fmv_menu_clip(&f->extras_menu), f->extras_menu.character, tick, local);
}

static KiFmvPicture extras_picture_at(void *context, unsigned tick) {
    KiN64Frontend *f = context;
    const unsigned clip = ki_fmv_menu_clip(&f->extras_menu);
    unsigned local = 0;
    const KiEndingSceneInfo *ending = extras_ending_scene(f, tick, &local);
    if (ending) {
        const unsigned rate = ki_n64_cart64_movie_rate(f->media, ki_ending_clip_index(ending->id));
        const unsigned span = ending->frames * ending->cadence;
        const unsigned picture = local < span ? local / (ending->cadence / rate)
                                              : ending->frames * rate + (local - span) / 3;
        return (KiFmvPicture){ending->id, picture};
    }
    if (clip == EXTRA_OPENING) {
        unsigned opening_tick = tick;
        unsigned scene = ki_attract_arcade_scene_at(0, &opening_tick);
        if (ki_n64_opening_scene(scene)) {
            return (KiFmvPicture){scene, ki_n64_opening_picture(scene, opening_tick)};
        }
    }
    return ki_fmv_picture(clip, f->extras_menu.character, tick);
}

static void extras_open(KiN64Frontend *f) {
    f->extras_menu.page = FMV_EXTRAS;
    f->extras_menu.row = 0;
    f->extras_menu.eyedol_victory = has_eyedol_victory();
    f->extras_eyedol_ending = ending_movie_clips() == KI_ENDING_MOVIE_CLIPS;
    f->extras_open = true;
    f->extras_available = (1u << EXTRA_CLIPS) - 1;
}

static void extras_begin_clip(KiN64Frontend *f) {
    f->extras_playing = true;
    f->extras_menu_music_stopped = false;
    f->extras_transport = (KiFmvTransport){.loop = f->extras_transport.loop};
    const unsigned clip = ki_fmv_menu_clip(&f->extras_menu);
    switch (clip) {
    case EXTRA_STORY:
    case EXTRA_OPENING:
        load_attract(f);
        break;
    case EXTRA_VICTORY:
        load_victory(f, f->extras_menu.character);
        break;
    case EXTRA_ENDING:
    case EXTRA_BOSS_1:
    case EXTRA_BOSS_2:
        load_endings(f);
        break;
    case EXTRA_CREDITS:
        load_ending_metadata(f);
        break;
    case EXTRA_VERSUS:
        f->frames = ki_n64_movie_frames_open_buffer(f->media_scratch, f->media_scratch_bytes);
        ki_n64_movie_frames_set_verify(f->frames, false);
        break;
    }
    debugf("EXTRAS_PLAY character=%u clip=%u\n", f->extras_menu.character, clip);
}

static bool extras_has_clip_audio(unsigned clip) {
    return clip != EXTRA_STORY && clip != EXTRA_VERSUS;
}

static void extras_stop_sound(KiN64Frontend *f, unsigned clip) {
    if (clip == EXTRA_OPENING) {
        ki_n64_ultra64_stop();
    }
    cue(f->session.ticks, 0x8802bdd8, 0, 0, 0);
}

static void extras_pause_sound(KiN64Frontend *f, unsigned clip) {
    if (f->extras_menu_music_stopped) {
        return;
    }
    f->extras_menu_music_stopped = !extras_has_clip_audio(clip);
    if (f->ui_audio_allowed) {
        ki_n64_audio_discard_pending_pcm();
    }
    extras_stop_sound(f, clip);
}

static void extras_play_tick(KiN64Frontend *f, unsigned clip, unsigned tick) {
    const unsigned character = f->extras_menu.character;
    switch (clip) {
    case EXTRA_VICTORY:
        ki_movie_victory_events(character, tick, f->session.ticks, 0, ki_n64_audio_event, NULL);
        break;
    case EXTRA_ENDING:
        ki_endings_view_events(f->endings, character, tick, f->session.ticks, ki_n64_audio_event,
                               NULL);
        break;
    case EXTRA_BOSS_1:
    case EXTRA_BOSS_2:
        ki_boss_view_events(f->endings, clip == EXTRA_BOSS_2, tick, f->session.ticks,
                            ki_n64_audio_event, NULL);
        break;
    case EXTRA_CREDITS:
        ki_credits_events(tick, f->session.ticks, ki_n64_audio_event, NULL);
        break;
    case EXTRA_OPENING:
        ki_attract_arcade_events(NULL, 0, tick, f->session.ticks, ki_n64_ultra64_event, NULL);
        break;
    case EXTRA_STORY:
    case EXTRA_VERSUS:
        break;
    }
}

static unsigned extras_clears(const KiN64Frontend *f) {
    return f->extras_debug_unlock ? KI_RECORD_ARCADE_CLEAR_MASK : f->records.arcade_clears;
}

static void extras_step(KiN64Frontend *f, unsigned held, unsigned buttons, bool confirm,
                        bool back) {
    KiFmvTransport *transport = &f->extras_transport;
    KiFmvMenu *menu = &f->extras_menu;
    back |= (buttons & EXTRA_B) != 0;
    confirm |= (buttons & EXTRA_A) != 0;
    if (f->extras_playing) {
        const unsigned clip = ki_fmv_menu_clip(menu);
        const unsigned duration = ki_fmv_duration(clip, menu->character);
        unsigned direction = buttons & KI_FMV_HOLD_HORIZONTAL;
        if (direction) {
            direction = (direction & EXTRA_RIGHT) ? EXTRA_RIGHT : EXTRA_LEFT;
        } else {
            direction = ki_fmv_repeat(transport, held, 1);
        }
        if (back || (!transport->paused && !transport->loop && transport->next_tick >= duration)) {
            release_media(f);
            release_endings(f);
            f->extras_playing = false;
            if (f->title_storm_loaded) {
                /* Media borrows both title image planes. Restore them only
                 * when leaving a clip, keeping the weather clock running. */
                KiN64TitleStorm *storm = title_storm(f);
                const uint64_t started = storm->started;
                const unsigned rng = storm->rng, peak = storm->peak;
                const double next_flash = storm->next_flash;
                const unsigned title_tick = f->title_storm_start;
                load_home_title(f);
                storm = title_storm(f);
                storm->started = started;
                storm->rng = rng;
                storm->peak = peak;
                storm->next_flash = next_flash;
                f->title_storm_start = title_tick;
            }
            if (extras_has_clip_audio(clip) || f->extras_menu_music_stopped) {
                if (f->ui_audio_allowed) {
                    ki_n64_audio_switch_movie();
                } else {
                    extras_stop_sound(f, clip);
                }
                cue(f->session.ticks, 0x88022e6c, 9, 0, 0);
            }
            debugf("EXTRAS_STOP clip=%u tick=%u\n", clip, ki_fmv_tick(transport));
        } else if (confirm || direction || (buttons & EXTRA_DOWN)) {
            if (confirm) {
                transport->paused = !transport->paused;
                transport->held_direction = 0;
                if (transport->paused) {
                    extras_pause_sound(f, clip);
                }
            } else if (direction) {
                if (buttons & KI_FMV_HOLD_HORIZONTAL) {
                    ki_fmv_arm_repeat(transport, direction);
                }
                const unsigned previous = transport->next_tick;
                const bool was_paused = transport->paused;
                if (!was_paused) {
                    extras_pause_sound(f, clip);
                }
                ki_fmv_step(transport, duration, direction == EXTRA_RIGHT, extras_picture_at, f);
                if (was_paused && transport->next_tick == previous) {
                    ++f->session.ticks;
                    return;
                }
            } else {
                transport->loop = !transport->loop;
            }
            ++f->extras_revision;
            debugf("EXTRAS_CONTROL clip=%u tick=%u paused=%u loop=%u\n", clip,
                   ki_fmv_tick(transport), transport->paused, transport->loop);
        } else if (!transport->paused) {
            if (transport->next_tick >= duration) {
                if (extras_has_clip_audio(clip)) {
                    extras_stop_sound(f, clip);
                }
                transport->next_tick = 0;
                debugf("EXTRAS_LOOP clip=%u\n", clip);
            }
            extras_play_tick(f, clip, transport->next_tick++);
        }
    } else if (menu->page == FMV_SOUND_TEST && (back || confirm)) {
        if (back) {
            cue(f->session.ticks, 0, 0, 0, 0);
            cue(f->session.ticks, 0x88022e6c, 9, 0, 0);
            menu->sound_playing = false;
            ki_fmv_menu_move(menu, FMV_BACK);
        } else if (f->ui_audio_allowed) {
            menu->sound_playing = !menu->sound_playing;
            const unsigned command =
                menu->sound_playing ? ki_sound_test_tracks[menu->row].command : 0;
            cue(f->session.ticks, 0, command, 0, 0);
            debugf("SOUND_TEST track=%u command=%u\n", menu->row, command);
        }
    } else if (back && menu->page == FMV_EXTRAS) {
        f->extras_open = false;
        f->session.idle_ticks = 0;
        if (!f->title_storm_loaded) {
            load_home_title(f);
        }
        debugf("EXTRAS_CLOSE\n");
    } else if (confirm && menu->page >= FMV_FIGHTER) {
        const unsigned clip = ki_fmv_menu_clip(menu);
        if (!ki_fmv_fighter_unlocked(menu, extras_clears(f))) {
            debugf("EXTRAS_LOCKED character=%u\n", menu->character);
        } else if (ki_fmv_has_clip(clip, menu, f->extras_eyedol_ending) &&
                   (f->extras_available & (1u << clip))) {
            if (extras_has_clip_audio(clip) && f->ui_audio_allowed) {
                /* Reset the decoder before the movie frees the fighter
                 * buffers so audio cannot take their heap space. */
                ki_n64_audio_switch_movie();
            }
            extras_begin_clip(f);
        }
    } else {
        const unsigned prior_row = menu->row;
        if (back) {
            ki_fmv_menu_move(menu, FMV_BACK);
        } else if (confirm) {
            ki_fmv_menu_move(menu, FMV_SELECT);
            if (menu->page == FMV_SOUND_TEST) {
                cue(f->session.ticks, 0, 0, 0, 0);
                if (!f->title_storm_loaded) {
                    assertf(f->media_scratch &&
                                f->media_scratch_bytes >= 320 * 240 * sizeof(uint16_t),
                            "Missing Sound Test backdrop scratch");
                    ki_selection_art_background(&f->selection.art, f->media_scratch);
                    sound_test_smoke_prepare(f->media_scratch);
                }
            }
        } else if (buttons & EXTRA_UP) {
            ki_fmv_menu_move(menu, FMV_UP);
        } else if (buttons & EXTRA_DOWN) {
            ki_fmv_menu_move(menu, FMV_DOWN);
        } else if (buttons & EXTRA_LEFT) {
            ki_fmv_menu_move(menu, FMV_LEFT);
        } else if (buttons & EXTRA_RIGHT) {
            ki_fmv_menu_move(menu, FMV_RIGHT);
        }
        if (menu->page == FMV_SOUND_TEST && menu->row != prior_row && menu->sound_playing) {
            menu->sound_playing = false;
            cue(f->session.ticks, 0, 0, 0, 0);
        }
    }
    ++f->session.ticks;
}

enum {
    TITLE_ROW_COUNT = KI_N64_TITLE_HIGH_SCORES + 1,
    TITLE_ROW_UNIT = 256,
    TITLE_SCROLL_TICKS = 8
};

/* Offset from the selected row, in Q8 rows. Ease out as it reaches the center. */
static int title_menu_offset(const KiN64Frontend *f) {
    const unsigned elapsed = f->session.ticks - f->title_scroll_start;
    if (elapsed >= TITLE_SCROLL_TICKS) {
        return 0;
    }
    const int remaining = TITLE_SCROLL_TICKS - (int)elapsed;
    return f->title_scroll_from * remaining * remaining / (TITLE_SCROLL_TICKS * TITLE_SCROLL_TICKS);
}

static bool title_menu_step(KiN64Frontend *f, unsigned held, unsigned buttons, bool confirm,
                            bool back) {
    if (!f->session.home_attract || f->session.phase != KI_SESSION_TITLE) {
        return false;
    }
    if (f->extras_open) {
        extras_step(f, held, buttons, confirm, back);
        return true;
    }
    if (f->title_scores_open) {
        if (back || (buttons & EXTRA_B)) {
            f->title_scores_open = false;
            f->session.idle_ticks = 0;
            if (f->title_storm_loaded) {
                f->selection_backdrop_cached = false;
            }
            f->records_art_loaded = false;
            ki_records_attract_bind(NULL);
            selection_flash_release(f);
            debugf("HIGH_SCORES_CLOSE\n");
        } else if (buttons & (EXTRA_LEFT | EXTRA_RIGHT)) {
            unsigned delta = buttons & EXTRA_LEFT ? KI_RECORD_TABLE_PAGES - 1 : 1;
            f->title_scores_page = (f->title_scores_page + delta) % KI_RECORD_TABLE_PAGES;
            debugf("HIGH_SCORES_PAGE page=%u\n", f->title_scores_page);
        }
        ++f->session.ticks;
        return true;
    }
    if (back) {
        return false;
    }
    if (confirm || (buttons & EXTRA_A)) {
        if (f->title_row == KI_N64_TITLE_ARCADE) {
            return false;
        }
        if (f->title_row == KI_N64_TITLE_HIGH_SCORES) {
            f->title_scores_open = true;
            f->title_scores_page = 0;
            debugf("HIGH_SCORES_PAGE page=0\n");
        } else if (f->title_row == KI_N64_TITLE_EXTRAS) {
            extras_open(f);
            debugf("EXTRAS_OPEN available=%u\n", f->extras_available);
        }
        return true;
    }
    if (buttons & (EXTRA_UP | EXTRA_DOWN)) {
        const int direction = buttons & EXTRA_UP ? -1 : 1;
        const int row = f->title_row + direction;
        if (row >= 0 && row < TITLE_ROW_COUNT) {
            /* Retarget from the current position so quick presses stay continuous. */
            f->title_scroll_from = title_menu_offset(f) - direction * TITLE_ROW_UNIT;
            f->title_scroll_start = f->session.ticks;
            f->title_row = row;
        }
    }
    return false;
}

static void draw_arcade_menu_row(KiSelection *selection, uint16_t *pixels, const char *text, int y,
                                 unsigned font, bool selected, bool rgba) {
    if (selected) {
        surface_t fb = ki_n64_menu_pixels(pixels);
        ki_n64_menu_arrow(&fb, 76, y, ki_n64_menu_arrow_ink(rgba));
    }
    ki_n64_arcade_menu_text(selection, pixels, text, 160, y, font, true, rgba);
}

static void draw_home_title_overlay(KiN64Frontend *f, uint16_t *pixels, bool rgba,
                                    const TitleStormFlash *flash) {
    static const char *const rows[TITLE_ROW_COUNT] = {
        [KI_N64_TITLE_ARCADE] = "ARCADE",           [KI_N64_TITLE_PRACTICE] = "PRACTICE",
        [KI_N64_TITLE_OPTIONS] = "OPTIONS",         [KI_N64_TITLE_EXTRAS] = "EXTRAS",
        [KI_N64_TITLE_HIGH_SCORES] = "HIGH SCORES",
    };

    enum {
        CENTER_Y = 207,
        ROW_SPACING = 14,
        FADE_RANGE = 3 * TITLE_ROW_UNIT / 4,
        FONT_HEIGHT = 25,
        FONT_SCALE_ONE = 256,
        NEIGHBOR_SCALE = 102,
        FOCUS_SCALE = 154
    };

    ki_n64_home_title_logo(pixels, rgba, flash);
    const int position = f->title_row * TITLE_ROW_UNIT + title_menu_offset(f);
    for (int i = 0; i < TITLE_ROW_COUNT; ++i) {
        const int distance = i * TITLE_ROW_UNIT - position;
        const int away = abs(distance);
        if (away >= TITLE_ROW_UNIT + FADE_RANGE) {
            continue;
        }
        const int focus = away < TITLE_ROW_UNIT ? TITLE_ROW_UNIT - away : 0;
        const int zoom = NEIGHBOR_SCALE + (FOCUS_SCALE - NEIGHBOR_SCALE) * focus / TITLE_ROW_UNIT;
        const unsigned fade = away <= TITLE_ROW_UNIT ? away * 2 / TITLE_ROW_UNIT
                                                     : 2 + (away - TITLE_ROW_UNIT) * 6 / FADE_RANGE;
        const int y = CENTER_Y + distance * ROW_SPACING / TITLE_ROW_UNIT -
                      FONT_HEIGHT * zoom / (2 * FONT_SCALE_ONE);
        ki_selection_text_scaled(&f->selection, pixels, rows[i], 160, y, 0, zoom, fade, rgba);
    }
    if (f->title_version) {
        surface_t fb = ki_n64_menu_pixels(pixels);
        const int x = 304 - (int)strlen(f->title_version) * KI_N64_MENU_GLYPH_WIDTH;
        ki_n64_menu_text(&fb, f->title_version, x + 1, 217, rgba ? 1 : 0);
        ki_n64_menu_text(&fb, f->title_version, x, 216, rgba ? 0xffff : 0x7fff);
    }
}

static void extras_draw_hint(KiSelection *selection, uint16_t *pixels, KiFmvMenuHint hint,
                             bool rgba) {
    static const char *const labels[] = {
        [FMV_HINT_SELECT] = "Select",
        [FMV_HINT_PLAY] = "Play",
        [FMV_HINT_STOP] = "Stop",
        [FMV_HINT_NO_CLIP] = "No clip",
        [FMV_HINT_NEEDS_PACK] = "Needs FMV pack",
    };

    enum { TEXT_Y = 201, BUTTON_Y = TEXT_Y - 2, LABEL_OFFSET = 17 };

    if (hint <= FMV_HINT_STOP) {
        ki_n64_menu_button(pixels, 89, BUTTON_Y, 'A', rgba);
        ki_n64_arcade_menu_text(selection, pixels, labels[hint], 89 + LABEL_OFFSET, TEXT_Y, 2,
                                false, rgba);
    } else if (hint != FMV_HINT_LOCKED) {
        ki_n64_arcade_menu_text(selection, pixels, labels[hint], 104, TEXT_Y, 2, true, rgba);
    }
    const unsigned back_x = hint == FMV_HINT_LOCKED ? 132 : 180;
    ki_n64_menu_button(pixels, back_x, BUTTON_Y, 'B', rgba);
    ki_n64_arcade_menu_text(selection, pixels, "Back", back_x + LABEL_OFFSET, TEXT_Y, 2, false,
                            rgba);
}

static void draw_sound_test_meter(uint16_t *pixels, unsigned tick, unsigned track) {
    enum { BARS = 16, LEFT = 82, BOTTOM = 183, BAR_STRIDE = 10, BAR_WIDTH = 6 };

    /* Use staggered triangle waves to animate the meter from the menu clock. */
    for (unsigned bar = 0; bar < BARS; ++bar) {
        const unsigned phase = (tick / 3 * (2 + (bar & 3)) + bar * 7 + track * 11) & 31;
        const unsigned wave = phase < 16 ? phase : 31 - phase;
        const unsigned segments = 2 + (wave * 5 >> 3);
        const unsigned x = LEFT + bar * BAR_STRIDE;
        for (unsigned segment = 0; segment < segments; ++segment) {
            /* Echo the backdrop's violet clouds, blue shadows and cyan highlights. */
            const uint16_t color = ki_fx_bgr_to_rgba(segment < 6   ? 0x6576
                                                     : segment < 9 ? 0x76af
                                                                   : 0x7fb4);
            const unsigned y = BOTTOM - 4 * segment;
            for (unsigned row = 0; row < 3; ++row) {
                uint16_t *line = pixels + (y + row) * 320 + x;
                for (unsigned col = 0; col < BAR_WIDTH; ++col) {
                    line[col] = color;
                }
            }
        }
    }
}

bool ki_n64_frontend_draw_storm(KiN64Frontend *f, surface_t *fb) {
    if (!f->title_storm_loaded || f->session.phase != KI_SESSION_TITLE || f->extras_playing) {
        return false;
    }

    enum { BYTES = 320 * 240 * 2 };

    uint16_t *pixels = CachedAddr(fb->buffer);
    data_cache_hit_writeback_invalidate(pixels, BYTES);
    rdpq_attach(fb, NULL);
    title_storm_render(title_storm(f), f->records_scratch, f->session.ticks - f->title_storm_start);
    ki_n64_audio_pump();
    rdpq_detach_wait();
    data_cache_hit_invalidate(pixels, BYTES);
    return true;
}

static void draw_sound_test_clouds(KiN64Frontend *f, surface_t *fb, uint16_t *pixels) {
    enum { BYTES = 320 * 240 * 2 };

    data_cache_hit_writeback_invalidate(pixels, BYTES);
    rdpq_attach(fb, NULL);
    sound_test_smoke_draw(f->media_scratch, f->session.ticks);
    ki_n64_audio_pump();
    rdpq_detach_wait();
    data_cache_hit_invalidate(pixels, BYTES);
    const KiFmvMenuHint hint =
        ki_fmv_draw_sound_test(&f->extras_menu, &f->selection, pixels, true, draw_arcade_menu_row);
    draw_sound_test_meter(pixels, f->session.ticks, f->extras_menu.row);
    extras_draw_hint(&f->selection, pixels, hint, true);
    data_cache_hit_writeback(pixels, BYTES);
}

static void extras_draw(KiN64Frontend *f, uint16_t *pixels) {
    KiSelection *v = &f->selection;
    const unsigned ch = f->extras_menu.character;
    if (!f->extras_playing) {
        const KiFmvMenuHint hint =
            ki_fmv_draw_menu_body(&f->extras_menu, f->extras_available, f->extras_eyedol_ending,
                                  extras_clears(f), v, pixels, false, draw_arcade_menu_row);
        extras_draw_hint(v, pixels, hint, false);
        return;
    }
    const unsigned tick = ki_fmv_tick(&f->extras_transport);
    const unsigned clip = ki_fmv_menu_clip(&f->extras_menu);
    switch (clip) {
    case EXTRA_STORY:
    case EXTRA_OPENING: {
        const bool story = ki_fmv_menu_clip(&f->extras_menu) == EXTRA_STORY;
        const unsigned absolute = story ? ki_fmv_story_tick(ch, tick) : tick;
        unsigned local = absolute;
        unsigned scene = ki_attract_arcade_scene_at(story, &local);
        if (scene == KI_ATTRACT_ARCADE_BLANK) {
            memset(pixels, 0, 320 * 240 * sizeof *pixels);
        } else {
            ki_n64_media_frames_draw(f->media, scene, ki_attract_scene_frame(scene, local) - 1,
                                     pixels);
        }
        ki_attract_home_overlay(v, pixels, story, absolute);
        break;
    }
    case EXTRA_ENDING:
    case EXTRA_BOSS_1:
    case EXTRA_BOSS_2: {
        unsigned local = 0;
        const KiEndingSceneInfo *scene = extras_ending_scene(f, tick, &local);
        assertf(scene, "Extras ending exceeded its timeline");
        ki_n64_media_frames_draw(f->media, ki_ending_clip_index(scene->id), local / scene->cadence,
                                 pixels);
        if (!ki_endings_view_overlay(f->endings, v, scene->id, local, pixels)) {
            ki_n64_fatal("Extras ending overlay failed");
        }
        break;
    }
    case EXTRA_CREDITS:
        if (!ki_credits_view_draw(f->endings, v, tick, pixels)) {
            ki_n64_fatal("Extras credits composition failed");
        }
        break;
    default:
        ki_n64_fatal("Unavailable Extras movie");
    }
}

bool ki_n64_frontend_extras_portrait(const KiN64Frontend *f, unsigned *character, unsigned *tick) {
    if (!f->extras_open || !f->extras_playing ||
        ki_fmv_menu_clip(&f->extras_menu) != EXTRA_VERSUS) {
        return false;
    }
    *character = f->extras_menu.character;
    *tick = ki_fmv_tick(&f->extras_transport);
    return true;
}

bool ki_n64_frontend_extras_victory(const KiN64Frontend *f, unsigned *character, unsigned *frame) {
    if (!f->extras_open || !f->extras_playing ||
        ki_fmv_menu_clip(&f->extras_menu) != EXTRA_VICTORY) {
        return false;
    }
    *character = f->extras_menu.character;
    *frame = ki_fmv_tick(&f->extras_transport) / KI_MOVIE_VICTORY_FRAME_TICKS;
    return true;
}

bool ki_n64_frontend_credits_tick(const KiN64Frontend *f, unsigned *tick) {
    if (!f->active) {
        return false;
    }
    if (f->session.phase == KI_SESSION_CREDITS) {
        *tick = f->session.phase_ticks;
        return true;
    }
    if (f->extras_open && f->extras_playing && ki_fmv_menu_clip(&f->extras_menu) == EXTRA_CREDITS) {
        *tick = ki_fmv_tick(&f->extras_transport);
        return true;
    }
    return false;
}

bool ki_n64_frontend_extras_attract(const KiN64Frontend *f, unsigned *cycle, unsigned *tick) {
    if (f->extras_open && f->extras_playing &&
        (ki_fmv_menu_clip(&f->extras_menu) == EXTRA_STORY ||
         ki_fmv_menu_clip(&f->extras_menu) == EXTRA_OPENING)) {
        *cycle = ki_fmv_menu_clip(&f->extras_menu) == EXTRA_STORY;
        *tick = ki_fmv_tick(&f->extras_transport);
        if (*cycle) {
            *tick = ki_fmv_story_tick(f->extras_menu.character, *tick);
        }
        return true;
    }
    return false;
}

const KiEndingSceneInfo *ki_n64_frontend_ending_scene(const KiN64Frontend *f, unsigned *local) {
    if (!f->active || !f->media) {
        return NULL;
    }
    if (f->extras_open && f->extras_playing) {
        return extras_ending_scene(f, ki_fmv_tick(&f->extras_transport), local);
    }
    if (f->session.phase == KI_SESSION_BOSS_MOVIE) {
        return ki_boss_at(f->session.boss_movie_kind, f->session.phase_ticks, local);
    }
    if (f->session.phase == KI_SESSION_ENDING_MOVIE) {
        return ki_ending_at(f->session.characters[0], f->session.phase_ticks, local);
    }
    return NULL;
}

static unsigned draw_cart_ending(KiN64Frontend *f, const KiEndingSceneInfo *scene, unsigned local,
                                 uint16_t *pixels) {
    const unsigned rate = ki_n64_cart64_movie_rate(f->media, ki_ending_clip_index(scene->id));
    unsigned frame = local / (scene->cadence / rate);
    if (frame >= scene->frames * rate) {
        frame = scene->frames * rate - 1;
    }
    ki_n64_media_frames_display(f->media, ki_ending_clip_index(scene->id), frame, pixels);
    if (!ki_endings_view_overlay_rgba(f->endings, &f->selection, scene->id, local, pixels)) {
        ki_n64_fatal("Ending text composition failed");
    }
    data_cache_hit_writeback(pixels, 320 * 240 * sizeof *pixels);
    return frame;
}

static void draw_cart_credits(KiN64Frontend *f, unsigned tick, uint16_t *pixels) {
    enum { WIDTH = 320, HEIGHT = 240, SOURCE_BYTES = WIDTH * (HEIGHT + 1) * 2 };

    uint16_t *base = f->media_scratch;
    assertf(base && f->media_scratch_bytes >= SOURCE_BYTES, "Missing credits canvas");
    const unsigned key = (tick & ~1u) + 1;
    if (f->credits_base_tick != key) {
        sys_hw_memset16(base, 1, SOURCE_BYTES);
        if (!ki_credits_view_raster_rgba(f->endings, &f->selection, key - 1, base)) {
            ki_n64_fatal("Original credits composition failed");
        }
        f->credits_base_tick = key;
    }
    if (!(tick & 1)) {
        surface_t input = surface_make_linear(base, FMT_RGBA16, WIDTH, HEIGHT);
        surface_t output = surface_make_linear(pixels, FMT_RGBA16, WIDTH, HEIGHT);
        data_cache_writeback_invalidate_all();
        rdpq_attach(&output, NULL);
        rdpq_set_mode_copy(false);
        rdpq_tex_blit(&input, 0, 0, NULL);
        rdpq_detach_wait();
    } else {
        stage_decode_rsp_credits_half(base, pixels);
    }
}

bool ki_n64_frontend_title_arcade_press(const KiN64Frontend *f, unsigned pressed) {
    return f->active && f->session.home_attract && f->session.phase == KI_SESSION_TITLE &&
           !ki_n64_frontend_title_submenu(f) && (pressed & EXTRA_A);
}

bool ki_n64_frontend_title_submenu(const KiN64Frontend *f) {
    return f->active && f->session.home_attract && f->session.phase == KI_SESSION_TITLE &&
           f->title_row != KI_N64_TITLE_ARCADE;
}

void ki_n64_frontend_capture_palettes(KiN64Frontend *f) {
    assertf(f->ui, "Selection palettes require live UI");
    memcpy(f->source_palettes, f->selection.palettes, sizeof f->source_palettes);
    for (unsigned p = 0; p < 2; ++p) {
        ki_selection_palette(&f->selection, f->session.characters[p], f->session.palettes[p],
                             f->colors[p], f->gradients[p]);
        f->palette_ids[p] = ki_selection_palette_id(&f->selection, f->session.characters[p],
                                                    f->session.palettes[p]);
    }
}

void ki_n64_frontend_apply_palettes(KiN64Frontend *f, KiGame *g) {
    ki_fighters_source_palettes(f->source_palettes, 67);
    for (unsigned p = 0; p < 2; ++p) {
        unsigned side = g->combat.cpu_mask == 1 ? p ^ 1 : p;
        ki_fighters_palette(side, f->colors[p], f->gradients[p]);
        g->combat.commands[side].body_palette = f->palette_ids[p];
    }
}

void ki_n64_frontend_clear_palettes(void) {
    for (unsigned p = 0; p < 2; ++p) {
        ki_fighters_palette(p, NULL, NULL);
    }
}

static void frontend_begin(KiN64Frontend *f, const unsigned characters[2], unsigned mode,
                           KiSessionPhase phase, bool practice) {
    ki_n64_ultra64_stop();
    release_ui(f);
    release_media(f);
    release_endings(f);
    f->extras_open = f->extras_playing = false;
    f->title_scores_open = false;
    f->title_break_ticks = 0;
    f->title_version = NULL;
    f->title_row = KI_N64_TITLE_ARCADE;
    f->title_scroll_from = 0;
    f->practice_selecting = practice;
    f->ui_audio_allowed = true;
    ki_n64_records_frontend_release(f);
    if (!f->records_initialized) {
        ki_n64_records_load(&f->records_store, &f->records);
        f->records_initialized = true;
        debugf("RECORDS_LOAD state=%u sequence=%lu\n", f->records_store.state,
               (unsigned long)f->records_store.sequence);
    }
    f->ending_event_valid = f->ending_exit_pending = false;
    ki_session_init(&f->session, characters[0], characters[1]);
    f->session.eyedol_victory_available = has_eyedol_victory();
    f->session.mode = mode;
    if (mode == KI_SESSION_VERSUS) {
        f->session.rng = (uint32_t)get_ticks() | 1u;
    }
    f->session.phase = phase;
    f->active = true;
    f->selection_lightning = (KiSelectionBackdrop){.rng = 0x4b494d56};
    f->session.records = &f->records;
    if (practice) {
        f->session.home_attract = true;
        f->session.attract_media_available = true;
    }
    load_ui(f);
}

void ki_n64_frontend_start(KiN64Frontend *f, const unsigned characters[2]) {
    frontend_begin(f, characters, KI_SESSION_VERSUS, KI_SESSION_SELECT, false);
#ifdef KI_N64_ALT_MUSIC
    ki_n64_audio_select_music(true);
#endif
    cue(0, 0x88022e6c, 9, 0, 0);
}

void ki_n64_frontend_start_practice(KiN64Frontend *f, const unsigned characters[2]) {
    frontend_begin(f, characters, KI_SESSION_VERSUS, KI_SESSION_SELECT, true);
#ifdef KI_N64_ALT_MUSIC
    ki_n64_audio_select_music(true);
#endif
    cue(0, 0x88022e6c, 9, 0, 0);
}

void ki_n64_frontend_boot(KiN64Frontend *f, const unsigned characters[2]) {
    frontend_begin(f, characters, KI_SESSION_ARCADE, KI_SESSION_SELECT, false);
    f->session.home_attract = true;
    f->session.attract_media_available = true;
    ki_session_start_attract(&f->session);
    cue(0, 0, 0, 0, 0);
    ki_n64_frontend_sync(f);
    attract_audio(f);
}

void ki_n64_frontend_title(KiN64Frontend *f, const unsigned characters[2]) {
    frontend_begin(f, characters, KI_SESSION_ARCADE, KI_SESSION_TITLE, false);
    f->session.home_attract = true;
    f->session.attract_media_available = true;
    load_home_title(f);
    title_music(0);
}

void ki_n64_frontend_debug_eyedol(KiN64Frontend *f, unsigned human, unsigned palette) {
    if (!f->active || f->session.mode != KI_SESSION_ARCADE) {
        const unsigned characters[2] = {human, KI_CHARACTER_EYEDOL};
        frontend_begin(f, characters, KI_SESSION_ARCADE, KI_SESSION_MATCH_LOAD, false);
        f->session.home_attract = true;
        f->session.attract_media_available = true;
        f->session.palettes[0] = palette;
    } else {
        load_ui(f);
    }
    bool jumped = ki_session_debug_jump_ladder(&f->session, KI_SESSION_LADDER_BOUTS - 1);
    assertf(jumped, "Debug Eyedol ladder entry failed");
}

void ki_n64_frontend_records_poll(KiN64Frontend *f) {
    if (!f->records_initialized) {
        return;
    }
    KiN64RecordsSaveState old = f->records_store.state;
    ki_n64_records_poll(&f->records_store, &f->records);
    if (f->records.dirty && (f->records_store.state == KI_N64_RECORDS_READY ||
                             f->records_store.state == KI_N64_RECORDS_EMPTY)) {
        ki_n64_records_save(&f->records_store, &f->records);
    }
    if (old != f->records_store.state) {
        debugf("RECORDS_SAVE state=%u dirty=%u sequence=%lu\n", f->records_store.state,
               f->records.dirty, (unsigned long)f->records_store.sequence);
    }
}

void ki_n64_frontend_stop(KiN64Frontend *f) {
    ki_n64_ultra64_stop();
    ki_n64_records_frontend_release(f);
    release_ui(f);
    release_media(f);
    release_endings(f);
    f->active = false;
    f->practice_selecting = false;
    f->extras_open = f->extras_playing = false;
    f->ending_event_valid = f->ending_exit_pending = false;
    /* Ending the frontend resets selected colors, not the original palette
     * bank: shortcut fights borrow this stable owner for morphs/projectiles. */
    ki_n64_frontend_clear_palettes();
}

bool ki_n64_frontend_ui(const KiN64Frontend *f) {
    if (!f->active) {
        return false;
    }
    if (ki_n64_frontend_loss_screen(&f->session, f->session.phase)) {
        return true;
    }
    switch (f->session.phase) {
    case KI_SESSION_READY:
    case KI_SESSION_FIGHT:
    case KI_SESSION_RESULT:
    case KI_SESSION_CONTINUE:
    case KI_SESSION_GAME_OVER:
    case KI_SESSION_ATTRACT_DEMO:
        return false;
    default:
        return true;
    }
}

void ki_n64_frontend_sync(KiN64Frontend *f) {
    /* A challenger can interrupt the ladder. Reload the full selection
     * bank before selection can draw any of its borrowed flash frames. */
    if (f->selection_flash_borrowed && f->session.phase == KI_SESSION_SELECT) {
        release_ui(f);
    }
    if (f->session.phase != KI_SESSION_SELECT && f->session.phase != KI_SESSION_CONFIRM &&
        (f->session.phase != KI_SESSION_TITLE || f->extras_open)) {
        selection_flash_release(f);
    }
    if (f->title_scores_open) {
        /* Reuse the selection flash workspace so the title art stays resident. */
        if (!f->selection_flash_frames[0]) {
            ki_n64_fighter_selection_acquire(f->selection_flash_frames);
        }
        ki_n64_records_frontend_load_art(f, f->selection_flash_frames[0],
                                         f->selection_flash_frames[1]);
        return;
    }
    if (f->extras_open) {
        return;
    }
    bool keep_selection_backdrop = f->session.phase == KI_SESSION_SELECT ||
                                   f->session.phase == KI_SESSION_CONFIRM ||
                                   f->session.phase == KI_SESSION_LADDER;
    keep_selection_backdrop |= f->session.phase == KI_SESSION_TITLE && f->session.home_attract;
    if (!keep_selection_backdrop) {
        f->selection_backdrop_cached = false;
        ki_n64_selection_background_release();
    }
    if (!f->active || !ending_phase(f->session.phase)) {
        release_endings(f);
    }
    if (!ki_n64_frontend_ui(f)) {
        release_ui(f);
        release_media(f);
        goto events;
    }
    if (ending_phase(f->session.phase)) {
        if (f->media_kind != ENDING_CACHE_KIND) {
            release_media(f);
        }
        load_ui(f);
        load_endings(f);
        goto events;
    }
    if (f->session.phase == KI_SESSION_VICTORY_MOVIE) {
        if (f->ui) {
            release_ui(f);
        }
        load_victory(f, f->session.characters[f->session.winner]);
        goto events;
    }
    if (f->session.phase == KI_SESSION_ATTRACT_MOVIE) {
        load_ui(f);
        load_attract(f);
        goto events;
    }
    bool versus =
        f->session.phase == KI_SESSION_VERSUS_MOVIE || f->session.phase == KI_SESSION_MATCH_LOAD;
    versus |= f->session.phase == KI_SESSION_LADDER && f->session.ladder_scroll == 0 &&
              f->session.ladder_hold <= 26;
    if (f->media_kind == 2) {
        if (f->session.phase == KI_SESSION_LADDER || f->session.phase == KI_SESSION_INITIALS ||
            f->session.phase == KI_SESSION_VERSUS_CONTINUE) {
            load_ui(f);
        } else {
            selection_preload_clear(f);
        }
    }
    if (!versus) {
        release_media(f);
    }
    load_ui(f);
    if (versus) {
        load_versus(f);
    }
events:
    ending_events(f);
}

/* Entering arcade selection samples the player's timing for the ladder seed;
 * confirming logs the ladder. */
static void frontend_arcade_entry(KiN64Frontend *f, KiSessionPhase old) {
    if (old != KI_SESSION_SELECT && f->session.phase == KI_SESSION_SELECT &&
        f->session.mode == KI_SESSION_ARCADE && !f->session.continuing) {
        /* Sample the player's entry timing before the shared ladder shuffle. */
        uint64_t ticks = get_ticks();
        uint32_t seed = (uint32_t)(ticks ^ (ticks >> 32));
        if (seed) {
            f->session.rng = seed;
        }
    }
    if (old == KI_SESSION_SELECT && f->session.phase == KI_SESSION_CONFIRM &&
        f->session.mode == KI_SESSION_ARCADE && !f->session.continuing) {
        const unsigned *opponents = f->session.opponents;
        debugf("ARCADE_LADDER opponents=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n", opponents[0],
               opponents[1], opponents[2], opponents[3], opponents[4], opponents[5], opponents[6],
               opponents[7], opponents[8], opponents[9], opponents[10]);
    }
}

/* The home title's break into selection, which a navigating press cuts short. */
static void frontend_title_break(KiN64Frontend *f, KiSessionPhase old, const unsigned pressed[2]) {
    if (old == KI_SESSION_TITLE && f->session.phase == KI_SESSION_SELECT &&
        f->session.home_attract) {
        if (!f->title_break.ready) {
            const uint16_t *title = f->title_presented;
            if (!title) {
                uint16_t *still = f->media_scratch;
                draw_home_title_overlay(f, still, f->title_storm_loaded, NULL);
                if (!f->title_storm_loaded) {
                    stage_decode_rsp_to_rgba(still, still);
                }
                title = still;
            }
            ki_n64_title_break_prepare(&f->title_break, title, f->records_scratch);
        }
        f->title_presented = NULL;
        f->title_break_ticks = KI_N64_TITLE_BREAK_TICKS;
        f->title_break_pose = UINT32_MAX;
        /* 2352c: the arcade's Start sound plays with 22c68's shatter. */
        cue(f->session.ticks, 0x8802352c, 1417, 0, 0);
        cue(f->session.ticks, 0x88022c68, 3135, 0, 0);
    } else if (f->title_break_ticks) {
        /* Show the live selection immediately if the player starts navigating. */
        if (f->session.phase != KI_SESSION_SELECT || f->session.mode != KI_SESSION_ARCADE ||
            ((pressed[0] | pressed[1]) & 15u)) {
            f->title_break_ticks = 0;
        } else {
            --f->title_break_ticks;
        }
    }
}

/* Selection's backdrop, portraits and the name cues of confirmed fighters. */
static void frontend_selection_step(KiN64Frontend *f, KiSessionPhase old, const unsigned prior[2],
                                    int prior_scroll) {
    if (f->session.phase == KI_SESSION_SELECT || f->session.phase == KI_SESSION_CONFIRM) {
        ki_selection_backdrop_step(&f->selection_lightning);
    }
    if (f->ui && (f->session.phase == KI_SESSION_SELECT || f->session.phase == KI_SESSION_CONFIRM ||
                  f->session.phase == KI_SESSION_LADDER)) {
        ki_selection_feedback(&f->selection, f->session.palettes, f->session.confirmed);
        if (f->session.phase == KI_SESSION_LADDER) {
            ki_selection_ladder_step(&f->selection, f->session.characters);
        } else {
            ki_selection_step(&f->selection, &f->session);
        }
    }
    if (old == KI_SESSION_SELECT) {
        for (unsigned p = 0; p < (f->session.mode == KI_SESSION_ARCADE ? 1u : 2u); ++p) {
            if (!prior[p] && f->session.confirmed[p]) {
                unsigned side = ki_session_fight_side(&f->session, p);
                cue(f->session.ticks, 0x880247f4,
                    ki_selection_name_cue(f->session.characters[p], side), f->session.characters[p],
                    side);
            }
        }
    }
    if (f->session.mode == KI_SESSION_ARCADE && f->session.phase == KI_SESSION_LADDER &&
        prior_scroll > 0 && f->session.ladder_scroll == 0) {
        unsigned side = ki_session_fight_side(&f->session, 1);
        unsigned command = ki_selection_name_cue(f->session.characters[1], side);
        cue(f->session.ticks, 0x880242f8, command, f->session.characters[1], side);
        if (f->ui_audio_allowed) {
            unsigned ticks = ki_n64_audio_name_ticks(command, side);
            if (ticks > f->session.ladder_hold) {
                f->session.ladder_hold = ticks;
            }
            debugf("LADDER_NAME tick=%u command=%u ticks=%u\n", f->session.ticks, command, ticks);
        }
    }
}

/* The music or sound cue that a phase change starts. */
static void frontend_phase_cue(KiN64Frontend *f, const KiGame *g, KiSessionPhase old) {
    unsigned source = 0, command = 0;
    const bool arcade_continue = f->session.phase == KI_SESSION_CONTINUE && f->session.home_attract;
    const bool attract_wake = old == KI_SESSION_ATTRACT_MOVIE || old == KI_SESSION_ATTRACT_DEMO ||
                              old == KI_SESSION_ATTRACT_RECORDS;
    if (f->session.phase == KI_SESSION_TITLE && f->session.home_attract && attract_wake) {
        /* Start the music alongside "Welcome" when Start wakes the title. */
        cue(f->session.ticks, 0x8802af74, 0, 0, 0);
        cue(f->session.ticks, 0x8802afa0, 1360, 0, 0);
        debugf("TITLE_WELCOME tick=%u command=1360\n", f->session.ticks);
        title_music(f->session.ticks);
    } else if (f->session.phase == KI_SESSION_TITLE && !f->ending_exit_pending &&
               (f->session.home_attract || old >= KI_SESSION_ATTRACT_MOVIE)) {
        title_music(f->session.ticks);
    } else if (f->session.phase == KI_SESSION_SELECT ||
               (f->session.phase == KI_SESSION_LADDER && old != KI_SESSION_CONFIRM)) {
        source = 0x88022e6c;
        command = 9;
    } else if (f->session.phase == KI_SESSION_VERSUS_MOVIE) {
        f->versus_requested = get_ticks();
        f->versus_cue_pending = true;
        f->versus_frames = 0;
        f->versus_last_frame = UINT32_MAX;
        f->versus_max_interval_us = 0;
        f->versus_presented = 0;
    } else if (f->session.phase == KI_SESSION_MATCH_LOAD) {
        /* Keep the VS decoder and device running, as on the native port.
         * The cue can overlap arena music after the shared load interval. */
        source = 0x8802b984;
        command = 1416;
    } else if (f->session.phase == KI_SESSION_VICTORY_MOVIE) {
        source = 0x88023c68;
        unsigned display = g->combat.finishing.display;
        command = 5416 + 2 * (display >= 3 ? 2 : display);
    } else if (arcade_continue && old != KI_SESSION_INITIALS) {
        source = 0x880276e4;
        command = 14;
    } else if (f->session.phase == KI_SESSION_VERSUS_CONTINUE ||
               (f->session.phase == KI_SESSION_INITIALS &&
                !(f->session.mode == KI_SESSION_ARCADE && f->session.winner == 0 &&
                  f->session.bout == KI_SESSION_LADDER_BOUTS))) {
        /* The post-bout loop carries from initials into Continue. */
        source = 0x88027d10;
        command = 14;
    }
    if (source) {
        cue(f->session.ticks, source, command, 0, 0);
    }
    if (arcade_continue) {
        cue(f->session.ticks, 0x88028614, 1394, 0, 0);
    }
}

/* Leaving and entering phases: audio, records, media and cues. */
static void frontend_phase_changed(KiN64Frontend *f, const KiGame *g, KiSessionPhase old) {
    if (old == KI_SESSION_FIGHT) {
        ki_n64_boxing_gym_audio_leave();
    }
    if (!f->session.records &&
        (f->session.phase == KI_SESSION_TITLE || f->session.phase == KI_SESSION_SELECT)) {
        f->session.records = &f->records;
    }
    if (old == KI_SESSION_ATTRACT_MOVIE) {
        ki_n64_ultra64_stop();
    }
    if (f->session.phase == KI_SESSION_TITLE && f->session.home_attract) {
        f->title_version = NULL;
        f->title_row = KI_N64_TITLE_ARCADE;
        f->title_scroll_from = 0;
        release_media(f);
        load_home_title(f);
    }
    if (old == KI_SESSION_VERSUS_MOVIE && f->versus_started) {
        debugf("UI_AV_END frames=%u elapsed_us=%u max_interval_us=%u pair=0\n", f->versus_frames,
               TIMER_MICROS(get_ticks() - f->versus_started), f->versus_max_interval_us);
        ki_n64_audio_report(0, f->session.ticks);
        f->versus_started = 0;
    }
    debugf("UI_PHASE old=%u phase=%u tick=%u game_tick=%u\n", old, f->session.phase,
           f->session.ticks, (unsigned)g->simulation.tick);
    if (old == KI_SESSION_CONTINUE && f->session.phase == KI_SESSION_GAME_OVER &&
        f->session.home_attract) {
        cue(f->session.ticks, 0, 0, 0, 0);
    }
#ifdef KI_N64_ALT_MUSIC
    // Command 9 is shared by the title and character select. Route the
    // replacement by phase so title music and the Extras viewer stay intact.
    const KiSessionPhase phase = f->session.phase;
    if (phase == KI_SESSION_SELECT || (phase == KI_SESSION_LADDER && old != KI_SESSION_CONFIRM)) {
        ki_n64_audio_select_music(true);
    } else if (phase != KI_SESSION_CONFIRM && phase != KI_SESSION_LADDER &&
               phase != KI_SESSION_VERSUS_MOVIE && phase != KI_SESSION_MATCH_LOAD &&
               phase != KI_SESSION_READY) {
        // Ready starts before the spinning badge. Keep the selection override
        // until ki_n64_audio_stage_music switches tracks on the first arena frame.
        ki_n64_audio_select_music(false);
    }
#endif
    frontend_phase_cue(f, g, old);
    if (f->session.phase == KI_SESSION_ATTRACT_MOVIE) {
        cue(f->session.ticks, 0, 0, 0, 0);
    }
}

bool ki_n64_frontend_step(KiN64Frontend *f, KiGame *g, const unsigned held[2],
                          const unsigned pressed[2], bool confirm, bool back, unsigned output[2]) {
    if (title_menu_step(f, held[0] | held[1], pressed[0] | pressed[1], confirm, back)) {
        output[0] = output[1] = 0;
        return false;
    }
    if (!back && ki_n64_frontend_title_arcade_press(f, pressed[0] | pressed[1])) {
        confirm = true;
    }
    KiSessionPhase old = f->session.phase;
    unsigned prior_phase_ticks = f->session.phase_ticks;

    int prior_scroll = f->session.ladder_scroll;
    unsigned prior[2] = {f->session.confirmed[0], f->session.confirmed[1]};
    unsigned practice_held[2] = {0}, practice_pressed[2] = {0};
    if (f->practice_selecting) {
        /* One controller owns one unlocked slot. Compute the slot before
         * stepping so the first confirmation cannot lock the dummy too. */
        unsigned side = f->session.confirmed[0] ? 1 : 0;
        f->session.start_edges = (f->session.start_edges & 1u) << side;
        practice_held[side] = held[0];
        practice_pressed[side] = pressed[0];
        held = practice_held;
        pressed = practice_pressed;
        confirm = false;
    }
    bool advance = false;
    if (f->practice_selecting && old == KI_SESSION_CONFIRM && !back) {
        /* The runtime starts Practice once the dummy's name has played.
         * Keep animating this confirmation without opening the VS movie. */
        ++f->session.ticks;
        ++f->session.phase_ticks;
        output[0] = output[1] = 0;
    } else {
        advance =
            ki_session_step_arcade_clock(&f->session, g, held, pressed, confirm, back, output);
    }
    frontend_arcade_entry(f, old);
    frontend_title_break(f, old, pressed);
    if (f->practice_selecting && f->session.phase != KI_SESSION_SELECT &&
        f->session.phase != KI_SESSION_CONFIRM) {
        f->practice_selecting = false;
        f->session.mode = KI_SESSION_ARCADE;
    }
    if (old == KI_SESSION_BOSS_MOVIE && f->session.phase == KI_SESSION_ENDING_MOVIE &&
        f->session.characters[0] == KI_CHARACTER_EYEDOL &&
        ending_movie_clips() != KI_ENDING_MOVIE_CLIPS) {
        f->session.phase = KI_SESSION_CREDITS;
    }
    if (f->session.submitted_record_flags) {
        const KiRecord *entry = &f->session.pending_record;
        debugf("RECORDS_SUBMIT flags=%u character=%u hits=%u amount=%lu score=%lu\n",
               f->session.submitted_record_flags, entry->character, entry->hits,
               (unsigned long)entry->amount, (unsigned long)entry->score);
    }
    if (f->session.phase != old && (old == KI_SESSION_ENDING_MOVIE || old == KI_SESSION_CREDITS ||
                                    f->session.phase == KI_SESSION_CREDITS)) {
        f->ending_exit_pending = true;
    }
    frontend_selection_step(f, old, prior, prior_scroll);
    if (old != f->session.phase) {
        frontend_phase_changed(f, g, old);
    } else if (f->ui_audio_allowed && (old == KI_SESSION_VERSUS_CONTINUE ||
                                       (old == KI_SESSION_CONTINUE && f->session.home_attract))) {
        /* The arcade draws the current digit before decrementing and sounding
         * the next one. Compare the ensuing digits even when attacks skip ticks. */
        int digit = ki_cabinet_continue_counter(f->session.phase_ticks + 1);
        if (digit > 0 && digit < ki_cabinet_continue_counter(prior_phase_ticks + 1)) {
            cue(f->session.ticks, 0x88028794, 1322, 0, 0);
            debugf("CONTINUE_BEAT tick=%u phase=%u phase_tick=%u digit=%d command=1322\n",
                   f->session.ticks, old, f->session.phase_ticks, digit);
        }
    }
    if ((f->session.phase == KI_SESSION_READY || f->session.phase == KI_SESSION_ATTRACT_DEMO) &&
        f->session.phase_ticks == 32) {
        cue(f->session.ticks, 0x8800c38c, 1388, 0, 0);
    }
    if (f->session.phase == KI_SESSION_ATTRACT_MOVIE && f->ui_audio_allowed) {
        attract_audio(f);
    }
    return advance;
}

static bool selection_backdrop(KiN64Frontend *f, uint16_t *pixels, unsigned frame) {
    /* Portrait decoding owns the media plane during the ladder hold. The
     * interpolation plane is idle after the selection pages are loaded. */
    uint16_t *backdrop = f->ending_metadata_scratch;
    if (!backdrop) {
        f->selection_backdrop_cached = false;
        return false;
    }
    if (frame) {
        backdrop = selection_flash_prepare(f, frame);
    }
    if (!frame && !f->selection_backdrop_cached) {
        f->records_art_loaded = false;
        ki_records_attract_bind(NULL);
        ki_selection_backdrop_draw(&f->selection, backdrop, 0);
        f->selection_backdrop_cached = true;
    }
    if (pixels) {
        if (f->session.phase == KI_SESSION_SELECT || f->session.phase == KI_SESSION_CONFIRM) {
            if (stage_decode_rsp_copy_canvas(backdrop, pixels)) {
                return true;
            }
        } else if (stage_decode_rsp_copy_frame(backdrop, pixels)) {
            return true;
        }
        memcpy(pixels, backdrop, 153600);
    }
    return true;
}

/* One attract scene into the frame: a real-time logo or the retained movie. */
static void attract_scene_display(KiN64Frontend *f, surface_t *fb, uint16_t *pixels, unsigned scene,
                                  unsigned tick) {
    if (ki_n64_opening_scene(scene)) {
        ki_n64_media_frames_suspend(f->media);
        ki_n64_opening_draw(fb, scene, tick);
        /* The RDP wrote the frame: the CPU's overlay must not see stale lines. */
        data_cache_hit_invalidate(pixels, 320 * 240 * sizeof *pixels);
        return;
    }
    ki_n64_opening_release();
    ki_n64_media_frames_display(f->media, scene, ki_attract_scene_frame(scene, tick) - 1, pixels);
}

/* What a screen leaves for presentation: the BGR555 image to convert, or a frame
 * it already wrote in RGBA5551. */
typedef struct {
    const uint16_t *source;
    bool display_ready;
    unsigned backdrop_frame;
} FrontendFrame;

static void draw_extras_screen(KiN64Frontend *f, surface_t *fb, uint16_t *pixels) {
    if (ki_n64_frontend_draw_storm(f, fb)) {
        KiSelection *v = &f->selection;
        const KiFmvMenuHint hint =
            ki_fmv_draw_menu_body(&f->extras_menu, f->extras_available, f->extras_eyedol_ending,
                                  extras_clears(f), v, pixels, true, draw_arcade_menu_row);
        if (ki_n64_sound_test_playing(f)) {
            draw_sound_test_meter(pixels, f->session.ticks, f->extras_menu.row);
        }
        extras_draw_hint(v, pixels, hint, true);
        data_cache_hit_writeback(pixels, 320 * 240 * sizeof *pixels);
        return;
    }
    if (ki_n64_sound_test_playing(f)) {
        draw_sound_test_clouds(f, fb, pixels);
        return;
    }
    KiSelection *v = &f->selection;
    unsigned character, picture, tick;
    if (ki_n64_frontend_extras_portrait(f, &character, &tick)) {
        ki_n64_cart64_portrait_display(f->frames, character, tick, pixels);
        return;
    }
    if (ki_n64_frontend_extras_victory(f, &character, &picture)) {
        ki_n64_media_frames_display(f->media, character, picture, pixels);
        return;
    }
    unsigned local = 0;
    const KiEndingSceneInfo *scene = ki_n64_frontend_ending_scene(f, &local);
    if (scene) {
        draw_cart_ending(f, scene, local, pixels);
        return;
    }
    if (ki_n64_frontend_credits_tick(f, &local)) {
        draw_cart_credits(f, local, pixels);
        return;
    }
    unsigned cycle;
    if (ki_n64_frontend_extras_attract(f, &cycle, &tick)) {
        local = tick;
        unsigned clip = ki_attract_arcade_scene_at(cycle, &local);
        if (clip < KI_ATTRACT_SCENES) {
            attract_scene_display(f, fb, pixels, clip, local);
            ki_attract_home_overlay_rgba(v, pixels, cycle, tick);
            data_cache_hit_writeback(pixels, 320 * 240 * sizeof *pixels);
            return;
        }
    }
    extras_draw(f, pixels);
    stage_decode_rsp_to_rgba(pixels, pixels);
    return;
}

static void draw_records_screen(KiN64Frontend *f, uint16_t *pixels, FrontendFrame *frame) {
    KiSession *s = &f->session;
    uint16_t *canvas = pixels;
    if (s->phase != KI_SESSION_ATTRACT_RECORDS) {
        /* The dimmed fight stays in records_scratch. The media plane is
         * idle here and can hold the BGR555 backdrop and text. */
        assertf(f->media_scratch && f->media_scratch_bytes >= 320 * 240 * sizeof *canvas,
                "Records canvas unavailable");
        canvas = f->media_scratch;
        frame->source = canvas;
    }
    if (!ki_n64_records_frontend_draw(f, canvas)) {
        ki_n64_fatal("Original records composition failed");
    }
    if (s->phase == KI_SESSION_INITIALS) {
        debugf("RECORDS_UI cursor=%u grid_x=%u grid_y=%u completion=%u remaining=%u owned=%u\n",
               s->initial_cursor, s->initial_grid_x, s->initial_grid_y, s->initial_completion,
               s->initial_remaining, f->records_backdrop_owned);
    }
}

static void draw_ending_screen(KiN64Frontend *f, uint16_t *pixels, FrontendFrame *frame,
                               bool hash) {
    KiSession *s = &f->session;
    unsigned local = 0;
    const KiEndingSceneInfo *scene = s->phase == KI_SESSION_BOSS_MOVIE
                                         ? ki_boss_at(s->boss_movie_kind, s->phase_ticks, &local)
                                         : ki_ending_at(s->characters[0], s->phase_ticks, &local);
    assertf(scene, "Ending exceeded shared scene timeline");
    unsigned source_frame = local / scene->cadence;
    if (source_frame >= scene->frames) {
        source_frame = scene->frames - 1;
    }
    source_frame = draw_cart_ending(f, scene, local, pixels);
    frame->display_ready = true;
    if (hash) {
        debugf("UI_ENDING phase=%u character=%u kind=%u tick=%u scene=%u local_tick=%u "
               "source_frame=%u\n",
               s->phase, s->characters[0], s->boss_movie_kind, s->phase_ticks, scene->id, local,
               source_frame);
    }
}

static void draw_attract_screen(KiN64Frontend *f, surface_t *fb, uint16_t *pixels,
                                FrontendFrame *frame, bool hash) {
    KiSession *s = &f->session;
    KiSelection *v = &f->selection;
    unsigned tick = s->phase_ticks;
    unsigned scene = s->home_attract ? ki_attract_arcade_scene_at(s->attract_cycle, &tick)
                                     : ki_attract_scene_at(s->attract_cycle, &tick);
    assertf(scene < KI_ATTRACT_SCENES || scene == KI_ATTRACT_ARCADE_BLANK,
            "Attract cycle exceeded shared scene timeline");
    if (scene == KI_ATTRACT_ARCADE_BLANK) {
        memset(pixels, 0, 320 * 240 * sizeof *pixels);
    } else {
        unsigned source_frame = ki_attract_scene_frame(scene, tick) - 1;
        attract_scene_display(f, fb, pixels, scene, tick);
        frame->display_ready = true;
        if (hash) {
            debugf("UI_ATTRACT cycle=%u tick=%u scene=%u id=%u local_tick=%u source_frame=%u\n",
                   s->attract_cycle, s->phase_ticks, scene, ki_attract_scenes[scene].id, tick,
                   source_frame);
        }
    }
    if (frame->display_ready && s->home_attract) {
        ki_attract_home_overlay_rgba(v, pixels, s->attract_cycle, s->phase_ticks);
        data_cache_hit_writeback(pixels, 320 * 240 * sizeof *pixels);
    } else if (s->home_attract) {
        ki_attract_home_overlay(v, pixels, s->attract_cycle, s->phase_ticks);
    }
}

static void draw_versus_screen(KiN64Frontend *f, uint16_t *pixels, FrontendFrame *frame) {
    KiSession *s = &f->session;
    KiSelection *v = &f->selection;
    if (f->versus_cue_pending) {
        cue(s->ticks, 0x88025098, 231, 0, 0);
        f->versus_cue_pending = false;
        f->versus_started = get_ticks();
        debugf("UI_AV_START pair=0 tick=%u wait_us=%u\n", s->ticks,
               TIMER_MICROS(get_ticks() - f->versus_requested));
        ki_n64_audio_report(0, s->ticks);
    }
    ki_n64_cart64_versus_display(f->frames, f->media_characters, s->phase_ticks, pixels);
    ki_selection_versus_overlay_rgba(v, pixels, s->phase_ticks, ki_session_fight_side(s, 0));
    data_cache_hit_writeback(pixels, 320 * 240 * sizeof *pixels);
    frame->display_ready = true;
    if (f->versus_last_frame != s->phase_ticks / 2) {
        uint64_t now = get_ticks();
        if (f->versus_presented) {
            unsigned us = TIMER_MICROS(now - f->versus_presented);
            if (us > f->versus_max_interval_us) {
                f->versus_max_interval_us = us;
            }
        }
        f->versus_presented = now;
        f->versus_last_frame = s->phase_ticks / 2;
        ++f->versus_frames;
    }
}

static void draw_selection_screen(KiN64Frontend *f, surface_t *fb, FrontendFrame *frame) {
    KiSession *s = &f->session;
    KiSelection *v = &f->selection;
    unsigned mode = f->practice_selecting && !s->confirmed[0] ? KI_SESSION_ARCADE : s->mode;
    unsigned side = f->practice_selecting ? 0 : ki_session_fight_side(s, 0);
    frame->backdrop_frame = f->selection_lightning.frame;
    if (f->title_break_ticks) {
        /* The arena image holds the outgoing tile atlas. Reuse the title
         * plane for the selection canvas behind it. */
        uint16_t *canvas = f->media_scratch;
        /* Reuse the canvas between authored fighter frames, then paint
         * the current pose at the same cadence as ordinary selection. */
        unsigned pose = (v->animation[0] / 4) * 5 + frame->backdrop_frame;
        if (f->title_break_pose != pose) {
            f->records_art_loaded = false;
            ki_records_attract_bind(NULL);
            if (selection_backdrop(f, canvas, frame->backdrop_frame)) {
                ki_n64_local_selection_overlay(v, canvas, mode, side);
            } else {
                ki_n64_local_selection_draw(v, canvas, mode, side);
            }
            if (!ki_n64_bgr555_to_rgba5551(canvas, canvas)) {
                stage_decode_rsp_to_rgba(canvas, canvas);
            }
            f->title_break_pose = pose;
        }
        ki_n64_title_break_draw(&f->title_break, fb, canvas, f->records_scratch,
                                KI_N64_TITLE_BREAK_TICKS - f->title_break_ticks);
        frame->display_ready = true;
    } else {
        /* The title transition has released its tile atlas. Compose BGR555
         * in that scratch plane so VI scanout only sees RGBA5551, even
         * when Ares samples a recently retired display buffer. */
        assertf(f->records_scratch, "Selection canvas unavailable");
        uint16_t *canvas = f->records_scratch;
        f->title_break.ready = false;
        frame->source = canvas;
        if (selection_backdrop(f, canvas, frame->backdrop_frame)) {
            ki_n64_local_selection_overlay(v, canvas, mode, side);
        } else {
            ki_n64_local_selection_draw(v, canvas, mode, side);
        }
        if (s->phase == KI_SESSION_SELECT && mode == KI_SESSION_VERSUS) {
            ki_selection_welcome(v, canvas, s->welcome_ticks);
        }
    }
}

/* Decodes the shared selection backdrop while the title is idle, one
 * flash image per title render. */
static void warm_selection_backdrop(KiN64Frontend *f) {
    if (!f->selection_backdrop_cached) {
        selection_backdrop(f, NULL, 0);
    } else {
        /* Warm one frame per title render. Image 2 appears first. */
        static const unsigned order[] = {2, 1, 3, 4};
        for (unsigned i = 0; i < 4; ++i) {
            if (f->selection_flash_ready & (1u << order[i])) {
                continue;
            }
            selection_flash_prepare(f, order[i]);
            break;
        }
    }
}

static void draw_home_title_screen(KiN64Frontend *f, surface_t *fb, uint16_t *pixels,
                                   FrontendFrame *frame) {
    KiSelection *v = &f->selection;
    if (f->title_scores_open) {
        unsigned page = f->title_scores_page;
        unsigned tick = ki_records_page_start(page);
        if (tick < KI_RECORD_COMBO_PAGE_START && ki_n64_frontend_draw_storm(f, fb)) {
            /* The records glyphs are BGR555. Compose them on a transparent
             * scratch plane so the warped backdrop can stay in scanout format. */
            uint16_t *overlay = f->ending_metadata_scratch;

            enum { COUNT = 320 * 240, TRANSPARENT = 0x8000 };

            for (unsigned i = 0; i < COUNT; ++i) {
                overlay[i] = TRANSPARENT;
            }
            ki_records_attract_overlay(v, overlay, &f->records, tick + 32);
            for (unsigned i = 0; i < COUNT; ++i) {
                if (overlay[i] != TRANSPARENT) {
                    pixels[i] = ki_fx_bgr_to_rgba(overlay[i]);
                }
            }
            data_cache_hit_writeback(pixels, COUNT * sizeof *pixels);
            frame->display_ready = true;
        } else {
            ki_records_attract_draw(v, pixels, &f->records, tick + 32);
        }
    } else {
        if (f->title_row == KI_N64_TITLE_ARCADE) {
            warm_selection_backdrop(f);
        }
        if (ki_n64_frontend_draw_storm(f, fb)) {
            /* Lightning lights the logo as it lights the sky. */
            const KiN64TitleStorm *storm = title_storm(f);
            TitleStormFlash flash;
            if (storm->glow) {
                title_storm_flash_tables(&flash, storm->glow);
            }
            const TitleStormFlash *lit = storm->glow ? &flash : NULL;
            title_storm_logo(storm, f->media_scratch, pixels, lit);
            draw_home_title_overlay(f, pixels, true, lit);
            data_cache_hit_writeback(pixels, 320 * 240 * sizeof *pixels);
            f->title_presented = pixels;
            frame->display_ready = true;
        } else {
            memcpy(f->records_scratch, f->media_scratch, 320 * 240 * sizeof *pixels);
            draw_home_title_overlay(f, f->records_scratch, false, NULL);
            frame->source = f->records_scratch;
        }
        f->title_break.ready = false;
    }
}

static void log_frontend_draw(KiN64Frontend *f, const uint16_t *pixels, unsigned compose_us,
                              unsigned convert_us, bool hash, unsigned backdrop_frame) {
    KiSession *s = &f->session;
    KiSelection *v = &f->selection;
    uint32_t value = 2166136261u;
    unsigned hash_us = 0;
    if (hash) {
        uint64_t hash_start = get_ticks();
        const uint8_t *rgba = (const uint8_t *)pixels;
        for (unsigned i = 0; i < 320 * 240 * 2; ++i) {
            value = (value ^ rgba[i]) * 16777619u;
        }
        hash_us = TIMER_MICROS(get_ticks() - hash_start);
    }
    /* RSP helper completed its DMA/cache handoff before CPU observation/display. */
    if ((s->phase != KI_SESSION_ATTRACT_MOVIE && s->phase != KI_SESSION_VERSUS_MOVIE &&
         s->phase != KI_SESSION_MATCH_LOAD) ||
        hash) {
        debugf("UI_DRAW phase=%u compose_us=%u convert_us=%u writeback_us=0 hash=%u hash_us=%u\n",
               s->phase, compose_us, convert_us, hash, hash_us);
    }
    if (hash && s->phase == KI_SESSION_ATTRACT_MOVIE) {
        debugf("ATTRACT_HASH cycle=%u phase_tick=%u hash=%08lx\n", s->attract_cycle, s->phase_ticks,
               (unsigned long)value);
    } else if (hash) {
        debugf("UI_HASH phase=%s phase_tick=%u character1=%u character2=%u palette1=%u palette2=%u "
               "confirmed1=%u confirmed2=%u animation1=%u animation2=%u carousel1=%d carousel2=%d "
               "confirm_ticks1=%u confirm_ticks2=%u winner=%u hash=%08lx mode=%u backdrop=%u\n",
               ki_session_phase_name(s->phase), s->phase_ticks, s->characters[0], s->characters[1],
               s->palettes[0], s->palettes[1], s->confirmed[0], s->confirmed[1], v->animation[0],
               v->animation[1], v->carousel[0], v->carousel[1], v->confirm_ticks[0],
               v->confirm_ticks[1], s->winner, (unsigned long)value, s->mode, backdrop_frame);
    }
}

void ki_n64_frontend_draw(KiN64Frontend *f, surface_t *fb, bool hash) {
    KiSession *s = &f->session;
    KiSelection *v = &f->selection;
    uint64_t compose_start = get_ticks();
    uint16_t *pixels = CachedAddr(fb->buffer);
    /* Every route below writes the complete image. */
    FrontendFrame frame = {.source = pixels};
    if (f->extras_open) {
        draw_extras_screen(f, fb, pixels);
        return;
    }
    if (s->phase == KI_SESSION_COMPLETE) {
        memset(pixels, 0, 320 * 240 * sizeof *pixels);
    } else if (ki_n64_frontend_backdrop_screen(s, s->phase) ||
               s->phase == KI_SESSION_ATTRACT_RECORDS) {
        draw_records_screen(f, pixels, &frame);
    } else if (s->phase == KI_SESSION_BOSS_MOVIE || s->phase == KI_SESSION_ENDING_MOVIE) {
        draw_ending_screen(f, pixels, &frame, hash);
    } else if (s->phase == KI_SESSION_CREDITS) {
        draw_cart_credits(f, s->phase_ticks, pixels);
        frame.display_ready = true;
    } else if (s->phase == KI_SESSION_VICTORY_MOVIE) {
        ki_n64_media_frames_display(f->media, s->characters[s->winner],
                                    s->phase_ticks / KI_MOVIE_VICTORY_FRAME_TICKS, pixels);
        frame.display_ready = true;
    } else if (s->phase == KI_SESSION_ATTRACT_MOVIE) {
        draw_attract_screen(f, fb, pixels, &frame, hash);
    } else if (s->phase == KI_SESSION_VERSUS_MOVIE) {
        draw_versus_screen(f, pixels, &frame);
    } else if (s->phase == KI_SESSION_MATCH_LOAD) {
        unsigned a = ki_movie_versus_frames(f->media_characters[0]),
                 b = ki_movie_versus_frames(f->media_characters[1]);
        unsigned tick = 2 * (a > b ? a : b);
        unsigned side = ki_session_fight_side(s, 0);
        ki_n64_cart64_versus_display(f->frames, f->media_characters, tick, pixels);
        ki_selection_versus_overlay_rgba(v, pixels, tick, side);
        data_cache_hit_writeback(pixels, 320 * 240 * sizeof *pixels);
        frame.display_ready = true;
    } else if (s->phase == KI_SESSION_SELECT || s->phase == KI_SESSION_CONFIRM) {
        draw_selection_screen(f, fb, &frame);
    } else if (s->phase == KI_SESSION_LADDER) {
        if (!selection_backdrop(f, pixels, 0)) {
            ki_selection_backdrop_draw(v, pixels, 0);
        }
        ki_selection_ladder_side_overlay(v, pixels, s->opponents, s->bout, s->ladder_scroll,
                                         s->input_player);
    } else if (s->phase == KI_SESSION_TITLE && s->home_attract) {
        draw_home_title_screen(f, fb, pixels, &frame);
    } else {
        ki_selection_art_background(&v->art, pixels);
        ki_n64_arcade_menu_text(v, pixels, "KILLER INSTINCT", 160, 65, 1, true, false);
        draw_arcade_menu_row(v, pixels, s->mode == KI_SESSION_ARCADE ? "ARCADE" : "LOCAL VERSUS",
                             125, 1, true, false);
        ki_n64_arcade_menu_text(v, pixels, "UP DOWN CHOOSE", 160, 180, 2, true, false);
        ki_n64_arcade_menu_text(v, pixels, "START TO SELECT", 160, 200, 2, true, false);
    }
    unsigned compose_us = TIMER_MICROS(get_ticks() - compose_start);
    uint64_t convert_start = get_ticks();
    if (!frame.display_ready && (s->phase == KI_SESSION_SELECT || s->phase == KI_SESSION_CONFIRM ||
                                 (s->phase == KI_SESSION_LADDER && s->ladder_scroll > 0))) {
        frame.display_ready = ki_n64_bgr555_to_rgba5551(frame.source, pixels);
    }
    if (!frame.display_ready) {
        stage_decode_rsp_to_rgba(frame.source, pixels);
    }
    unsigned convert_us = TIMER_MICROS(get_ticks() - convert_start);
    log_frontend_draw(f, pixels, compose_us, convert_us, hash, frame.backdrop_frame);
}
