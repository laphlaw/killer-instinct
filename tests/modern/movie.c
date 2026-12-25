#include "runtime/movie.h"
#include "core/simulation/simulation.h"
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static KiMovies movies;
static uint16_t pixels[320 * 240], again[320 * 240];

static void capture_sound(void *context, const KiSoundEvent *event) {
    KiSoundEvent *out = context;
    assert(!out->value);
    *out = *event;
}

static void check_eyedol_victory_audio(const KiMovies *bank) {
    KiSoundEvent sound = {0};
    ki_movies_victory_events(bank, KI_CHARACTER_EYEDOL, 24 * KI_MOVIE_VICTORY_FRAME_TICKS, 123, 1,
                             capture_sound, &sound);
    assert(sound.value == 3214 && sound.character == KI_CHARACTER_EYEDOL && sound.side == 1 &&
           sound.tick == 123 && sound.direct);
    sound = (KiSoundEvent){0};
    ki_movies_victory_events(bank, KI_CHARACTER_EYEDOL, 28 * KI_MOVIE_VICTORY_FRAME_TICKS, 127, 0,
                             capture_sound, &sound);
    assert(sound.value == 1314 && sound.side == 0);
}

static void *load(const char *path, size_t *bytes) {
    FILE *f = fopen(path, "rb");
    assert(f);
    assert(!fseek(f, 0, SEEK_END));
    *bytes = ftell(f);
    rewind(f);
    void *p = malloc(*bytes);
    assert(p && fread(p, 1, *bytes, f) == *bytes);
    fclose(f);
    return p;
}

int main(int argc, char **argv) {
    assert(argc == 2 || argc == 7);
    size_t bytes;
    void *data = load(argv[1], &bytes);
    unsigned victory = bytes >= 4 && !memcmp(data, "KIVC", 4);
    assert(victory ? ki_movies_victory_init(&movies, data, bytes)
                   : ki_movies_init(&movies, data, bytes));
    if (argc == 7) {
        unsigned ch = strtoul(argv[2], NULL, 0), side = strtoul(argv[3], NULL, 0),
                 frame = strtoul(argv[4], NULL, 0);
        assert(frame);
        size_t n;
        void *before = load(argv[5], &n);
        assert(n == sizeof(pixels));
        memcpy(pixels, before, n);
        if (victory) {
            assert(side == 0);
            assert(ki_movies_victory_draw(&movies, ch, (frame - 1) * KI_MOVIE_VICTORY_FRAME_TICKS,
                                          pixels));
        } else {
            assert(ki_movies_draw_one(&movies, ch, side, (frame - 1) * 2, pixels));
        }
        FILE *f = fopen(argv[6], "wb");
        assert(f && fwrite(pixels, 1, sizeof(pixels), f) == sizeof(pixels));
        fclose(f);
        free(before);
    } else if (victory) {
        const bool eyedol = ((uint8_t *)data)[8] == 11;
        const unsigned clips = eyedol ? 11 : 10;
        unsigned total = 0;
        for (unsigned ch = 0; ch < clips; ++ch) {
            unsigned count = ki_movie_victory_frames(ch);
            for (unsigned i = 0; i < count; ++i) {
                assert(
                    ki_movies_victory_draw(&movies, ch, i * KI_MOVIE_VICTORY_FRAME_TICKS, pixels));
                ++total;
            }
            memcpy(again, pixels, sizeof(pixels));
            assert(ki_movies_victory_draw(&movies, ch, 9999, pixels));
            assert(!memcmp(again, pixels, sizeof(pixels)));
            assert(ki_movies_victory_draw(&movies, ch, 0, pixels));
            memcpy(again, pixels, sizeof(pixels));
            assert(ki_movies_victory_draw(&movies, (ch + 1) % clips, 40, pixels));
            assert(ki_movies_victory_draw(&movies, ch, 0, pixels));
            assert(!memcmp(again, pixels, sizeof(pixels)));
        }
        assert(total == (eyedol ? 679u : 624u));
        assert(!!ki_movies_has_victory(&movies, 10) == eyedol);
        assert(!!ki_movies_victory_draw(&movies, 10, 0, pixels) == eyedol);
        if (eyedol) {
            check_eyedol_victory_audio(&movies);
            uint8_t *bank = data;
            const size_t clip_end = bank[356] | (uint32_t)bank[357] << 8 |
                                    (uint32_t)bank[358] << 16 | (uint32_t)bank[359] << 24;
            if (clip_end < bytes) {
                uint8_t saved = bank[bytes - 4];
                bank[bytes - 4] = 55; /* Legacy audio frame beyond the end of the clip. */
                assert(!ki_movies_victory_init(&movies, data, bytes));
                bank[bytes - 4] = saved;
                assert(ki_movies_victory_init(&movies, data, bytes));
            }
            KiMovieClipInfo info;
            assert(ki_movies_clip_info(data, KI_MOVIE_DIRECTORY_BYTES, bytes, 1,
                                       KI_CHARACTER_EYEDOL, &info));
            const unsigned characters[2] = {KI_CHARACTER_EYEDOL};
            const void *clips_data[2] = {bank + info.offset};
            const size_t sizes[2] = {info.bytes};
            assert(ki_movies_selected_init(&movies, data, KI_MOVIE_DIRECTORY_BYTES, bytes, 1,
                                           characters, clips_data, sizes));
            assert(ki_movies_victory_draw(&movies, KI_CHARACTER_EYEDOL, 0, pixels));
            check_eyedol_victory_audio(&movies);
        } else {
            KiSoundEvent sound = {0};
            ki_movies_victory_events(&movies, KI_CHARACTER_EYEDOL,
                                     24 * KI_MOVIE_VICTORY_FRAME_TICKS, 123, 1, capture_sound,
                                     &sound);
            assert(!sound.value);
        }
        assert(!ki_movies_draw_one(&movies, 0, 0, 0, pixels));
        assert(!ki_movies_victory_init(&movies, data, bytes - 1));
        assert(!ki_movies_init(&movies, data, bytes));
        printf("VICTORY_MOVIES clips=%u frames=%u backwards_seek character_change final_hold "
               "truncated_wrong_kind passed\n",
               clips, total);
    } else {
        unsigned total = 0;
        for (unsigned ch = 0; ch < 11; ++ch) {
            unsigned count = ki_movie_versus_frames(ch);
            for (unsigned i = 0; i < count; ++i) {
                assert(ki_movies_draw_one(&movies, ch, 0, i * 2, pixels));
                ++total;
            }
            memcpy(again, pixels, sizeof(pixels));
            assert(ki_movies_draw_one(&movies, ch, 0, 9999, pixels));
            assert(!memcmp(again, pixels, sizeof(pixels)));
            /* Disposable caches must seek backwards and across character changes. */
            assert(ki_movies_draw_one(&movies, ch, 0, 0, pixels));
            memcpy(again, pixels, sizeof(pixels));
            assert(ki_movies_draw_one(&movies, (ch + 1) % 11, 0, 40, pixels));
            assert(ki_movies_draw_one(&movies, ch, 0, 0, pixels));
            assert(!memcmp(again, pixels, sizeof(pixels)));
            assert(ki_movies_draw_one(&movies, ch, 1, 0, pixels));
            for (unsigned y = 0; y < 240; ++y) {
                for (unsigned x = 0; x < 160; ++x) {
                    assert(pixels[y * 320 + 160 + x] == again[y * 320 + 159 - x]);
                }
            }
        }
        assert(total == 514);
        assert(!ki_movies_init(&movies, data, bytes - 1));
        assert(!ki_movies_init(&movies, data, 16));
        KiMovie bad;
        uint8_t header[] = {3, 1, 0, 13, 8, 255, 255};
        uint8_t quant[128] = {0}, zig[64] = {0};
        assert(!ki_movie_init(&bad, header, sizeof(header), quant, zig));
        printf("MOVIES clips=11 frames=%u backwards_seek character_change mirrored "
               "truncated_assets passed\n",
               total);
    }
    free(data);
    return 0;
}
