/* Host frame exporters receive the validated timeline on stdin. Each value
 * is one little-endian word. Never deserialize C pointers or struct padding. */
#include <stdio.h>
#include <stdlib.h>

static unsigned word(void) {
    unsigned char b[4];
    if (fread(b, 1, sizeof b, stdin) != sizeof b) {
        exit(21);
    }
    return b[0] | (unsigned)b[1] << 8 | (unsigned)b[2] << 16 | (unsigned)b[3] << 24;
}

#ifdef KI_CACHE_ATTRACT
#include "runtime/attract.h"

KiAttractScene ki_attract_scenes[KI_ATTRACT_SCENES];

int load_scene_data(void) {
    for (unsigned i = 0; i < KI_ATTRACT_SCENES; ++i) {
        KiAttractScene *s = &ki_attract_scenes[i];
        s->id = word();
        s->asset = word();
        s->segments = word();
        s->frames = word();
        s->cadence = word();
        s->hold = word();
        s->x = word();
        s->y = word();
        if (!s->cadence || !s->frames || !s->segments || s->segments > KI_ATTRACT_STREAMS ||
            (s->id == 83 && s->frames != KI_ULTRA64_FRAMES)) {
            return 0;
        }
    }
    return getchar() == EOF && !ferror(stdin);
}
#else
#include "runtime/ending.h"

KiEndingSceneInfo ki_boss_scenes[6];
KiEndingSceneInfo ki_ending_scenes[KI_ENDING_SCENES];
unsigned ki_ending_lists[KI_ENDING_CHARACTERS][7];

int load_scene_data(void) {
    for (unsigned i = 0; i < KI_ENDING_MOVIE_CLIPS; ++i) {
        KiEndingSceneInfo *s = i < 6 ? &ki_boss_scenes[i] : &ki_ending_scenes[i - 6];
        s->id = word();
        s->asset = word();
        s->segments = word();
        s->frames = word();
        s->cadence = word();
        s->hold = word();
        s->x = word();
        s->y = word();
        s->x1 = word();
        s->y1 = word();
        s->clear = word();
        if (ki_ending_source_scene(s->id) != s || !s->cadence || !s->frames || !s->segments) {
            return 0;
        }
    }
    for (unsigned i = 0; i < KI_ENDING_CHARACTERS; ++i) {
        for (unsigned j = 0; j < 7; ++j) {
            ki_ending_lists[i][j] = word();
        }
        if (ki_ending_count(i) > 6) {
            return 0;
        }
        for (unsigned j = 0; j < ki_ending_count(i); ++j) {
            if (!ki_ending_scene(i, j)) {
                return 0;
            }
        }
    }
    return getchar() == EOF && !ferror(stdin);
}
#endif
