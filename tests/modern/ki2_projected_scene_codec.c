#include "platform/desktop/ki2/ki2_projected_scene_codec.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned guards;

static uint8_t *read_file(const char *path, size_t expected) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return NULL;
    }
    uint8_t *p = malloc(expected);
    if (!p || fread(p, 1, expected, f) != expected) {
        free(p);
        fclose(f);
        return NULL;
    }
    fclose(f);
    return p;
}

static void put32(uint8_t *p, uint32_t n) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(n >> (i * 8));
    }
}

static void rehash(uint8_t *p) {
    uint32_t h = 2166136261u;
    for (size_t i = 32; i < KI2_PROJECTED_SCENE_STATE_BYTES; ++i) {
        h = (h ^ p[i]) * 16777619u;
    }
    put32(p + 20, h);
}

static void rejects(Ki2ProjectedScene *s, const Ki2ProjectedAsset *a, const uint8_t *p,
                    size_t bytes) {
    Ki2ProjectedScene original = *s;
    assert(!ki2_projected_scene_load(s, a, p, bytes));
    assert(!memcmp(s, &original, sizeof *s));
    ++guards;
}

static void change(Ki2ProjectedScene *s, const Ki2ProjectedAsset *a, const uint8_t *good, size_t at,
                   uint32_t value, unsigned width, int repair) {
    uint8_t bad[KI2_PROJECTED_SCENE_STATE_BYTES];
    memcpy(bad, good, sizeof bad);
    assert(at + width <= sizeof bad);
    for (unsigned i = 0; i < width; ++i) {
        bad[at + i] = (uint8_t)(value >> (i * 8));
    }
    if (repair) {
        rehash(bad);
    }
    rejects(s, a, bad, sizeof bad);
}

static void equal_fields(const Ki2ProjectedScene *a, const Ki2ProjectedScene *b) {
    assert(!memcmp(a->rig.value, b->rig.value, sizeof a->rig.value));
    assert(!memcmp(a->actor_rig.value, b->actor_rig.value, sizeof a->actor_rig.value));
    assert(a->camera.x == b->camera.x && a->camera.y == b->camera.y && a->camera.z == b->camera.z);
    assert(a->camera.sine == b->camera.sine && a->camera.cosine == b->camera.cosine &&
           a->camera.yaw == b->camera.yaw && a->camera.pitch == b->camera.pitch);
    assert(a->backdrop.scroll_counter == b->backdrop.scroll_counter &&
           a->backdrop.target_x == b->backdrop.target_x &&
           a->backdrop.distance == b->backdrop.distance &&
           a->backdrop.movie_phase == b->backdrop.movie_phase);
    assert(!memcmp(a->objects.value, b->objects.value, sizeof a->objects.value));
    assert(a->objects.random == b->objects.random && a->objects.count == b->objects.count);
    assert(!memcmp(a->objects.flags, b->objects.flags, sizeof a->objects.flags));
    assert(!memcmp(a->target, b->target, sizeof a->target));
    assert(a->rotation == b->rotation && a->flip == b->flip && a->heading == b->heading &&
           a->angular_velocity == b->angular_velocity);
    assert(a->rotation_mod == b->rotation_mod && a->bob == b->bob && a->bob_phase == b->bob_phase);
    assert(a->entrance == b->entrance && a->initialized == b->initialized);
}

int main(int argc, char **argv) {
    assert(argc == 3);
    assert(ki2_projected_scene_state_size() == 7390 && ki2_projected_scene_state_size() < 8192);
    const unsigned slots[] = {6, 7, 8, 9, 10};
    unsigned cases = 0;
    for (unsigned sample = 0; sample < 5; ++sample) {
        unsigned slot = slots[sample];
        char path[4096];
        snprintf(path, sizeof path, "%s/stage%02u/cache.bin", argv[1], slot);
        uint8_t *b = read_file(path, 3808 * 512);
        Ki2ProjectedAsset *a = malloc(sizeof *a);
        assert(b && a && ki2_projected_open(a, b, 3808 * 512, slot));
        Ki2ProjectedScene source = {0}, loaded;
        memset(&loaded, 0xa5, sizeof loaded);
        const int32_t rig[13] = {-18157,  213952, 68608,  63488, 32000, 3968, -42,
                                 1966080, 524288, 524288, -17,   27,    45};
        memcpy(source.rig.value, rig, sizeof rig);
        memcpy(source.actor_rig.value, rig, sizeof rig);
        source.actor_rig.value[0] = -22222;
        source.actor_rig.value[4] = 12345;
        source.camera = (Ki2ProjectedCamera){-123456, 34567, 999999, -65536, 1, -3141, 3968};
        source.backdrop = (Ki2ProjectedBackdrop){-555, -12345, 63488, 79};
        memcpy(source.objects.value, a->object, a->object_count * sizeof a->object[0]);
        source.objects.count = a->object_count;
        for (unsigned i = a->object_count; i < KI2_PROJECTED_OBJECTS; ++i) {
            for (unsigned j = 0; j < 9; ++j) {
                source.objects.value[i][j] = 0x91827364u + i * 7919 + j * 104729;
            }
        }
        source.objects.random = 0xfedcba98u;
        for (unsigned i = 0; i < 256; ++i) {
            source.objects.flags[i] = (uint8_t)(i ^ 0x93);
        }
        source.target[0] = -23456;
        source.target[1] = 34567;
        source.target[2] = 0x7fffffff;
        source.rotation = -7654321;
        source.flip = 180;
        source.heading = 271;
        source.angular_velocity = -6882;
        source.rotation_mod = 411774;
        source.bob = -777;
        source.bob_phase = 4095;
        source.entrance = 253;
        source.initialized = 1;
        Ki2ProjectedScene original = source;
        uint8_t encoded[KI2_PROJECTED_SCENE_STATE_BYTES], again[KI2_PROJECTED_SCENE_STATE_BYTES],
            short_buffer[KI2_PROJECTED_SCENE_STATE_BYTES];
        memset(short_buffer, 0x5a, sizeof short_buffer);
        assert(!ki2_projected_scene_save(&source, a, short_buffer, sizeof short_buffer - 1));
        for (unsigned i = 0; i < sizeof short_buffer; ++i) {
            assert(short_buffer[i] == 0x5a);
        }
        ++guards;
        assert(ki2_projected_scene_save(&source, a, NULL, 0) == sizeof encoded);
        assert(ki2_projected_scene_save(&source, a, encoded, sizeof encoded) == sizeof encoded);
        assert(!memcmp(&source, &original, sizeof source));
        assert(encoded[32] == (uint8_t)source.rig.value[0] &&
               encoded[33] == (uint8_t)((uint32_t)source.rig.value[0] >> 8));
        assert(ki2_projected_scene_load(&loaded, a, encoded, sizeof encoded));
        equal_fields(&source, &loaded);
        assert(ki2_projected_scene_save(&loaded, a, again, sizeof again) == sizeof again &&
               !memcmp(encoded, again, sizeof again));
        assert(!memcmp(source.objects.value, loaded.objects.value, sizeof source.objects.value));
        assert(!memcmp(source.objects.flags, loaded.objects.flags, sizeof source.objects.flags));
        rejects(&loaded, a, encoded, sizeof encoded - 1);
        change(&loaded, a, encoded, 0, 0, 1, 0);
        change(&loaded, a, encoded, 4, 3, 4, 0);
        change(&loaded, a, encoded, 4, 1, 4, 0);
        change(&loaded, a, encoded, 8, sizeof encoded - 1, 4, 0);
        change(&loaded, a, encoded, 12, slot == 10 ? 6 : slot + 1, 4, 0);
        change(&loaded, a, encoded, 16, a->object_count + 1, 4, 0);
        change(&loaded, a, encoded, 24, 1, 4, 0);
        change(&loaded, a, encoded, 28, 1, 4, 0);
        change(&loaded, a, encoded, 174, encoded[174] ^ 1, 1,
               0);                                  /* Object corruption, hash unchanged. */
        change(&loaded, a, encoded, 172, 80, 2, 1); /* Movie phase, independently rehashed. */
        change(&loaded, a, encoded, 7090, a->object_count + 1, 4, 1); /* Owned count. */
        change(&loaded, a, encoded, 7366, 1, 4, 1);                   /* Flip must be0 or180. */
        change(&loaded, a, encoded, 7370, 360, 4, 1);                 /* Heading. */
        change(&loaded, a, encoded, 7378, 0xffffffffu, 4, 1);         /* Rotation normalization. */
        change(&loaded, a, encoded, 7386, 4096, 2, 1);
        change(&loaded, a, encoded, 7389, 0, 1, 1);
        Ki2ProjectedAsset altered = *a;
        altered.object_count = KI2_PROJECTED_OBJECTS + 1;
        rejects(&loaded, &altered, encoded, sizeof encoded);
        altered = *a;
        altered.object_count = a->object_count + 1;
        rejects(&loaded, &altered, encoded, sizeof encoded);
        Ki2ProjectedScene invalid = source;
        invalid.objects.count = a->object_count + 1;
        assert(!ki2_projected_scene_save(&invalid, a, again, sizeof again));
        ++guards;
        change(&loaded, a, encoded, 52, 83068, 4, 1);
        change(&loaded, a, encoded, 104, 0xffffffffu, 4, 1);
        Ki2ProjectedScene normal = source;
        normal.rig.value[5] = normal.actor_rig.value[5] = normal.camera.pitch = 0;
        assert(ki2_projected_scene_save(&normal, a, again, sizeof again) == sizeof again &&
               again[4] == 1);
        assert(ki2_projected_scene_load(&loaded, a, again, sizeof again));
        equal_fields(&normal, &loaded);
        Ki2ProjectedScene invalid_pitch = source;
        invalid_pitch.camera.pitch = 0;
        assert(!ki2_projected_scene_save(&invalid_pitch, a, again, sizeof again));
        ++guards;
        snprintf(path, sizeof path, "%s/source%u.state", argv[2], slot);
        FILE *f = fopen(path, "wb");
        assert(f && fwrite(encoded, 1, sizeof encoded, f) == sizeof encoded);
        assert(!fclose(f));
        ++cases;
        free(a);
        free(b);
    }
    printf("KI2_PROJECTED_CODEC cases=%u bytes=%u guards=%u full_objects=192 flags=256 "
           "roundtrip_exact=1\n",
           cases, KI2_PROJECTED_SCENE_STATE_BYTES, guards);
    return 0;
}
