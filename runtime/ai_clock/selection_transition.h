#pragma once
#include "core/render/layered_projection.h"
#include "runtime/ai_clock/roof_raster.h"

/* The cold cabinet rotates a captured screen as one object after the
 * first credit, then as eight pieces on entry to selection. Only geometry
 * and motion affect timing. The captured colors are never needed. */
enum { KI_TRANSITION_RETRY = 0, KI_TRANSITION_TITLE = 2, KI_TRANSITION_SELECT = 3 };

static inline int32_t transition_word(const uint8_t *p) {
    return (int32_t)(p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24);
}

/* 21588 scales degrees to radians before the shared sine/cosine pair.
 * Negative angular motion is left unwrapped by 2132C. */
static inline unsigned transition_angles(int step, int pass, int *r) {
    int angle = step * pass;
    if (angle > 0) {
        angle %= 360;
    }
    float x = (float)angle / 180.f * 0x1.921fb6p1f;
    r[0] = (int)lrintf(ki_layered_source_cos(x) * 65536.f);
    r[1] = (int)lrintf(ki_layered_source_sin(x) * 65536.f);
    unsigned extra = 2 * (angle < 0);
    bool negative = angle < 0;
    x = fabsf(x);
    while (x > 0x1.921fb6p2f) {
        x -= 0x1.921fb6p2f;
        extra += 8;
    }
    if (x > 0x1.921fb6p1f) {
        x = 0x1.921fb6p2f - x;
        extra += 3;
        negative = !negative;
    }
    return extra + negative + 4 * (x > 0x1.921fb6p0f);
}

/* Fixed point Z, X, Y rotations with a truncation at each axis. */
static inline bool transition_project(KiShadedVertex *p, int x, int y, int z, const int *r,
                                      const int *pos) {
    if (x < -320 || x > 320 || y < -240 || y > 240 || z < -240 || z > 240) {
        return false;
    }
    int xx = (x * r[4] - y * r[5]) >> 16;
    int yy = (x * r[5] + y * r[4]) >> 16;
    y = ((yy * r[2] - z * r[3]) >> 16) + pos[1];
    int zz = (yy * r[3] + z * r[2]) >> 16;
    x = ((xx * r[0] - zz * r[1]) >> 16) + pos[0];
    z = ((xx * r[1] + zz * r[0]) >> 16) + pos[2];
    if (z < 32) {
        return false;
    }
    *p = (KiShadedVertex){160 + x * 160 / z, 120 - y * 160 / z, 0};
    return true;
}

typedef struct {
    int16_t xyz[9][3];
    uint8_t faces[14][4];
    const int16_t (*poses)[6];
} KiTitleShape;

/* Return elapsed cycles from 21048 through return, excluding service.
 * Pass is zero based. A zero result means the supplied scene or pass is
 * unsupported. A zero boundary means no supported group covers due. */
static inline unsigned ki_selection_transition_work(const uint8_t *ram, size_t size,
                                                    const int8_t (*pieces)[14],
                                                    const KiTitleShape *shape, unsigned mode,
                                                    unsigned pass, unsigned due,
                                                    unsigned *boundary) {
    bool retry = mode == KI_TRANSITION_RETRY;
    bool title = mode == KI_TRANSITION_TITLE || retry;
    if (boundary) {
        *boundary = 0;
    }
    if ((retry && (!shape || !shape->poses)) ||
        (!title && mode != KI_TRANSITION_SELECT) || pass >= (title ? 55u : 100u) ||
        (pieces && title) || (shape && !title) ||
        (!pieces && !shape && (!ram || size < 0x3bf84 || transition_word(ram + 0x3b920) != 8))) {
        return 0;
    }
    unsigned cost = retry ? 37 : title ? 43 : 30;
    unsigned objects = title ? 1 : 8;
    for (unsigned j = 0; j < objects; j++) {
        unsigned vertices = title ? 9 : 3, faces = title ? 14 : 2, src = 0, face = 0;
        int pos[3] = {0, 0, 170}, velocity[6] = {12, 0, 4, 0, 4, 4};
        if (pieces) {
            /* The extractor validates two opposite textured windings,
             * zero local depth and three XY pairs after the motion. */
            for (unsigned i = 0; i < 2; i++) {
                pos[i] = pieces[j][i];
            }
            for (unsigned i = 0; i < 6; i++) {
                velocity[i] = pieces[j][2 + i];
            }
        } else if (!shape) {
            unsigned offset =
                title ? 0x3b6c4 : transition_word(ram + 0x3b924 + 4 * j) - 0x88000000u;
            if (!title && offset != 0x3b944 + j * 176) {
                return 0;
            }
            const uint8_t *h = ram + offset;
            src = transition_word(h + 8) - 0x88000000u;
            face = transition_word(h + 12) - 0x88000000u;
            if ((unsigned)transition_word(h) != vertices ||
                (unsigned)transition_word(h + 4) != faces || src > 0x3bf84 - 12 * vertices ||
                face > 0x3bf84 - 44 * faces) {
                return 0;
            }
            if (!title) {
                for (unsigned i = 0; i < 2; i++) {
                    pos[i] = transition_word(h + 40 + 4 * i);
                    if (pos[i] < -160 || pos[i] > 160) {
                        return 0;
                    }
                }
                for (unsigned i = 0; i < 6; i++) {
                    velocity[i] = transition_word(ram + 0x3bec4 + j * 24 + 4 * i);
                    if (velocity[i] < -5 || velocity[i] > 5) {
                        return 0;
                    }
                }
            }
        }
        int r[6];
        unsigned wraps = 0;
        /* Fixed setup (406), 177 cycles per vertex, 218C0 prologue. */
        cost += 406 + 177 * vertices + 10;
        for (unsigned i = 0; i < 3; i++) {
            if (retry) {
                pos[i] = shape->poses[pass][i];
                cost += transition_angles(shape->poses[pass][i + 3], 1, r + 2 * i);
                continue;
            }
            pos[i] += velocity[i] * (int)pass;
            int step = velocity[3 + i];
            cost += transition_angles(step, (int)pass, r + 2 * i);
            if (step > 0 && (unsigned)step * pass % 360 + step >= 360) {
                wraps++;
            }
        }
        /* 21798 stores X before the vertical projection divide.
         * Each projected vertex takes 177 cycles. */
        if (retry && boundary) {
            for (unsigned i = 0; i < vertices; ++i) {
                unsigned store = cost - (vertices - 1 - i) * 177 - 145;
                if (due == store - 1) {
                    *boundary = store;
                }
            }
        }
        KiShadedVertex p[9];
        for (unsigned i = 0; i < vertices; i++) {
            int x, y, z;
            if (pieces) {
                x = pieces[j][8 + 2 * i];
                y = pieces[j][9 + 2 * i];
                z = 0;
            } else if (shape) {
                x = shape->xyz[i][0];
                y = shape->xyz[i][1];
                z = shape->xyz[i][2];
            } else {
                const uint8_t *v = ram + src + 12 * i;
                x = transition_word(v);
                y = transition_word(v + 4);
                z = transition_word(v + 8);
            }
            if (!transition_project(&p[i], x, y, z, r, pos)) {
                return 0;
            }
        }
        for (unsigned i = 0; i < faces; i++) {
            unsigned ia = 0, ib = i ? 2 : 1, ic = i ? 1 : 2, kind = ROOF_TEXTURE;
            if (shape) {
                ia = shape->faces[i][0];
                ib = shape->faces[i][1];
                ic = shape->faces[i][2];
                kind = shape->faces[i][3];
            } else if (!pieces) {
                const uint8_t *q = ram + face;
                ia = transition_word(q);
                ib = transition_word(q + 4);
                ic = transition_word(q + 8);
                kind = transition_word(q + 12);
            }
            if (ia >= vertices || ib >= vertices || ic >= vertices || kind > ROOF_TEXTURE) {
                return 0;
            }
            KiShadedVertex a = p[ia], b = p[ib], c = p[ic];
            face += kind ? 44 : 24;
            /* Negative winding faces the viewer. A culled face skips
             * material setup and the draw call. */
            if ((b.x - a.x) * (c.y - a.y) >= (b.y - a.y) * (c.x - a.x)) {
                cost += kind ? 48 : 46;
                continue;
            }
            cost += kind ? 61 : 51;
            KiRoofDeadline clock = {.due = due - cost};
            unsigned draw =
                roof_triangle_work(kind, a, b, c, boundary && due >= cost ? &clock : NULL);
            if (clock.end) {
                *boundary = cost + clock.end;
            }
            cost += draw + 5;
        }
        cost += (retry ? 63 : title ? 35 : 54) + wraps;
    }
    return cost + (title ? 6 * (pass == 54) : 4 + 2 * (pass == 99));
}

static inline unsigned ki_selection_transition(const uint8_t *ram, size_t size, unsigned mode,
                                               unsigned pass, unsigned due, unsigned *boundary) {
    return ki_selection_transition_work(ram, size, NULL, NULL, mode, pass, due, boundary);
}
