#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Offline exact original BGR555 frames, indexed SDK lossless-LZ4 records.
 * N64 owns streaming/decompression; original shared movie decoder is the oracle. */
typedef struct KiN64MovieFrames KiN64MovieFrames;
KiN64MovieFrames *ki_n64_movie_frames_open(void);

enum {
    KI_N64_MOVIE_HALF_SCRATCH_BYTES = 160 * 240 * 2 + 256,
    KI_N64_MOVIE_SCRATCH_BYTES = 2 * KI_N64_MOVIE_HALF_SCRATCH_BYTES
};

/* Optional caller-owned16-aligned storage for both retained halves. Capacity
 * must be at least154112B; keep it live/disjoint from output until close.
 * Per-half SDK decode margins stay256B. Borrowed storage is never freed. */
KiN64MovieFrames *ki_n64_movie_frames_open_buffer(void *scratch, unsigned capacity);
void ki_n64_movie_frames_set_interpolation_buffer(KiN64MovieFrames *, unsigned side, void *buffer,
                                                  unsigned capacity);
KiN64MovieFrames *ki_n64_movie_frames_open_named(const char *path, void *scratch,
                                                 unsigned capacity);
void ki_n64_movie_frames_close(KiN64MovieFrames *);
/* Defaulttrue: verify every newly decompressed original half's raw FNV.
 * Disabling is an explicit performance policy, not pixel/format degradation.
 * Re-enabling invalidates both cached halves so the next draw verifies them. */
void ki_n64_movie_frames_set_verify(KiN64MovieFrames *, bool enabled);
void ki_n64_movie_frames_draw(KiN64MovieFrames *, const unsigned characters[2], unsigned tick,
                              uint16_t *bgr);
void ki_n64_cart64_versus_picture_workspace(KiN64MovieFrames *, void *buffer, unsigned bytes);
void ki_n64_cart64_versus_display(KiN64MovieFrames *, const unsigned characters[2], unsigned tick,
                                  uint16_t *rgba);
void ki_n64_cart64_portrait_display(KiN64MovieFrames *, unsigned character, unsigned tick,
                                    uint16_t *rgba);
void ki_n64_cart64_versus_prime(KiN64MovieFrames *, const unsigned characters[2]);
bool ki_n64_cart64_versus_prefetch(KiN64MovieFrames *, const unsigned characters[2]);
/* Present the character's unmirrored VS clip centered on a 320x240 canvas. */
void ki_n64_movie_frames_draw_portrait(KiN64MovieFrames *, unsigned character, unsigned tick,
                                       uint16_t *bgr);
