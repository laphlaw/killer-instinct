#include "ki2_projected_stage.h"
#include "core/render/layered_projection.h"
#include "ki2_stages.h"
#include <limits.h>
#include <string.h>

#define BASE UINT32_C(0x88618000)

static int range(const Ki2ProjectedAsset *a, uint32_t at, size_t n) {
    return at >= BASE && (size_t)(at - BASE) <= a->bytes && n <= a->bytes - (size_t)(at - BASE);
}

static unsigned u16(const Ki2ProjectedAsset *a, uint32_t at) {
    const uint8_t *p = a->bundle + (at - BASE);
    return p[0] | (unsigned)p[1] << 8;
}

static uint32_t u32(const Ki2ProjectedAsset *a, uint32_t at) {
    return u16(a, at) | (uint32_t)u16(a, at + 2) << 16;
}

static int32_t signed32(uint32_t v) {
    int32_t s;
    memcpy(&s, &v, 4);
    return s;
}

static int64_t signed64(uint64_t v) {
    int64_t s;
    memcpy(&s, &v, 8);
    return s;
}

static int32_t sub32(int32_t a, int32_t b) {
    return signed32((uint32_t)a - (uint32_t)b);
}

static int64_t mul64(int64_t a, int64_t b) {
    return signed64((uint64_t)a * (uint64_t)b);
}

static int64_t add64(int64_t a, int64_t b) {
    return signed64((uint64_t)a + (uint64_t)b);
}

static int64_t sub64(int64_t a, int64_t b) {
    return signed64((uint64_t)a - (uint64_t)b);
}

static int vertex_end(const Ki2ProjectedAsset *a, unsigned edge, unsigned reverse, unsigned end) {
    return a->edge[edge].vertex[reverse ? (end ^ 1u) : end];
}

static void plane(Ki2ProjectedAsset *a, Ki2ProjectedPolygon *p) {
    /* Source1e5c8 takes the first oriented edge and second edge's far end. */
    if (p->count < 2) {
        return;
    }
    const int32_t *x = a->vertex[vertex_end(a, p->edge[0], p->orientation[0], 0)].coordinate;
    const int32_t *y = a->vertex[vertex_end(a, p->edge[0], p->orientation[0], 1)].coordinate;
    const int32_t *z = a->vertex[vertex_end(a, p->edge[1], p->orientation[1], 1)].coordinate;
    for (unsigned i = 0; i < 3; ++i) {
        unsigned j = (i + 1) % 3, k = (i + 2) % 3;
        p->plane[i] = add64(add64(mul64(x[j], sub32(y[k], z[k])), mul64(y[j], sub32(z[k], x[k]))),
                            mul64(z[j], sub32(x[k], y[k])));
    }
    p->plane[3] = sub64(0, add64(add64(mul64(p->plane[0], x[0]), mul64(p->plane[1], x[1])),
                                 mul64(p->plane[2], x[2])));
}

int ki2_projected_open(Ki2ProjectedAsset *out, const uint8_t *data, size_t bytes, unsigned source) {
    if (!out || !data || bytes != 3808u * 512u || source < KI2_STAGE_DUNGEON ||
        source > KI2_STAGE_DOCK) {
        return 0;
    }
    /* A rejected parse must not be consumed; source bundle remains immutable. */
    memset(out, 0, sizeof *out);
    out->bundle = data;
    out->bytes = bytes;
    out->source_id = source;
    for (unsigned i = 0; i < 7; ++i) {
        out->roots[i] = u32(out, BASE + i * 4);
        if (!range(out, out->roots[i], 4)) {
            return 0;
        }
    }
    if (out->roots[0] != BASE + 28) {
        return 0;
    }
    unsigned nv = u32(out, out->roots[0]), ne = u16(out, out->roots[1]),
             np = u16(out, out->roots[2]);
    if (!nv || nv > KI2_PROJECTED_VERTICES || !ne || ne > KI2_PROJECTED_EDGES || !np ||
        np > KI2_PROJECTED_POLYGONS) {
        return 0;
    }
    if (out->roots[0] + 4 + nv * 12 != out->roots[1] ||
        out->roots[1] + 2 + ne * 4 != out->roots[2]) {
        return 0;
    }
    out->vertex_count = nv;
    out->edge_count = ne;
    out->polygon_count = np;
    for (unsigned i = 0; i < nv; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            out->vertex[i].coordinate[j] = signed32(u32(out, out->roots[0] + 4 + i * 12 + j * 4));
        }
    }
    for (unsigned i = 0; i < ne; ++i) {
        for (unsigned j = 0; j < 2; ++j) {
            unsigned v = u16(out, out->roots[1] + 2 + i * 4 + j * 2);
            if (v >= nv) {
                return 0;
            }
            out->edge[i].vertex[j] = v;
        }
    }
    uint32_t at = out->roots[2] + 2;
    for (unsigned i = 0; i < np; ++i) {
        Ki2ProjectedPolygon *p = &out->polygon[i];
        if (!range(out, at, 2)) {
            return 0;
        }
        unsigned n = u16(out, at);
        at += 2;
        if (!n || n > KI2_PROJECTED_POLYGON_EDGES || !range(out, at, n * 4 + 8)) {
            return 0;
        }
        p->count = n;
        for (unsigned j = 0; j < n; ++j) {
            unsigned e = u16(out, at);
            at += 2;
            if (e >= ne) {
                return 0;
            }
            p->edge[j] = e;
        }
        for (unsigned j = 0; j < n; ++j) {
            unsigned f = u16(out, at);
            at += 2;
            if (f > 1) {
                return 0;
            }
            p->orientation[j] = f;
        }
        unsigned kind = u16(out, at);
        if (kind > 2) {
            return 0;
        }
        unsigned fields = kind ? 6 : 4;
        if (!range(out, at, fields * 2)) {
            return 0;
        }
        for (unsigned j = 0; j < fields; ++j) {
            p->descriptor[j] = (int16_t)u16(out, at);
            at += 2;
        }
        p->object_command = 255;
        plane(out, p);
    }
    if (at != out->roots[3] || out->roots[4] < at + np * 8 || out->roots[4] - (at + np * 8) > 3) {
        return 0;
    }
    for (unsigned i = 0; i < np; ++i) {
        Ki2ProjectedBsp *b = &out->bsp[i];
        b->polygon = u16(out, at);
        at += 2;
        if (b->polygon >= np) {
            return 0;
        }
        for (unsigned j = 0; j < 3; ++j) {
            unsigned child = u16(out, at);
            at += 2;
            if (child != 65535 && child >= np) {
                return 0;
            }
            b->child[j] = child;
        }
    }
    if (!range(out, out->roots[4], 32)) {
        return 0;
    }
    for (unsigned i = 0; i < 8; ++i) {
        out->settings[i] = u32(out, out->roots[4] + i * 4);
    }
    if (out->settings[4] > 4 || out->roots[5] != out->roots[4] + 32) {
        return 0;
    }
    at = out->roots[5];
    while (range(out, at, 8) && u32(out, at) != UINT32_MAX) {
        if (out->command_count == KI2_PROJECTED_COMMANDS) {
            return 0;
        }
        unsigned index = out->command_count++;
        Ki2ProjectedCommand *c = &out->command[index];
        const uint8_t *p = data + (at - BASE);
        c->count = p[0];
        c->owner = p[1];
        if (!c->count || c->count > 6) {
            return 0;
        }
        for (unsigned j = 0; j < 6; ++j) {
            c->object[j] = p[j + 2];
        }
        for (unsigned j = 0; j < c->count; ++j) {
            unsigned count = (unsigned)c->object[j] + 1;
            if (count > out->object_count) {
                out->object_count = count;
            }
        }
        if (c->owner >= 253) {
            unsigned pass = 255 - c->owner;
            if (out->pass_count[pass] == KI2_PROJECTED_COMMANDS) {
                return 0;
            }
            out->pass[pass][out->pass_count[pass]++] = index;
        } else {
            if (!c->owner || c->owner > np) {
                return 0;
            }
            out->polygon[c->owner - 1].object_command = index;
        }
        at += 8;
    }
    if (!range(out, at, 4) || u32(out, at) != UINT32_MAX || at + 4 != out->roots[6] ||
        out->object_count > KI2_PROJECTED_OBJECTS ||
        !range(out, out->roots[6], out->object_count * 36)) {
        return 0;
    }
    for (unsigned i = 0; i < out->object_count; ++i) {
        for (unsigned j = 0; j < 9; ++j) {
            out->object[i][j] = u32(out, out->roots[6] + i * 36 + j * 4);
        }
    }
    return 1;
}

int ki2_projected_project(const Ki2ProjectedAsset *a, const Ki2ProjectedCamera *c,
                          Ki2ProjectedPoint out[KI2_PROJECTED_VERTICES]) {
    if (!a || !a->bundle || !c || !out || !a->vertex_count ||
        a->vertex_count > KI2_PROJECTED_VERTICES) {
        return 0;
    }
    for (unsigned i = 0; i < a->vertex_count; ++i) {
        const int32_t *v = a->vertex[i].coordinate;
        Ki2ProjectedPoint *p = &out[i];
        int32_t x = sub32(v[0], c->x), y = sub32(v[1], c->y), z = sub32(v[2], c->z);
        p->x = add64(mul64(z, c->sine), mul64(x, c->cosine));
        p->y = signed64((uint64_t)(int64_t)y << 16);
        p->z = sub64(mul64(z, c->cosine), mul64(x, c->sine));
        if (c->pitch) {
            float angle = (float)c->pitch / 65536.0f;
            double cs = ki_layered_source_cos(angle), sn = ki_layered_source_sin(angle);
            int64_t old = p->y;
            p->y = (int64_t)llrint(p->y * cs + p->z * sn);
            p->z = (int64_t)llrint(p->z * cs - old * sn);
        }
        p->behind = p->z < 65536;
        p->screen_x = p->screen_y = 0;
        if (!p->behind) {
            int64_t xx = mul64(p->x, 240), yy = mul64(p->y, 240);
            if ((xx == INT64_MIN || yy == INT64_MIN) && p->z == -1) {
                return 0;
            }
            p->screen_x = signed32((uint32_t)(xx / p->z) + 160u);
            p->screen_y = signed32(120u - (uint32_t)(yy / p->z));
        }
    }
    return 1;
}

static int64_t div64(int64_t a, int64_t b) {
    return !b ? 0 : (a == INT64_MIN && b == -1) ? INT64_MIN : a / b;
}

static int64_t shift16(int64_t a) {
    return signed64((uint64_t)a << 16);
}

static void project_point(Ki2ProjectedPoint *p) {
    p->behind = p->z < 65536;
    p->screen_x = p->screen_y = 0;
    if (!p->behind) {
        p->screen_x = signed32((uint32_t)div64(mul64(p->x, 240), p->z) + 160);
        p->screen_y = signed32(120 - (uint32_t)div64(mul64(p->y, 240), p->z));
    }
}

static unsigned clipflags(int32_t value, int32_t maximum) {
    return (value < 0) | ((value > maximum) << 1);
}

static void edge_viewport(Ki2ProjectedEdgeState *e, const Ki2ProjectedPoint *a,
                          const Ki2ProjectedPoint *b) {
    if (e->status < 0) {
        e->status = -1;
        return;
    }
    int32_t x0 = a->screen_x, y0 = a->screen_y, x1 = b->screen_x, y1 = b->screen_y;
    if (y0 == y1) {
        e->status = -2;
        return;
    }
    int32_t span = sub32(y1, y0);
    if (span < 0) {
        span = sub32(0, span);
    }
    int32_t slope = signed32((uint32_t)div64(shift16(sub32(x1, x0)), span));
    unsigned f0 = clipflags(y0, 239), f1 = clipflags(y1, 239), flags = f0 | f1;
    if (flags) {
        if (f0 & f1) {
            e->status = -1;
            return;
        }
        if (flags & 1) {
            int32_t d = signed32((uint32_t)(mul64(y0, slope) >> 16));
            if (f0 & 1) {
                y0 = 0;
                x0 = sub32(x0, d);
            } else {
                y1 = 0;
                x1 = signed32((uint32_t)x0 + (uint32_t)d);
            }
        }
        if (flags & 2) {
            int32_t d = signed32((uint32_t)(mul64(sub32(239, y0), slope) >> 16));
            if (f0 & 2) {
                y0 = 239;
                x0 = sub32(x0, d);
            } else {
                y1 = 239;
                x1 = signed32((uint32_t)x0 + (uint32_t)d);
            }
        }
    }
    e->original_y0 = (int16_t)y0;
    e->original_y1 = (int16_t)y1;
    f0 = clipflags(x0, 319);
    f1 = clipflags(x1, 319);
    flags = f0 | f1;
    if (flags) {
        if (f0 & f1) {
            e->status = 1;
            e->x0 = e->x1 = x0 > 0 ? 320 : 0;
            return;
        }
        int32_t width = sub32(x1, x0);
        if (width < 0) {
            width = sub32(0, width);
        }
        int64_t dy = div64(shift16(sub32(y1, y0)), width);
        if (flags & 1) {
            int32_t d = signed32((uint32_t)(mul64(x0, dy) >> 16));
            if (f0 & 1) {
                x0 = 0;
                y0 = sub32(y0, d);
            } else {
                x1 = 0;
                y1 = signed32((uint32_t)y0 + (uint32_t)d);
            }
        }
        if (flags & 2) {
            int32_t d = signed32((uint32_t)(mul64(sub32(319, x0), dy) >> 16));
            if (f0 & 2) {
                x0 = 319;
                y0 = sub32(y0, d);
            } else {
                x1 = 319;
                y1 = signed32((uint32_t)y0 + (uint32_t)d);
            }
        }
        span = sub32(y1, y0);
        if (span < 0) {
            span = sub32(0, span);
        }
        slope = signed32((uint32_t)div64(shift16(sub32(x1, x0)), span));
    }
    e->slope = slope;
    if (y0 != y1) {
        e->status = 0;
        e->x0 = (int16_t)x0;
        e->y0 = (int16_t)y0;
        e->x1 = (int16_t)x1;
        e->y1 = (int16_t)y1;
        return;
    }
    if (e->original_y0 == e->original_y1) {
        e->status = -1;
        return;
    }
    e->status = 1;
    if (x1 < x0) {
        int32_t swap = x0;
        x0 = x1;
        x1 = swap;
    }
    if (x0 == 0) {
        e->x0 = 0;
    } else if (x1 == 319) {
        e->x0 = 319;
    } else {
        e->status = -1;
    }
}

int ki2_projected_prepare(const Ki2ProjectedAsset *a, const Ki2ProjectedCamera *c,
                          Ki2ProjectedGeometry *g) {
    if (!a || !c || !g) {
        return 0;
    }
    memset(g, 0, sizeof *g);
    if (!ki2_projected_project(a, c, g->point)) {
        return 0;
    }
    g->point_count = a->vertex_count;
    for (unsigned i = 0; i < a->edge_count; ++i) {
        Ki2ProjectedEdgeState *e = &g->edge[i];
        e->point[0] = a->edge[i].vertex[0];
        e->point[1] = a->edge[i].vertex[1];
        const Ki2ProjectedPoint *p = &g->point[e->point[0]], *q = &g->point[e->point[1]];
        if (p->behind && q->behind) {
            e->status = e->near_status = -1;
        } else if (p->behind || q->behind) {
            unsigned front = p->behind ? 1 : 0, back = front ^ 1;
            p = &g->point[e->point[front]];
            q = &g->point[e->point[back]];
            if (g->point_count >= KI2_PROJECTED_VERTICES + KI2_PROJECTED_EDGES) {
                return 0;
            }
            unsigned index = g->point_count++;
            Ki2ProjectedPoint *clipped = &g->point[index];
            int64_t denominator = sub64(p->z, q->z), delta = sub64(p->z, 65536);
            clipped->x =
                add64(p->x, mul64(div64(shift16(sub64(q->x, p->x)), denominator), delta) >> 16);
            clipped->y =
                add64(p->y, mul64(div64(shift16(sub64(q->y, p->y)), denominator), delta) >> 16);
            clipped->z = 65536;
            project_point(clipped);
            e->point[back] = index;
            e->status = e->near_status = 1;
        }
        edge_viewport(e, &g->point[e->point[0]], &g->point[e->point[1]]);
    }
    return 1;
}

static void extend(Ki2ProjectedBoundary *b, int first, int last) {
    if (b->minimum_y >= first) {
        b->minimum_y = (int16_t)first;
    }
    if (b->maximum_y <= last) {
        b->maximum_y = (int16_t)last;
    }
}

static int edge_spans(Ki2ProjectedSpans *out, const Ki2ProjectedEdgeState *e, unsigned reverse) {
    if (e->status < 0) {
        return 1;
    }
    unsigned side = reverse;
    int start, end, first, last, x0, x1;
    int32_t slope;
    if (!e->status) {
        if (e->y0 < e->y1) {
            start = e->y0;
            end = e->y1;
            x0 = e->x0;
            x1 = e->x1;
            first = e->original_y0;
            last = e->original_y1;
            slope = e->slope;
        } else {
            side ^= 1;
            start = e->y1;
            end = e->y0;
            x0 = e->x1;
            x1 = e->x0;
            first = e->original_y1;
            last = e->original_y0;
            slope = sub32(0, e->slope);
        }
        if (start < first) {
            first = start;
        }
        if (last < end) {
            last = end;
        }
        int low = x0 < x1 ? x0 : x1, high = x0 < x1 ? x1 : x0;
        if (out->minimum_x >= low) {
            out->minimum_x = (int16_t)low;
        }
        if (out->maximum_x <= high) {
            out->maximum_x = (int16_t)high;
        }
        if (first < 0 || last >= 240 || start < first || end > last) {
            return 0;
        }
        Ki2ProjectedBoundary *b = &out->side[side];
        extend(b, first, last);
        for (int y = first; y < start; ++y) {
            b->x[y] = (int16_t)x0;
        }
        int32_t x = signed32((uint32_t)x0 << 16);
        for (int y = start; y <= end; ++y) {
            b->x[y] = (int16_t)(x >> 16);
            x = signed32((uint32_t)x + (uint32_t)slope);
        }
        /* Source1d76c increments the declared tail before looping, so its
         * padding writes one row beyond that edge's header. A later edge can
         * expose this retained row inside the polygon's combined range. */
        if (end != last) {
            for (int y = end + 1; y <= last + 1 && y < 240; ++y) {
                b->x[y] = (int16_t)x1;
            }
        }
    } else {
        first = e->original_y0;
        last = e->original_y1;
        if (first >= last) {
            int swap = first;
            first = last;
            last = swap;
            side ^= 1;
        }
        if (first < 0 || last >= 240) {
            return 0;
        }
        x0 = e->x0;
        if (out->minimum_x >= x0) {
            out->minimum_x = (int16_t)x0;
        }
        if (out->maximum_x <= x0) {
            out->maximum_x = (int16_t)x0;
        }
        Ki2ProjectedBoundary *b = &out->side[side];
        extend(b, first, last);
        /* The increment precedes the branch, whose delay store is at-2.
         * Consequently the original includes both first and last rows. */
        for (int y = first; y <= last; ++y) {
            b->x[y] = (int16_t)x0;
        }
    }
    return 1;
}

int ki2_projected_spans_continue(const Ki2ProjectedAsset *a, const Ki2ProjectedGeometry *g,
                                 unsigned index, Ki2ProjectedSpans *out) {
    if (!a || !g || !out || index >= a->polygon_count) {
        return 0;
    }
    out->minimum_x = 319;
    out->maximum_x = 0;
    out->active_edges = out->visible_edges = 0;
    out->side[0].minimum_y = 239;
    out->side[1].minimum_y = 239;
    out->side[0].maximum_y = out->side[1].maximum_y = 0;
    const Ki2ProjectedPolygon *p = &a->polygon[index];
    for (unsigned i = 0; i < p->count; ++i) {
        const Ki2ProjectedEdgeState *e = &g->edge[p->edge[i]];
        if (e->status >= 0) {
            ++out->visible_edges;
        }
        if (e->status == 0) {
            ++out->active_edges;
        }
        if (!edge_spans(out, e, p->orientation[i])) {
            return 0;
        }
    }
    return 1;
}

int ki2_projected_spans(const Ki2ProjectedAsset *a, const Ki2ProjectedGeometry *g, unsigned index,
                        Ki2ProjectedSpans *out) {
    if (!out) {
        return 0;
    }
    memset(out, 0, sizeof *out);
    return ki2_projected_spans_continue(a, g, index, out);
}

static void joined_spans(Ki2ProjectedSpans *s) {
    if (!s->active_edges) {
        return;
    }
    Ki2ProjectedBoundary *l = &s->side[0], *r = &s->side[1];
    if (l->minimum_y < r->minimum_y) {
        for (int y = l->minimum_y; y < r->minimum_y; ++y) {
            r->x[y] = 319;
        }
        r->minimum_y = l->minimum_y;
        s->maximum_x = 319;
    } else if (r->minimum_y < l->minimum_y) {
        for (int y = r->minimum_y; y < l->minimum_y; ++y) {
            l->x[y] = 0;
        }
        l->minimum_y = r->minimum_y;
        s->minimum_x = 0;
    }
    if (l->maximum_y > r->maximum_y) {
        for (int y = r->maximum_y + 1; y <= l->maximum_y; ++y) {
            r->x[y] = 319;
        }
        r->maximum_y = l->maximum_y;
        s->maximum_x = 319;
    } else if (r->maximum_y > l->maximum_y) {
        for (int y = l->maximum_y + 1; y <= r->maximum_y; ++y) {
            l->x[y] = 0;
        }
        l->maximum_y = r->maximum_y;
        s->minimum_x = 0;
    }
}

/* Inclusive material spans can produce(row239,col320). AA may consume it
 * in this composition or when the same framebuffer is reused. An unknown
 * retained word stays invalid; never invent one or clamp the read. */
typedef Ki2ProjectedFrameGuard FrameGuard;

static void material_store(uint16_t *pixels, unsigned index, uint16_t color, FrameGuard *guard) {
    if (index < 76800) {
        pixels[index] = color;
    } else if (index == 76800 && guard) {
        guard->following = color;
        guard->valid = 1;
    }
}

static int solid_guarded(uint16_t *pixels, const Ki2ProjectedSpans *source, uint16_t color,
                         FrameGuard *guard) {
    if (!pixels || !source) {
        return 0;
    }
    Ki2ProjectedSpans s = *source;
    joined_spans(&s);
    const Ki2ProjectedBoundary *l = &s.side[0], *r = &s.side[1];
    if (l->minimum_y != r->minimum_y || l->maximum_y != r->maximum_y ||
        l->minimum_y >= l->maximum_y) {
        return 1;
    }
    color &= 0x7fff;
    for (int y = l->minimum_y; y <= l->maximum_y; ++y) {
        int first = l->x[y], last = r->x[y];
        if (y < 0 || y >= 240) {
            return 0;
        }
        for (int x = first; x <= last; ++x) {
            unsigned index = (unsigned)y * 320 + (unsigned)x;
            material_store(pixels, index, color, guard);
        }
    }
    return 1;
}

int ki2_projected_floor_table(Ki2ProjectedFloorTable *out, const Ki2ProjectedCamera *c,
                              int32_t height, int64_t carry, int64_t *next_carry) {
    if (!out || !c || !next_carry) {
        return 0;
    }
    out->height = height;
    if (c->pitch) {
        *next_carry = carry;
        return 1;
    }
    const int64_t unit = INT64_C(1) << 48;
    int64_t numerator = mul64(240, shift16(sub32(height, c->y)));
    int64_t first = div64(numerator, -1), last = div64(numerator, -120);
    if (!first || !last) {
        return 0;
    }
    int64_t inverse = div64(unit, first), delta = div64(sub64(div64(unit, last), inverse), 119);
    int32_t previous = signed32((uint32_t)(carry >> 15) + 256);
    int64_t horizontal = 0;
    for (unsigned row = 0; row < 119; ++row) {
        if (!inverse) {
            return 0;
        }
        int64_t depth = div64(unit, inverse);
        inverse = add64(inverse, delta);
        int32_t level = signed32((uint32_t)(depth >> 15));
        int32_t distance = signed32((uint32_t)sub32(previous, level) * 3u) >> 1;
        previous = level;
        unsigned mip = 0;
        int32_t threshold = 8;
        while (threshold < distance && mip < 9) {
            ++mip;
            threshold = signed32((uint32_t)threshold << 1);
        }
        int64_t step = div64(depth, 240);
        horizontal = sub64(0, mul64(step, 160));
        Ki2ProjectedFloorRow *p = &out->row[row];
        p->x = signed32((
            uint32_t)(sub64(mul64(depth, c->sine) >> 16, mul64(horizontal, c->cosine) >> 16) >> 2));
        p->z = signed32((
            uint32_t)(add64(mul64(depth, c->cosine) >> 16, mul64(horizontal, c->sine) >> 16) >> 2));
        p->dx = signed32((uint32_t)sub64(0, mul64(step, c->cosine) >> 16));
        p->dz = signed32((uint32_t)(mul64(step, c->sine) >> 16));
        p->mip = mip;
    }
    *next_carry = horizontal;
    return 1;
}

/* Additional view for KI1-height Ultra launches on KI2 geometry. The source
 * yaw-only scanline tables cannot represent a pitched horizon. Intersect the
 * same material planes with camera rays, using the original texture banks and
 * descriptor UV basis. Ordinary views retain their source integer raster. */
static int pitched_material(uint16_t *pixels, const Ki2ProjectedAsset *a,
                            const Ki2ProjectedCamera *c, unsigned index,
                            const Ki2ProjectedSpans *source, int32_t height) {
    const Ki2ProjectedPolygon *p = &a->polygon[index];
    Ki2ProjectedSpans spans = *source;
    joined_spans(&spans);
    const Ki2ProjectedBoundary *l = &spans.side[0], *r = &spans.side[1];
    if (l->minimum_y != r->minimum_y || l->maximum_y != r->maximum_y ||
        l->minimum_y > l->maximum_y) {
        return 1;
    }
    uint32_t pointer = BASE + 0x8000 + (unsigned)p->descriptor[1] * 4;
    if (!range(a, pointer, 4)) {
        return 0;
    }
    uint32_t texture = u32(a, pointer);
    if (!range(a, texture, 4)) {
        return 0;
    }
    unsigned exponent = u16(a, texture);
    if (p->descriptor[0] == 1 && (exponent < 1 || exponent > 10)) {
        return 0;
    }
    float angle = (float)c->pitch / 65536.0f;
    double cs = ki_layered_source_cos(angle), sn = ki_layered_source_sin(angle);
    double cy = (double)c->cosine / 65536, sy = (double)c->sine / 65536;
    unsigned anchor = vertex_end(a, p->edge[0], p->orientation[0], 0);
    const int32_t *v = a->vertex[anchor].coordinate;
    int top = v[1];
    for (unsigned i = 0; i < p->count; ++i) {
        int y = a->vertex[vertex_end(a, p->edge[i], p->orientation[i], 0)].coordinate[1];
        if (y > top) {
            top = y;
        }
    }
    for (int y = l->minimum_y < 0 ? 0 : l->minimum_y; y <= l->maximum_y && y < 240; ++y) {
        double rv = (120.0 - y) / 240.0, dy = rv * cs - sn, rz = rv * sn + cs;
        for (int x = l->x[y] < 0 ? 0 : l->x[y]; x <= r->x[y] && x < 320; ++x) {
            double u = (x - 160.0) / 240.0, dx = u * cy - rz * sy, dz = rz * cy + u * sy, t;
            if (p->descriptor[0] == 1) {
                if (fabs(dy) < 1e-12) {
                    continue;
                }
                t = (height - (double)c->y) / dy;
            } else {
                double den = p->plane[0] * dx + p->plane[1] * dy + p->plane[2] * dz;
                if (fabs(den) < 1e-12) {
                    continue;
                }
                t = -(p->plane[0] * (double)c->x + p->plane[1] * (double)c->y +
                      p->plane[2] * (double)c->z + p->plane[3]) /
                    den;
            }
            if (t <= 0 || !isfinite(t)) {
                continue;
            }
            double wx = c->x + t * dx, wy = c->y + t * dy, wz = c->z + t * dz;
            int64_t uq, vq;
            unsigned mip = 0, mask_x, mask_z, shift_x, shift_z;
            uint32_t level;
            if (p->descriptor[0] == 1) {
                /* Source floor lattice is two world units per texel at mip0. */
                double footprint = t / 240.0;
                while (mip + 1 < exponent && footprint > 2.0) {
                    ++mip;
                    footprint *= 0.5;
                }
                double fu = -wx - p->descriptor[4], fv = wz + p->descriptor[5];
                if (p->descriptor[2] & 1) {
                    double z = fu;
                    fu = -fv;
                    fv = z;
                }
                if (p->descriptor[2] & 2) {
                    fu = -fu;
                    fv = -fv;
                }
                if (fabs(fu) > 1e10 || fabs(fv) > 1e10) {
                    return 0;
                }
                uq = (int64_t)llrint(fu * 65536);
                vq = (int64_t)llrint(fv * 65536);
                unsigned mask = (1u << (exponent - 1 - mip)) - 1;
                mask_x = mask << 1;
                mask_z = mask << (exponent - mip);
                shift_x = mip + 15;
                shift_z = 2 * mip - exponent + 16;
            } else {
                double map = p->plane[2] ? (wx - v[0]) * 32.0 / -p->plane[2]
                                         : (wz - v[2]) * 32.0 / p->plane[0];
                double fu = map * (uint16_t)p->descriptor[3] + p->descriptor[4],
                       fv = (top - wy) * 76800.0;
                if (p->descriptor[2]) {
                    fv = -fv;
                }
                if (!isfinite(fu) || fabs(fu) > 1e10 || fabs(fv) > 1e18) {
                    return 0;
                }
                uq = (int64_t)llrint(fu * 65536);
                vq = (int64_t)llrint(fv);
                mask_x = 0x7e;
                mask_z = 0x1f80;
                shift_x = 15;
                shift_z = 9;
            }
            if (!range(a, texture + 2 + mip * 2, 2)) {
                return 0;
            }
            level = texture + u16(a, texture + 2 + mip * 2);
            uint32_t at =
                level + ((uint32_t)(uq >> shift_x) & mask_x) + ((uint32_t)(vq >> shift_z) & mask_z);
            if (!range(a, at, 2)) {
                return 0;
            }
            pixels[y * 320 + x] = (uint16_t)u16(a, at);
        }
    }
    return 1;
}

static int floor_guarded(uint16_t *pixels, const Ki2ProjectedAsset *a, const Ki2ProjectedCamera *c,
                         unsigned index, const Ki2ProjectedSpans *source,
                         const Ki2ProjectedFloorTable *table, FrameGuard *guard) {
    if (!pixels || !a || !c || !source || !table || index >= a->polygon_count) {
        return 0;
    }
    const Ki2ProjectedPolygon *p = &a->polygon[index];
    if (p->descriptor[0] != 1 || p->descriptor[1] < 0) {
        return 0;
    }
    uint32_t pointer = BASE + 0x8000 + (unsigned)p->descriptor[1] * 4;
    if (!range(a, pointer, 4)) {
        return 0;
    }
    uint32_t texture = u32(a, pointer);
    if (!range(a, texture, 4)) {
        return 0;
    }
    unsigned exponent = u16(a, texture);
    if (exponent < 1 || exponent > 10) {
        return 0;
    }
    if (c->pitch) {
        return pitched_material(pixels, a, c, index, source, table->height);
    }
    Ki2ProjectedSpans spans = *source;
    joined_spans(&spans);
    const Ki2ProjectedBoundary *l = &spans.side[0], *r = &spans.side[1];
    if (l->minimum_y != r->minimum_y || l->maximum_y != r->maximum_y ||
        l->minimum_y >= l->maximum_y || l->minimum_y < 121) {
        return 1;
    }
    int64_t origin_x = shift16(signed32((uint32_t)c->x + (uint32_t)(int32_t)p->descriptor[4]));
    int64_t origin_z = shift16(signed32((uint32_t)c->z + (uint32_t)(int32_t)p->descriptor[5]));
    for (int y = l->minimum_y; y <= l->maximum_y; ++y) {
        if (y >= 240) {
            return 0;
        }
        const Ki2ProjectedFloorRow *f = &table->row[y - 121];
        int64_t dx = f->dx, dz = f->dz;
        int64_t x = sub64(add64((int64_t)f->x * 4, mul64(l->x[y], dx)), origin_x);
        int64_t z = add64(add64((int64_t)f->z * 4, mul64(l->x[y], dz)), origin_z);
        if (p->descriptor[2] & 1) {
            int64_t swap = x;
            x = sub64(0, z);
            z = swap;
            swap = dx;
            dx = sub64(0, dz);
            dz = swap;
        }
        if (p->descriptor[2] & 2) {
            x = sub64(0, x);
            dx = sub64(0, dx);
            z = sub64(0, z);
            dz = sub64(0, dz);
        }
        unsigned mip = f->mip;
        if (mip >= exponent) {
            mip = exponent - 1;
        }
        unsigned mask = (1u << (exponent - 1 - mip)) - 1;
        unsigned mask_x = mask << 1, mask_z = mask << (exponent - mip);
        unsigned shift_x = mip + 15, shift_z = 2 * mip - exponent + 16;
        if (!range(a, texture + 2 + mip * 2, 2)) {
            return 0;
        }
        uint32_t level = texture + u16(a, texture + 2 + mip * 2);
        for (int col = l->x[y]; col <= r->x[y]; ++col) {
            uint32_t at =
                level + ((uint32_t)(x >> shift_x) & mask_x) + ((uint32_t)(z >> shift_z) & mask_z);
            if (!range(a, at, 2)) {
                return 0;
            }
            unsigned pixel = (unsigned)y * 320 + (unsigned)col;
            material_store(pixels, pixel, (uint16_t)u16(a, at), guard);
            x = add64(x, dx);
            z = add64(z, dz);
        }
    }
    return 1;
}

static int wall_guarded(uint16_t *pixels, const Ki2ProjectedAsset *a, const Ki2ProjectedCamera *c,
                        const Ki2ProjectedGeometry *g, unsigned index,
                        const Ki2ProjectedSpans *source, Ki2ProjectedWallWorkspace *workspace,
                        FrameGuard *guard) {
    if (!pixels || !a || !c || !g || !source || !workspace || index >= a->polygon_count) {
        return 0;
    }
    const Ki2ProjectedPolygon *p = &a->polygon[index];
    if (p->descriptor[0] != 2 || p->descriptor[1] < 0) {
        return 0;
    }
    if (c->pitch) {
        return pitched_material(pixels, a, c, index, source, 0);
    }
    /* Original column0 starts at887d580c. X=-1 aliases the preceding12
     * bytes of the loaded stage, then updates its V accumulator in place. */
    if (!workspace->prefix_valid) {
        if (!range(a, 0x887d5800, 12)) {
            return 0;
        }
        for (unsigned j = 0; j < 3; ++j) {
            workspace->prefix[j] = signed32(u32(a, 0x887d5800 + j * 4));
        }
        workspace->prefix_valid = 1;
    }
    Ki2ProjectedSpans spans = *source;
    joined_spans(&spans);
    const Ki2ProjectedBoundary *l = &spans.side[0], *r = &spans.side[1];
    if (l->minimum_y != r->minimum_y || l->maximum_y != r->maximum_y ||
        l->minimum_y >= l->maximum_y) {
        return 1;
    }
    const int64_t unit = INT64_C(1) << 48;
    int32_t widest = -1, start = 0;
    int64_t inverse = 0, slope = 0;
    for (unsigned i = 0; i < p->count; ++i) {
        const Ki2ProjectedEdgeState *e = &g->edge[p->edge[i]];
        if (e->near_status < 0) {
            continue;
        }
        const Ki2ProjectedPoint *first = &g->point[e->point[0]], *last = &g->point[e->point[1]];
        int32_t width = sub32(first->screen_x, last->screen_x);
        if (width < 0) {
            width = sub32(0, width);
        }
        if (width < widest) {
            continue;
        }
        widest = width;
        start = first->screen_x;
        if (!first->z || !last->z) {
            return 0;
        }
        inverse = div64(unit, first->z);
        slope = width ? div64(sub64(div64(unit, last->z), inverse),
                              sub32(last->screen_x, first->screen_x))
                      : 0;
    }
    if (widest < 0) {
        return 1;
    }
    int left = spans.minimum_x, right = spans.maximum_x;
    if (left < 0 || right > 320 || right < left) {
        return 0;
    }
    int64_t inv_left = add64(inverse, mul64(sub32(left, start), slope));
    int64_t inv_right = add64(inverse, mul64(sub32(right, start), slope));
    if (!inv_left || !inv_right) {
        return 0;
    }
    int64_t depth_left = div64(unit, inv_left), depth_right = div64(unit, inv_right);
    int64_t ray_left = div64(mul64(sub32(left, 160), depth_left), 240);
    int64_t ray_right = div64(mul64(sub32(right, 160), depth_right), 240);
    int64_t world_x_left = add64(
        sub64(mul64(ray_left, c->cosine) >> 16, mul64(depth_left, c->sine) >> 16), shift16(c->x));
    int64_t world_z_left = add64(
        add64(mul64(depth_left, c->cosine) >> 16, mul64(ray_left, c->sine) >> 16), shift16(c->z));
    int64_t world_x_right = add64(
        sub64(mul64(ray_right, c->cosine) >> 16, mul64(depth_right, c->sine) >> 16), shift16(c->x));
    int64_t world_z_right = add64(
        add64(mul64(depth_right, c->cosine) >> 16, mul64(ray_right, c->sine) >> 16), shift16(c->z));
    unsigned anchor = vertex_end(a, p->edge[0], p->orientation[0], 0);
    int64_t map_left, map_right;
    if (p->plane[2]) {
        int64_t origin = shift16(a->vertex[anchor].coordinate[0]), normal = sub64(0, p->plane[2]);
        map_left = div64(mul64(sub64(world_x_left, origin), 32), normal);
        map_right = div64(mul64(sub64(world_x_right, origin), 32), normal);
    } else {
        if (!p->plane[0]) {
            return 0;
        }
        int64_t origin = shift16(a->vertex[anchor].coordinate[2]);
        map_left = div64(mul64(sub64(world_z_left, origin), 32), p->plane[0]);
        map_right = div64(mul64(sub64(world_z_right, origin), 32), p->plane[0]);
    }
    unsigned frequency = (uint16_t)p->descriptor[3];
    int64_t offset = shift16(p->descriptor[4]);
    map_left = add64(mul64(frequency, map_left), offset);
    map_right = add64(mul64(frequency, map_right), offset);
    int64_t numerator = mul64(map_left, inv_left), delta_numerator = 0, delta_inverse = 0;
    /* A one-column polygon consumes the left endpoint only. Original zero-
     * divisor intermediate slopes are never used by a subsequent column. */
    if (right != left) {
        delta_numerator = div64(sub64(mul64(map_right, inv_right), numerator), right - left);
        delta_inverse = div64(sub64(inv_right, inv_left), right - left);
    }
    int32_t (*column)[3] = workspace->column;
    int64_t vertical = (INT64_C(1) << 32) * 320;
    if (p->descriptor[2]) {
        vertical = sub64(0, vertical);
    }
    for (int x = left; x <= right; ++x) {
        if (!inv_left) {
            return 0;
        }
        column[x][1] = 0;
        column[x][0] = signed32((uint32_t)div64(numerator, inv_left));
        column[x][2] = signed32((uint32_t)div64(vertical, inv_left));
        numerator = add64(numerator, delta_numerator);
        inv_left = add64(inv_left, delta_inverse);
    }
    uint32_t pointer = BASE + 0x8000 + (unsigned)p->descriptor[1] * 4;
    if (!range(a, pointer, 4)) {
        return 0;
    }
    uint32_t texture = u32(a, pointer);
    if (!range(a, texture + 2, 2)) {
        return 0;
    }
    uint32_t level = texture + u16(a, texture + 2);
    for (int y = l->minimum_y; y <= l->maximum_y; ++y) {
        if (y < 0 || y >= 240 || l->x[y] < -1 || r->x[y] > 320) {
            return 0;
        }
        for (int x = l->x[y]; x <= r->x[y]; ++x) {
            int32_t *col = x == -1 ? workspace->prefix : column[x];
            uint32_t at =
                level + ((uint32_t)(col[0] >> 15) & 0x7e) + ((uint32_t)(col[1] >> 9) & 0x1f80);
            if (!range(a, at, 2)) {
                return 0;
            }
            unsigned pixel = (unsigned)y * 320 + (unsigned)x;
            material_store(pixels, pixel, (uint16_t)u16(a, at), guard);
            col[1] = signed32((uint32_t)col[1] + (uint32_t)col[2]);
        }
    }
    return 1;
}

static unsigned quarter555(unsigned c) {
    return (c >> 2) & 0x1ce7;
}

static uint16_t mix_edge(unsigned a, unsigned b, unsigned quarter_a) {
    if (quarter_a == 0) {
        return (uint16_t)b;
    }
    if (quarter_a == 1) {
        return (uint16_t)(quarter555(a) + b - quarter555(b));
    }
    if (quarter_a == 2) {
        return (uint16_t)(((a >> 1) & 0x3def) + ((b >> 1) & 0x3def));
    }
    if (quarter_a == 3) {
        return (uint16_t)(a - quarter555(a) + quarter555(b));
    }
    return (uint16_t)a;
}

static int edge_read(const uint16_t *pixels, int index, const FrameGuard *guard, unsigned *out) {
    if (index >= 0 && index < 76800) {
        *out = pixels[index];
        return 1;
    }
    if (index == 76800 && guard && guard->valid) {
        *out = guard->following;
        return 1;
    }
    return 0;
}

static int edge_pixel(uint16_t *pixels, int index, int neighbor, unsigned weight, FrameGuard *guard,
                      unsigned clip) {
    if (clip && (index < 0 || index >= 76800 || neighbor < 0 || neighbor >= 76800)) {
        return 1;
    }
    unsigned a = 0, b = 0;
    if (weight && !edge_read(pixels, index, guard, &a)) {
        return 0;
    }
    if (weight != 4 && !edge_read(pixels, neighbor, guard, &b)) {
        return 0;
    }
    uint16_t color = mix_edge(a, b, weight);
    if (index >= 0 && index < 76800) {
        pixels[index] = color;
    } else if (index == 76800 && guard) {
        guard->following = color;
        guard->valid = 1;
    } else {
        return 0;
    }
    return 1;
}

int ki2_projected_solid(uint16_t pixels[76800], const Ki2ProjectedSpans *spans, uint16_t color) {
    return solid_guarded(pixels, spans, color, NULL);
}

int ki2_projected_floor(uint16_t pixels[76800], const Ki2ProjectedAsset *a,
                        const Ki2ProjectedCamera *c, unsigned index, const Ki2ProjectedSpans *spans,
                        const Ki2ProjectedFloorTable *table) {
    return floor_guarded(pixels, a, c, index, spans, table, NULL);
}

int ki2_projected_wall_continue(uint16_t pixels[76800], const Ki2ProjectedAsset *a,
                                const Ki2ProjectedCamera *c, const Ki2ProjectedGeometry *g,
                                unsigned index, const Ki2ProjectedSpans *spans,
                                Ki2ProjectedWallWorkspace *workspace) {
    return wall_guarded(pixels, a, c, g, index, spans, workspace, NULL);
}

int ki2_projected_wall(uint16_t pixels[76800], const Ki2ProjectedAsset *a,
                       const Ki2ProjectedCamera *c, const Ki2ProjectedGeometry *g, unsigned index,
                       const Ki2ProjectedSpans *source) {
    Ki2ProjectedWallWorkspace workspace = {0};
    return ki2_projected_wall_continue(pixels, a, c, g, index, source, &workspace);
}

static int edge_guarded(uint16_t *pixels, const Ki2ProjectedEdgeState *e, unsigned orientation,
                        FrameGuard *guard, unsigned clip) {
    if (!pixels || !e || orientation > 1) {
        return 0;
    }
    if (e->status || e->y0 == e->y1 || !e->slope) {
        return 1;
    }
    int y0 = e->y0, y1 = e->y1, x0 = e->x0;
    int case_a = (orientation == 0) == (y0 < y1);
    int32_t slope = e->slope;
    if (y0 > y1) {
        int swap = y0;
        y0 = y1;
        y1 = swap;
        x0 = e->x1;
        slope = sub32(0, slope);
    }
    if (y0 < 0 || y1 >= 240) {
        return 0;
    }
    int32_t x = signed32((uint32_t)x0 << 16), absolute = slope < 0 ? sub32(0, slope) : slope;
    if (absolute < 0x20000) {
        for (int y = y0; y <= y1; ++y) {
            int index = y * 320 + (x >> 16);
            unsigned phase = ((uint32_t)x >> 14) & 3;
            if (case_a) {
                if (phase && !edge_pixel(pixels, index, index - 1, 4 - phase, guard, clip)) {
                    return 0;
                }
            } else if (!edge_pixel(pixels, index, index + 1, phase, guard, clip)) {
                return 0;
            }
            x = signed32((uint32_t)x + (uint32_t)slope);
        }
        return 1;
    }
    int amount = absolute >> 16, phase_step = 65535 / amount;
    int direction = case_a ? 1 : -1;
    int neighbor_row = (case_a ? 1 : -1) * (slope > 0 ? 1 : -1) * 320;
    int start = y0, end = y1 + 1;
    if ((case_a && slope > 0) || (!case_a && slope < 0)) {
        --end;
    } else {
        ++start;
        x = signed32((uint32_t)x + (uint32_t)slope);
    }
    for (int y = start; y < end; ++y) {
        int first = y * 320 + (x >> 16);
        uint32_t phase = 0;
        for (int n = 0; n <= amount; ++n) {
            int index = first + n * direction;
            unsigned q = (phase >> 14) & 3;
            if (q != 3 && !edge_pixel(pixels, index, index + neighbor_row, q + 1, guard, clip)) {
                return 0;
            }
            phase += (unsigned)phase_step;
        }
        x = signed32((uint32_t)x + (uint32_t)slope);
    }
    return 1;
}

int ki2_projected_edge(uint16_t pixels[76800], const Ki2ProjectedEdgeState *e,
                       unsigned orientation) {
    return edge_guarded(pixels, e, orientation, NULL, 0);
}

typedef struct {
    const Ki2ProjectedAsset *a;
    const Ki2ProjectedCamera *c;
    Ki2ProjectedVisit *out;
    size_t count, capacity;
    uint8_t active[KI2_PROJECTED_POLYGONS];
} Order;

static int visit(Order *o, unsigned node, unsigned depth) {
    if (node == 65535) {
        return 1;
    }
    if (node >= o->a->polygon_count || depth >= KI2_PROJECTED_POLYGONS || o->active[node]) {
        return 0;
    }
    o->active[node] = 1;
    const Ki2ProjectedBsp *n = &o->a->bsp[node];
    const int64_t *p = o->a->polygon[n->polygon].plane;
    int64_t dot =
        add64(add64(add64(mul64(p[0], o->c->x), mul64(p[1], o->c->y)), mul64(p[2], o->c->z)), p[3]);
    int negative = (dot >> 16) < 0;
    unsigned first = negative ? 1 : 0, last = negative ? 0 : 1;
    if (!visit(o, n->child[first], depth + 1)) {
        return 0;
    }
    if (n->child[2] != 65535) {
        if (!visit(o, n->child[2], depth + 1)) {
            return 0;
        }
    } else {
        if (o->count == o->capacity) {
            return 0;
        }
        o->out[o->count++] = (Ki2ProjectedVisit){n->polygon, negative};
    }
    if (!visit(o, n->child[last], depth + 1)) {
        return 0;
    }
    o->active[node] = 0;
    return 1;
}

int ki2_projected_order(const Ki2ProjectedAsset *a, const Ki2ProjectedCamera *c,
                        Ki2ProjectedVisit *out, size_t capacity, size_t *count) {
    if (!a || !a->bundle || !c || !out || !count || !a->polygon_count) {
        return 0;
    }
    Order order = {.a = a, .c = c, .out = out, .capacity = capacity};
    if (!visit(&order, 0, 0)) {
        return 0;
    }
    *count = order.count;
    return 1;
}

static int object_pass(uint16_t *pixels, const Ki2ProjectedAsset *a, unsigned pass,
                       const Ki2ProjectedCallbacks *callbacks) {
    if (a->pass_count[pass] && (!callbacks || !callbacks->objects)) {
        return 0;
    }
    for (unsigned i = 0; i < a->pass_count[pass]; ++i) {
        if (!callbacks->objects(pixels, a->pass[pass][i], callbacks->context)) {
            return 0;
        }
    }
    return 1;
}

static int actor_pass(uint16_t *pixels, const Ki2ProjectedAsset *a,
                      const Ki2ProjectedCallbacks *callbacks) {
    if (!object_pass(pixels, a, 1, callbacks)) {
        return 0;
    }
    if (callbacks && callbacks->actors && !callbacks->actors(pixels, callbacks->context)) {
        return 0;
    }
    return object_pass(pixels, a, 2, callbacks);
}

static int mesh_seeded(uint16_t *pixels, const Ki2ProjectedAsset *a, const Ki2ProjectedCamera *c,
                       const Ki2ProjectedGeometry *g, const Ki2ProjectedFloorTable *floor,
                       const Ki2ProjectedCallbacks *callbacks, Ki2ProjectedSpans *spans,
                       unsigned complete, FrameGuard *retained, int32_t *prefix) {
    if (!pixels || !a || !c || !g || !floor || !spans) {
        return 0;
    }
    Ki2ProjectedVisit order[KI2_PROJECTED_POLYGONS * 2];
    size_t count = 0;
    if (!ki2_projected_order(a, c, order, sizeof order / sizeof *order, &count) ||
        (complete && !object_pass(pixels, a, 0, callbacks))) {
        return 0;
    }
    unsigned references[KI2_PROJECTED_EDGES] = {0}, visits[KI2_PROJECTED_EDGES] = {0};
    int actors = 0;
    Ki2ProjectedWallWorkspace wall = {0};
    FrameGuard guard = retained ? *retained : (FrameGuard){0};
    if (prefix) {
        memcpy(wall.prefix, prefix, sizeof wall.prefix);
        wall.prefix_valid = 1;
    }
    for (unsigned p = 0; p < a->polygon_count; ++p) {
        for (unsigned e = 0; e < a->polygon[p].count; ++e) {
            ++references[a->polygon[p].edge[e]];
        }
    }
    for (size_t i = 0; i < count; ++i) {
        unsigned index = order[i].polygon;
        const Ki2ProjectedPolygon *p = &a->polygon[index];
        if (p->descriptor[0] == 1 && p->descriptor[1] < 0) {
            if (p->descriptor[1] == -1) {
                if (!actor_pass(pixels, a, callbacks)) {
                    return 0;
                }
                actors = 1;
            } else if (p->descriptor[1] != -2) {
                return 0;
            }
            continue;
        }
        for (unsigned e = 0; e < p->count; ++e) {
            ++visits[p->edge[e]];
        }
        if (order[i].front) {
            if (!ki2_projected_spans_continue(a, g, index, spans)) {
                return 0;
            }
            if (spans->visible_edges) {
                joined_spans(spans);
                if (p->descriptor[0] == 0) {
                    if (!solid_guarded(pixels, spans, (uint16_t)p->descriptor[1], &guard)) {
                        return 0;
                    }
                } else if (p->descriptor[0] == 1) {
                    unsigned table = (uint16_t)p->descriptor[3];
                    if (table > 2 ||
                        !floor_guarded(pixels, a, c, index, spans, &floor[table], &guard)) {
                        return 0;
                    }
                } else if (p->descriptor[0] == 2) {
                    if (!wall_guarded(pixels, a, c, g, index, spans, &wall, &guard)) {
                        return 0;
                    }
                } else {
                    return 0;
                }
            }
        }
        if (p->object_command != 255) {
            if (!callbacks || !callbacks->objects ||
                !callbacks->objects(pixels, p->object_command, callbacks->context)) {
                return 0;
            }
        }
        for (unsigned e = 0; e < p->count; ++e) {
            unsigned edge = p->edge[e];
            if (visits[edge] == references[edge] &&
                !edge_guarded(pixels, &g->edge[edge], p->orientation[e], &guard, c->pitch != 0)) {
                return 0;
            }
        }
    }
    int result = !complete || actors || actor_pass(pixels, a, callbacks);
    if (result && retained) {
        *retained = guard;
    }
    if (result && prefix && wall.prefix_valid) {
        memcpy(prefix, wall.prefix, sizeof wall.prefix);
    }
    return result;
}

int ki2_projected_mesh_seeded(uint16_t pixels[76800], const Ki2ProjectedAsset *a,
                              const Ki2ProjectedCamera *c, const Ki2ProjectedGeometry *g,
                              const Ki2ProjectedFloorTable floor[3],
                              const Ki2ProjectedCallbacks *callbacks, Ki2ProjectedSpans *spans) {
    return mesh_seeded(pixels, a, c, g, floor, callbacks, spans, 1, NULL, NULL);
}

int ki2_projected_bsp_seeded(uint16_t pixels[76800], const Ki2ProjectedAsset *a,
                             const Ki2ProjectedCamera *c, const Ki2ProjectedGeometry *g,
                             const Ki2ProjectedFloorTable floor[3],
                             const Ki2ProjectedCallbacks *callbacks, Ki2ProjectedSpans *spans) {
    return mesh_seeded(pixels, a, c, g, floor, callbacks, spans, 0, NULL, NULL);
}

int ki2_projected_mesh(uint16_t pixels[76800], const Ki2ProjectedAsset *a,
                       const Ki2ProjectedCamera *c, const Ki2ProjectedGeometry *g,
                       const Ki2ProjectedFloorTable floor[3],
                       const Ki2ProjectedCallbacks *callbacks) {
    Ki2ProjectedSpans spans = {0};
    return ki2_projected_mesh_seeded(pixels, a, c, g, floor, callbacks, &spans);
}

int ki2_projected_bsp_retained(uint16_t pixels[76800], const Ki2ProjectedAsset *a,
                               const Ki2ProjectedCamera *c, const Ki2ProjectedGeometry *g,
                               const Ki2ProjectedFloorTable floor[3],
                               const Ki2ProjectedCallbacks *callbacks, Ki2ProjectedSpans *spans,
                               Ki2ProjectedFrameGuard *guard) {
    return mesh_seeded(pixels, a, c, g, floor, callbacks, spans, 0, guard, NULL);
}

int ki2_projected_mesh_retained(uint16_t pixels[76800], const Ki2ProjectedAsset *a,
                                const Ki2ProjectedCamera *c, const Ki2ProjectedGeometry *g,
                                const Ki2ProjectedFloorTable floor[3],
                                const Ki2ProjectedCallbacks *callbacks,
                                Ki2ProjectedFrameGuard *guard) {
    Ki2ProjectedSpans spans = {0};
    return mesh_seeded(pixels, a, c, g, floor, callbacks, &spans, 1, guard, NULL);
}

int ki2_projected_bsp_memory(uint16_t pixels[76800], const Ki2ProjectedAsset *a,
                             const Ki2ProjectedCamera *c, const Ki2ProjectedGeometry *g,
                             const Ki2ProjectedFloorTable floor[3],
                             const Ki2ProjectedCallbacks *callbacks, Ki2ProjectedSpans *spans,
                             Ki2ProjectedFrameGuard *guard, int32_t prefix[3]) {
    return mesh_seeded(pixels, a, c, g, floor, callbacks, spans, 0, guard, prefix);
}

int ki2_projected_mesh_memory(uint16_t pixels[76800], const Ki2ProjectedAsset *a,
                              const Ki2ProjectedCamera *c, const Ki2ProjectedGeometry *g,
                              const Ki2ProjectedFloorTable floor[3],
                              const Ki2ProjectedCallbacks *callbacks, Ki2ProjectedFrameGuard *guard,
                              int32_t prefix[3]) {
    Ki2ProjectedSpans spans = {0};
    return mesh_seeded(pixels, a, c, g, floor, callbacks, &spans, 1, guard, prefix);
}

static int strip(uint16_t *pixels, const Ki2ProjectedAsset *a, uint32_t image, int x, int top,
                 unsigned width, unsigned height) {
    /* Original1e8f8 raw rows include four guard pixels; offset normalization is
     * per row request, not arbitrary memory clamping at the source edges. */
    if (!width) {
        return 0;
    }
    while (x < 0) {
        x += (int)width;
    }
    while (x >= (int)width) {
        x -= (int)width;
    }
    for (unsigned row = 0; row < height; ++row) {
        int y = top + (int)row;
        if (y < 0 || y >= 240) {
            continue;
        }
        for (unsigned col = 0; col < 320; ++col) {
            unsigned sx = (unsigned)x + col;
            /* The wrap branch rounds its first copy to four pixels, includes
             * 1..4 guard pixels, then starts at the matching beginning offset. */
            unsigned tail = width - (unsigned)x, first = (tail / 4 + 1) * 4;
            if ((unsigned)x > width - 316 && col >= first) {
                sx = col - tail;
            }
            uint32_t at = image + 8 + (row * (width + 4) + sx) * 2;
            if (!range(a, at, 2)) {
                return 0;
            }
            pixels[y * 320 + col] = (uint16_t)u16(a, at);
        }
    }
    return 1;
}

void ki2_projected_backdrop_advance(const Ki2ProjectedAsset *a, Ki2ProjectedBackdrop *s) {
    if (!a || !s) {
        return;
    }
    if (a->settings[4] == 1) {
        s->scroll_counter = sub32(s->scroll_counter, 1);
    }
    if (a->settings[4] == 4) {
        s->movie_phase = (s->movie_phase + 1) % 80;
    }
}

static uint16_t half555(unsigned a, unsigned b) {
    return (uint16_t)(((a >> 1) & 0x3def) + ((b >> 1) & 0x3def));
}

int ki2_projected_background(uint16_t pixels[76800], const Ki2ProjectedAsset *a,
                             const Ki2ProjectedCamera *c, const Ki2ProjectedBackdrop *s) {
    if (!pixels || !a || !a->bundle || !c || !s || !range(a, BASE + 0x803c, 4)) {
        return 0;
    }
    uint32_t image = u32(a, BASE + 0x803c);
    unsigned mode = a->settings[4];
    if (mode == 0) {
        int32_t angle = signed32(0u - (uint32_t)c->yaw) & 4095;
        int x = (int)(((int64_t)angle << 16) / 0x44444);
        return strip(pixels, a, image, x, 0, 960, 200) &&
               strip(pixels, a, image + 0x4b500, x, 200, 960, 40);
    }
    if (mode == 1) {
        if (!strip(pixels, a, image, s->scroll_counter >> 4, 0, 960, 130)) {
            return 0;
        }
        uint32_t source = image + 0x3d310;
        for (int y = 130, rate = 256; y < 180; y += 2, rate += 256, source += 0xf10) {
            int32_t product = signed32((uint32_t)s->scroll_counter * (uint32_t)rate);
            if (!strip(pixels, a, source, product >> 12, y, 960, 2)) {
                return 0;
            }
        }
        return 1;
    }
    if (mode == 2 || mode == 3) {
        int64_t angle = sub32(0, c->yaw);
        int64_t target = mode == 3 ? (int64_t)s->target_x * 256 : 0;
        int64_t result = (angle * 65536 + target) / 0x33333;
        int32_t x = signed32((uint32_t)result);
        if (mode == 3) {
            x %= 640;
            if (x < -159) {
                x = -160;
            }
            if (x > 159) {
                x = 160;
            }
        }
        unsigned height = mode == 2 ? 180 : (s->distance < 0x1a5e0 ? 200 : 240);
        return strip(pixels, a, image, x + 160, 0, 640, height);
    }
    if (mode != 4 || s->movie_phase >= 80) {
        return 0;
    }
    uint32_t source = image + (uint32_t)s->movie_phase * 0x4b00;
    for (unsigned y = 0; y < 60; ++y) {
        for (unsigned x = 0; x < 160; ++x) {
            uint32_t at = source + (y * 160 + x) * 2;
            if (!range(a, at, 4)) {
                return 0;
            }
            unsigned color = u16(a, at), next = u16(a, at + 2);
            pixels[y * 640 + x * 2] = (uint16_t)color;
            pixels[y * 640 + x * 2 + 1] = half555(color, next);
        }
    }
    for (unsigned y = 0; y < 59; ++y) {
        for (unsigned x = 0; x < 320; ++x) {
            pixels[(y * 2 + 1) * 320 + x] = half555(pixels[y * 640 + x], pixels[(y + 1) * 640 + x]);
        }
    }
    memcpy(pixels + 119 * 320, pixels + 118 * 320, 320 * sizeof *pixels);
    for (unsigned y = 0; y < 120; ++y) {
        memcpy(pixels + (120 + y) * 320, pixels + (119 - y) * 320, 320 * sizeof *pixels);
    }
    return 1;
}
