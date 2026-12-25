#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "rooftop-clip-candidate.h"

static unsigned reference(DesertRooftopFloorVertex vertices[10], unsigned count, unsigned plane,
                          float focal, float ox, float oy) {
    DesertRooftopFloorVertex clipped[10];
    unsigned next = 0;
    DesertRooftopFloorVertex a = vertices[count - 1];
    float da = floor_distance(a, plane, focal, ox, oy);
    for (unsigned i = 0; i < count; ++i) {
        DesertRooftopFloorVertex b = vertices[i];
        float db = floor_distance(b, plane, focal, ox, oy);
        if ((da < 0) != (db < 0)) {
            float t = da / (da - db);
            clipped[next++] = (DesertRooftopFloorVertex){
                a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
                a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t};
        }
        if (db >= 0) {
            clipped[next++] = b;
        }
        a = b;
        da = db;
    }
    memcpy(vertices, clipped, next * sizeof *vertices);
    return next;
}

static uint32_t seed = 0x32141;

static float random_value(float range) {
    seed = seed * 1664525u + 1013904223u;
    return ((int)(seed >> 8) - 8388608) * (range / 8388608);
}

int main(void) {
    unsigned comparisons = 0;
    for (unsigned sample = 0; sample < 100000; ++sample) {
        float angle = random_value(3.14159f), c = cosf(angle), s = sinf(angle);
        float cx = random_value(20), cy = random_value(20), cz = random_value(20);
        float w = fabsf(random_value(10)), h = fabsf(random_value(10));
        float focal = 200 + random_value(150), ox = 160 + random_value(160),
              oy = 128 + random_value(128);
        DesertRooftopFloorVertex a[10], b[10];
        for (unsigned i = 0; i < 4; ++i) {
            float x = i == 1 || i == 2 ? w : -w, y = i < 2 ? h : -h;
            a[i] = (DesertRooftopFloorVertex){cx + x * c, cy + y, cz + x * s,
                                              i == 1 || i == 2 ? 32 : 0, i < 2 ? 0 : 32};
        }
        memcpy(b, a, sizeof a);
        unsigned count = 4;
        for (unsigned plane = 0; plane < 5 && count; ++plane) {
            unsigned expected = reference(a, count, plane, focal, ox, oy);
            unsigned actual = desert_rooftop_clip_plane(b, count, plane, focal, ox, oy);
            assert(expected == actual);
            assert(!memcmp(a, b, actual * sizeof *a));
            count = actual;
            ++comparisons;
        }
    }
    printf("ROOFTOP_CLIP_PASS quads=100000 planes=%u exact_vertices=1\n", comparisons);
}
