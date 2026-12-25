#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "runtime/ending.h"

enum {
    KI_N64_CART_MOVIE_ENTRY_BYTES = 20,
    KI_N64_CART_ENDING_FIRST = 37,
    KI_N64_CART_LEGACY_ENDINGS = 35,
    KI_N64_CART_EYEDOL_VICTORY = KI_N64_CART_ENDING_FIRST + KI_ENDING_MOVIE_CLIPS,
};
/* Independent full320x240 frames: KIVFv1 BGR555 or v3 display-ready RGBA16.
 * Counts are supplied by the shared source catalog, never inferred from a
 * caller's shorter metadata prefix. Platform owns file, scratch and lifetimes. */
typedef struct KiN64MediaFrames KiN64MediaFrames;
KiN64MediaFrames *ki_n64_media_frames_open(const char *path, const unsigned *counts,
                                           unsigned clips);
/* Optional caller-owned aligned scratch (153600+1024 bytes minimum). It must
 * stay disjoint from output/records/UI art and live until close. Never freed. */
KiN64MediaFrames *ki_n64_media_frames_open_buffer(const char *path, const unsigned *counts,
                                                  unsigned clips, void *scratch, unsigned capacity);
/* Borrow a separate directory buffer for the same lifetime as the pixels. */
KiN64MediaFrames *ki_n64_media_frames_open_workspaces(const char *path, const unsigned *counts,
                                                      unsigned clips, void *scratch,
                                                      unsigned capacity, void *directory,
                                                      unsigned directory_capacity);
void ki_n64_media_frames_close(KiN64MediaFrames *);
/* Defaulttrue. Re-enabling invalidates the retained unchecked frame. */
void ki_n64_media_frames_set_verify(KiN64MediaFrames *, bool enabled);
/* Borrow a disjoint RAM buffer for the complete compressed file. Read one
 * bounded chunk per step; playback does no file I/O after it becomes ready. */
unsigned ki_n64_media_frames_file_bytes(const KiN64MediaFrames *);
bool ki_n64_media_frames_preload_begin(KiN64MediaFrames *, void *buffer, unsigned capacity);
bool ki_n64_media_frames_preload_pending(const KiN64MediaFrames *);
unsigned ki_n64_media_frames_preload_step(KiN64MediaFrames *, unsigned chunk_bytes);
bool ki_n64_media_frames_cart_begin(KiN64MediaFrames *, void *staging, unsigned capacity,
                                    unsigned rom_address);
bool ki_n64_media_frames_stream_begin(KiN64MediaFrames *, void *buffer, unsigned capacity);
/* Borrow the decoded image until the next get/draw/close; no composition copy.
 * Useful when the caller can convert this clean source directly into display. */
const uint16_t *ki_n64_media_frames_pixels(KiN64MediaFrames *, unsigned clip, unsigned frame);
void ki_n64_media_frames_draw(KiN64MediaFrames *, unsigned clip, unsigned frame, uint16_t *bgr);
/* KIVF v3 stores complete RGBA16 presentation frames, including overlays.
 * Decode into an acquired framebuffer and publish CPU writes; retain no target. */
void ki_n64_media_frames_display(KiN64MediaFrames *, unsigned clip, unsigned frame, uint16_t *rgba);
/* Frees the open movie's decoder while a real-time logo is on screen. */
void ki_n64_media_frames_suspend(KiN64MediaFrames *);
void ki_n64_cart64_movie_workspace(bool on);

/* Opportunistic decode on a tick where the current picture is still on screen. */
bool ki_n64_cart64_movie_prefetch(KiN64MediaFrames *);
/* Record a framebuffer submission and drop the timing baseline across transport changes. */
void ki_n64_cart64_victory_submitted(KiN64MediaFrames *, bool new_picture, bool continuous);
/* Advance an ending by at most one decoder slice or one buffered picture. */
bool ki_n64_cart64_ending_prepare(KiN64MediaFrames *, unsigned clip, unsigned frame, bool seek);
unsigned ki_n64_cart64_movie_rate(const KiN64MediaFrames *, unsigned clip);
/* Passive counters use attract clip indices and ending scene IDs. */
void ki_n64_cart_movie_report(unsigned clip, unsigned decoded, unsigned skipped,
                              unsigned average_us, unsigned peak_us, unsigned motion_us);
