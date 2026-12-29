#include "records_frontend.h"
#include "platform/n64/n64_error.h"
#include "platform/n64/src/audio/audio.h"
#include "platform/n64/src/io/assets.h"
#include "runtime/cabinet_ui.h"
#include "runtime/records_ui.h"
#include <stdlib.h>
#include <string.h>
#ifdef N64
#include <malloc.h>
#endif
bool ki_n64_records_frontend_capture(KiN64Frontend *f, KiSessionPhase old, unsigned tick,
                                     const KiGame *g, KiN64RecordsSceneDraw scene, void *ctx) {
    if (!f || !f->active || !ki_n64_frontend_backdrop_screen(&f->session, f->session.phase) ||
        ki_n64_frontend_backdrop_screen(&f->session, old) ||
        (unsigned)old > KI_SESSION_ATTRACT_RECORDS || f->records_backdrop) {
        return false;
    }
    if (old == KI_SESSION_CREDITS) {
        /* Original 2BE04 calls 2C9B8 before final records. Credits have
         * already released the arena, so the initials backdrop starts black. */
        if (!f->records_scratch) {
            return false;
        }
        memset(f->records_scratch, 0, 320 * 240 * sizeof *f->records_scratch);
        f->records_backdrop = f->records_scratch;
        f->records_backdrop_owned = false;
        return true;
    }
    bool victory = old == KI_SESSION_VICTORY_MOVIE;
    if (victory) {
        if (!f->records_scratch || !f->media || f->media_kind != 2 || f->session.winner > 1 ||
            !ki_movie_victory_frames(f->session.characters[f->session.winner])) {
            return false;
        }
    } else if (!g || !scene) {
        return false;
    }
    bool borrowed = !victory && f->records_capture;
    if (borrowed && !f->records_scratch) {
        return false;
    }
    uint16_t *pixels = f->records_scratch;
    if (!victory && !borrowed) {
#ifdef N64
        pixels = memalign(64, 320 * 240 * 2);
#else
        pixels = malloc(320 * 240 * 2);
#endif
    }
    if (!pixels) {
        return false;
    }
    const uint16_t *source = borrowed ? f->records_capture : pixels;
    if (borrowed) {
        uintptr_t a = (uintptr_t)pixels, b = (uintptr_t)source;
        if (a >= b ? a - b < 153600 : b - a < 153600) {
            return false;
        }
    }
    if (victory) {
        source = ki_n64_media_frames_pixels(f->media, f->session.characters[f->session.winner],
                                            tick / KI_MOVIE_VICTORY_FRAME_TICKS);
    } else {
        surface_t output = surface_make_linear((void *)source, FMT_RGBA16, 320, 240);
        if (!scene(&output, g, ctx)) {
            if (!borrowed) {
                free(pixels);
            }
            return false;
        }
    }
    if (!source) {
        if (!victory && !borrowed) {
            free(pixels);
        }
        return false;
    }
    if (victory) {
        uintptr_t a = (uintptr_t)pixels, b = (uintptr_t)source;
        if (a >= b ? a - b < 153600 : b - a < 153600) {
            return false;
        }
    }
    for (unsigned i = 0; i < 320 * 240; ++i) {
        unsigned c = source[i];
        unsigned bgr = victory ? c : (((c >> 11) & 31) | ((c >> 1) & 992) | ((c & 62) << 9));
        pixels[i] = (uint16_t)((bgr & 0x7bde) >> 1);
    }
    f->records_backdrop = pixels;
    f->records_backdrop_owned = !victory && !borrowed;
    return true;
}

void ki_n64_records_frontend_release(KiN64Frontend *f) {
    if (f) {
        if (f->records_backdrop_owned) {
            free(f->records_backdrop);
        }
        f->records_backdrop = NULL;
        f->records_backdrop_owned = false;
    }
}

void ki_n64_records_frontend_load_art(KiN64Frontend *f, uint16_t *backdrop, void *scratch) {
    if (!f->records_art_loaded) {
        int h = ki_n64_asset_open("/records-attract.bin");
        int n = h >= 0 ? ki_n64_asset_size(h) : 0;
        assertf(h >= 0 && n > 0 && backdrop, "Records art/scratch unavailable");
        assertf(scratch && scratch != backdrop && n <= 153600,
                "Records packet scratch unavailable");
        /* Decode once into the separate backdrop plane. */
        uint8_t *packet = scratch;
        if (!ki_n64_asset_read_at(h, 0, packet, n)) {
            ki_n64_fatal("Records art read failed");
        }
        ki_n64_asset_close(h);
        void (*service)(void) = ki_n64_audio_load_active() ? ki_n64_audio_load_service : NULL;
        if (service) {
            service();
        }
        ki_records_attract_bind(backdrop);
        if (!ki_records_attract_init_with_service(packet, n, service)) {
            ki_n64_fatal("Records art decode failed");
        }
        f->records_art_loaded = true;
    }
}

bool ki_n64_records_frontend_draw(KiN64Frontend *f, uint16_t *pixels) {
    if (!f || !f->active || !pixels) {
        return false;
    }
    KiSession *s = &f->session;
    if (s->phase == KI_SESSION_INITIALS) {
        if (!f->records_backdrop) {
            return false;
        }
        memcpy(pixels, f->records_backdrop, 320 * 240 * 2);
        KiRecordEntryVisual visual = {.qualify_only = ki_session_has_ladder_initials(s),
                                      .grid_x = s->initial_draw_x,
                                      .grid_y = s->initial_draw_y,
                                      .cursor = s->initial_draw_cursor,
                                      .blink = s->initial_blink,
                                      .completion_ticks = s->initial_draw_completion,
                                      .remaining_ticks = s->initial_remaining,
                                      .origin_x = 80,
                                      .winner = s->winner == 0};
        ki_records_initials_draw(&f->selection, pixels, &s->pending_record, s->record_flags,
                                 &visual);
    } else if (s->phase == KI_SESSION_VERSUS_CONTINUE) {
        if (!f->records_backdrop) {
            return false;
        }
        memcpy(pixels, f->records_backdrop, 320 * 240 * 2);
        ki_cabinet_versus_continue_draw(&f->selection, pixels, s->phase_ticks, s->winner ^ 1);
    } else if (ki_n64_frontend_loss_screen(s, s->phase)) {
        if (!f->records_backdrop) {
            return false;
        }
        memcpy(pixels, f->records_backdrop, 320 * 240 * 2);
        if (s->phase == KI_SESSION_CONTINUE) {
            ki_cabinet_home_continue_draw(&f->selection, pixels, s->phase_ticks);
        } else {
            ki_cabinet_game_over_draw(&f->selection, pixels);
        }
    } else if (s->phase == KI_SESSION_ATTRACT_RECORDS) {
        if (!s->records) {
            return false;
        }
        assertf(f->media_scratch_bytes >= 153600, "Records backdrop scratch unavailable");
        ki_n64_records_frontend_load_art(f, f->media_scratch, f->records_scratch);
        if (s->home_attract) {
            ki_records_attract_draw(&f->selection, pixels, s->records, s->phase_ticks);
        } else {
            ki_records_short_attract_draw(&f->selection, pixels, s->records, s->phase_ticks,
                                          s->attract_cycle % KI_RECORD_CHARACTERS);
        }
    } else {
        return false;
    }
    return true;
}
