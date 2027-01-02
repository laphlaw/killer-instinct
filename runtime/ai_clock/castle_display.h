#pragma once
#include "castle_actors.h"
#include "altar.h"
#include "sprite_run.h"
#include "core/render/fighter_frame_bounds.h"
#include "core/generated/hud_data.h"
#include "core/render/fighter_groups.h"
#include "core/generated/hit_effects_data.h"

/* Views of the same validated banks used for rendering. The clock never
 * opens files, retains a sprite pointer across passes or writes pixels. */
typedef struct {
    const uint8_t *data;
    size_t size;
    /* Fighter streams may lend one span until the next read. */
    const uint8_t *(*read)(void *context, size_t offset, size_t bytes);
    void *context;
} KiClockBank;

/* Each cache belongs to one immutable mounted body bank. The caller clears
 * it at mount and discards it with the bank. No host or game pointers into
 * borrowed frames are retained. */
typedef struct {
    const KiFighterGroup *group;
    unsigned frame;
    int x, sx, sy, height;
    bool mirror, reflected;
    unsigned shade, body;
} KiClockBodyCost;

typedef struct {
    KiClockBodyCost entries[32];
} KiClockBodyCache;

typedef struct {
    KiClockBank stream, glow, effects, combo, hud;
    /* Cabinet prompt is separate from HUD art. 23680 increments
     * the selection counter before each display pass. */
    unsigned initial_prompt;
    bool freeplay;
    uint8_t retained_bats; /* Interior screen anchors carried across Continue. */
    /* The selected flat-stage cache owns 1,200 displacement bytes per map. */
    const uint8_t *motion;
    unsigned motion_count, motion_stage;
    /* Bat and fixed scenery runs are required only in Castle Interior. */
    const uint8_t *castle_runs;
    KiClockBodyCache *body_cache;
    /* Optional from begin through measure only. No bank reads until finish. */
    KiClockCost *observation;
    /* Optional synchronous borrow of the same verified frame from the
     * painter. NULL requests the stream path, including oversized groups. */
    const uint8_t *(*body_frame)(unsigned player, unsigned character, unsigned group,
                                 unsigned frame, unsigned *bytes);
    /* Immutable for a single mounted layered scene. */
    const struct KiLayerClockCache *layers;
} KiCastleBanks;

typedef struct {
    const KiCastleBanks *banks;
    KiClockWork *work;
    bool failed, reflected;
    unsigned target, lag;
} KiCastleDisplay;

/* Horizontally unclipped regular sprites. Full scale unrolls 32 pixels at a time
 * (10DC4 and 11094). The shrinking READY glyph uses 12044/120A4.
 * Both paths branch around the 10D78, 10D8C and 10DA8 edge routines. */
static unsigned castle_cost_at(KiCastleDisplay *profile, const uint8_t *raw, size_t bytes,
                               unsigned scale, bool mirror, unsigned y_q8) {
    if (bytes < 8 || scale > 4096 || (scale != 4096 && mirror)) {
        profile->failed = true;
        return 0;
    }
    unsigned height = raw[6] + raw[7] * 256, ox = raw[0] + raw[1] * 256, oy = raw[2] + raw[3] * 256;
    bool full = scale == 4096;
    unsigned cycles = full ? (mirror ? 163 : 160) : 163;
    unsigned y = ((y_q8 * 16 + 2048 + oy * scale) & 4095) ^ 4095;
    size_t end = 8;
    /* 10B84 consumes each source row below the bottom edge. The
     * last skip branches to 10BD8 instead of looping through 10BAC. */
    unsigned skipped = 0;
    if (full && y_q8) {
        /* The group 82 sprite has a negative vertical origin. */
        int bottom = (((int)y_q8 + 128) >> 8) + (int16_t)oy;
        if (bottom >= 239 + (int)height) {
            profile->failed = true;
            return 0;
        }
        if (bottom >= 240) {
            skipped = bottom - 239;
            cycles += 10 + 16 * (skipped - 1);
            for (unsigned i = 0; i < skipped; i++) {
                if (end >= bytes || !raw[end] || raw[end] > bytes - end) {
                    profile->failed = true;
                    return 0;
                }
                end += raw[end];
            }
        }
    }
    for (unsigned row = skipped; row < (height * scale >> 12); ++row) {
        size_t j;
        cycles += full ? 19 : 22;
        for (;;) {
            if (end >= bytes || !raw[end] || raw[end] > bytes - end) {
                profile->failed = true;
                return 0;
            }
            j = end + 1;
            end += raw[end];
            y += scale;
            if (y > 4095) {
                break;
            }
            cycles += 8;
        }
        y -= 4096;
        if (j == end) {
            cycles -= full ? 2 : 4;
        }
        unsigned x = (2048 - ox * scale) & 4095;
        while (j < end) {
            if (end - j < 3) {
                profile->failed = true;
                return 0;
            }
            unsigned flags = raw[j], skip = raw[j + 1], n = raw[j + 2];
            j += 3 + n;
            if (!n || j > end) {
                profile->failed = true;
                return 0;
            }
            unsigned lead = flags >> 1 & 3, trail = flags >> 4 & 3;
            if (j != end) {
                cycles += 2;
            }
            if (full) {
                cycles += 26 + 3 * n + 6 * ((n - 1) / 32) + (n % 32 ? (n > 32 ? 2 : 3) : 0);
                cycles += castle_edge(lead, 8) + castle_edge(trail, 5);
            } else {
                x = (x + skip * scale) & 4095;
                x += n * scale;
                unsigned drawn = x >> 12;
                x &= 4095;
                cycles += 19 + 7 * n;
                if (drawn) {
                    cycles += 6 + 6 * drawn + castle_edge(lead, 8) + castle_edge(trail, 6);
                }
            }
        }
    }
    return cycles;
}

static unsigned castle_bars(KiCastleDisplay *profile, unsigned t, unsigned display) {
    unsigned scale = t < 32 ? 128 * (t + 1) : 4096;
    unsigned anchor = (0x548u << 16) - scale * 15360;
    unsigned filled = ((anchor + scale * display) >> 20) - (anchor >> 20);
    unsigned total = ((anchor + scale * 30720) >> 20) - (anchor >> 20);
    if (filled > total) {
        profile->failed = true;
        return 0;
    }
    unsigned gap = total - filled;
    unsigned rows = 7 * scale >> 12;
    static const unsigned suffix[] = {0, 10, 17, 24};
    unsigned row = 22 + 34 * (filled / 4) + suffix[filled % 4] + (gap ? 1 + 7 * gap : 0);
    return 180 - 3 * (t >= 32) + 2 * ((rows != 0) + rows * row);
}

static unsigned castle_span_work(KiCastleDisplay *profile, int x, int n, bool mirror) {
    int direction = mirror ? -1 : 1;
    int end = x + n * direction;
    /* A projected run can cross a screen edge after the unclipped
     * loop is selected. This counts stores without writing pixels. */
    if (x < -8 || end < -8 || x >= 328 || end > 328) {
        profile->failed = true;
        return 0;
    }
    if (n > 8) {
        int blocks = direction * ((end - 5 * direction) / 4 - x / 4);
        if (blocks <= 0) {
            profile->failed = true;
            return 0;
        }
        return 28 + 6 * blocks;
    }
    if (!((end ^ x) & 28)) {
        return 27 + mirror + 5 * (n >= 2) + (3 - mirror) * (n >= 3);
    }
    return 28 + mirror + 5 * ((end & 3) != 3 * mirror) + 5 * (!((end ^ x) & 4));
}

typedef struct {
    unsigned slot, frame;
    int x, sx, sy, height, scale;
    unsigned stretch;
    bool mirror, stationary, headers_only;
} KiCastleSprite;

static size_t castle_next_row(KiCastleDisplay *profile, const uint8_t *r, size_t bytes,
                              size_t *end) {
    if (*end >= bytes || !r[*end] || r[*end] > bytes - *end) {
        profile->failed = true;
        return *end;
    }
    size_t j = *end + 1;
    *end += r[*end];
    return j;
}

static unsigned castle_clock_glyph(KiCastleDisplay *profile, unsigned t, unsigned value) {
    if (value > 9) {
        profile->failed = true;
        return 0;
    }
    const uint8_t *p = profile->banks->hud.data + ki_hud_offsets[12 + value];
    unsigned height = p[6];
    int bottom = (int)(t < 33 ? t : 33) - 14 + p[2];
    if (bottom <= 0) {
        return 42;
    }
    unsigned cycles = 159 + (bottom <= (int)height);
    p += 8;
    /* C2A4 clips the HUD at 100. 10B84 skips complete rows,
     * taking the short exit on the last one. */
    if (bottom > 100) {
        unsigned skip = (unsigned)bottom - 100;
        if (skip >= height) {
            profile->failed = true;
            return 0;
        }
        cycles += 10 + 16 * (skip - 1);
        height -= skip;
        bottom -= (int)skip;
        while (skip--) {
            if (p >= profile->banks->hud.data + KI_HUD_BYTES || !*p ||
                *p > profile->banks->hud.data + KI_HUD_BYTES - p) {
                profile->failed = true;
                return 0;
            }
            p += *p;
        }
    }
    for (unsigned i = 0; i < height && i < (unsigned)bottom; i++) {
        if (p >= profile->banks->hud.data + KI_HUD_BYTES) {
            profile->failed = true;
            return 0;
        }
        if (*p == 1) {
            cycles += 18;
            ++p;
            continue;
        }
        if (*p > profile->banks->hud.data + KI_HUD_BYTES - p || *p < 4) {
            profile->failed = true;
            return 0;
        }
        unsigned j = 1;
        cycles += 18;
        while (j < *p) {
            if (j + 3 > *p) {
                profile->failed = true;
                return 0;
            }
            unsigned pixels = p[j + 2];
            j += 3 + pixels;
            if (j > *p) {
                profile->failed = true;
                return 0;
            }
            cycles += 10 + 12 * pixels;
        }
        p += *p;
    }
    return cycles;
}

/* Shared accounting points in the 10DC4 and 11094 colour loops.
 * When the target is beyond this run, advance to the next one. */
static unsigned castle_full_run_delay(unsigned *cursor, unsigned target, unsigned n, unsigned a,
                                      unsigned z, bool more) {
    unsigned pos = *cursor, lag;
    pos += 3;
    if (pos >= target) {
        return 30;
    }
    if ((lag = altar_group(&pos, a ? 15 : 12, target))) {
        return lag;
    }
    if (a) {
        pos += 2;
        if (pos >= target) {
            return 30;
        }
        if ((lag = altar_group(&pos, 2, target)) ||
            (lag = altar_group(&pos, a == 2 ? 5 : 7, target)) ||
            (lag = altar_group(&pos, 1, target))) {
            return lag;
        }
    }
    if ((lag = altar_group(&pos, 4, target))) {
        return lag;
    }
    if (n < 32 && (lag = altar_group(&pos, 3, target))) {
        return lag;
    }
    /* Each additional block branches to 10E48. Its pointer
     * increment and the load at 10E4C are separate interrupt
     * boundaries, as are 11118 and 1111C for mirrored runs. */
    while (n) {
        unsigned len = n < 32 ? n : 32;
        pos += len * 3;
        if (pos >= target) {
            return 30;
        }
        if ((lag = altar_group(&pos, 2, target))) {
            return lag;
        }
        n -= len;
        if (n >= 32) {
            if ((lag = altar_group(&pos, 3, target)) ||
                (lag = altar_group(&pos, 1, target))) {
                return lag;
            }
        } else if (n && (lag = altar_group(&pos, 6, target))) {
            return lag;
        }
    }
    if ((lag = altar_group(&pos, z ? 5 : 3, target))) {
        return lag;
    }
    if (z && ((lag = altar_group(&pos, 3, target)) ||
              (lag = altar_group(&pos, z == 2 ? 5 : 7, target)))) {
        return lag;
    }
    if ((lag = altar_group(&pos, 2, target))) {
        return lag;
    }
    if (more && (lag = altar_group(&pos, 2, target))) {
        return lag;
    }
    *cursor = pos;
    return 0;
}

/* 11004 and 112D4 clip whole runs before the unrolled full-scale loop.
 * In mirrored coordinates the visible range is 1 through 320. */
static unsigned castle_regular(KiCastleDisplay *profile, const KiCastleSprite *o, const uint8_t *r,
                               size_t bytes) {
    bool m = o->mirror;
    int origin = ((o->sx >> 8) + 128) >> 8;
    int left = (m ? 320 - origin : origin) - (int16_t)castle_word(r);
    int right = left + (castle_word(r + 4) & 65535);
    int bottom = (((o->sy >> 8) + 128) >> 8) + (int16_t)castle_word(r + 2);
    int rows = castle_word(r + 4) >> 16;
    bool clip = (left < (int)m || right > 320);
    if (!m && left >= 320) {
        return 99;
    }
    if (right <= 0) {
        return 106 + o->stationary;
    }
    unsigned c = 160 + 3 * m + (left < (int)m) + (2 - m) * (right > 320);
    if (bottom + 1 <= rows) {
        rows = bottom + 1;
        ++c;
    }
    size_t end = 8;
    int skip = bottom >= 240 ? bottom - 239 : 0;
    if (skip) {
        c += 10 + 16 * (skip - 1);
    }
    for (int y = 0; y < rows; y++) {
        size_t j = castle_next_row(profile, r, bytes, &end);
        if (profile->failed) {
            return 0;
        }
        if (y < skip) {
            continue;
        }
        /* 10D34..10D44 tests the vertical phase, with the row
         * address update in the delay slot. 10D48 advances the source. */
        if (m && clip && !skip && y && profile->target > c - 5 && profile->target <= c + 2) {
            profile->lag = 30 + c + 2 - profile->target;
        }
        c += 19 - 2 * (j == end);
        int x = left;
        while (j < end) {
            if (end - j < 3) {
                profile->failed = true;
                return 0;
            }
            int f = r[j], n = r[j + 2];
            x += r[j + 1];
            j += 3 + (o->headers_only ? 0 : n);
            if (n <= 0 || j > end) {
                profile->failed = true;
                return 0;
            }
            int e = x + n, a = (f >> 1) & 3, b = (f >> 4) & 3;
            if (clip) {
                /* 11004..1100C are separate loads. The following
                 * branch group ends at 11050 for an interior run or
                 * at 11080 for a run entirely past the left edge. */
                if (!m && profile->target > c - 5) {
                    unsigned step = profile->target - (c - 5);
                    if (step <= 3) {
                        profile->lag = 30;
                    } else if (x > 0 && e < 320 && step <= 12) {
                        profile->lag = 30 + 12 - step;
                    } else if (e <= 0 && step <= 17) {
                        profile->lag = 30 + 17 - step;
                    } else if (e <= 0 && j != end && step <= 22) {
                        profile->lag = 30 + 22 - step;
                    } else if (x > 0 && e < 320 && step <= 18) {
                        profile->lag = 30 + 18 - step;
                    }
                }
                if (x >= 320 + m) {
                    c += 9;
                    break;
                }
                if (e <= 0) {
                    c += 21 - m + (j != end);
                    x = e;
                    continue;
                }
                c += 6;
                if (x <= 0) {
                    a = 0;
                    c += m ? 6 : x < 0 ? 7 : 2;
                    if (x < 0) {
                        n += x;
                    }
                }
                if (e >= 320) {
                    b = 0;
                    c += 2;
                    if (e > 320) {
                        /* 1107C and 11348 both repeat the multiply
                         * after trimming the run to the viewport. */
                        c += 8;
                        n -= e - 320;
                        j = end;
                        if (m && !n) {
                            /* Column 320 retains the leading blend.
                             * 110FC jumps to 1129C without copying
                             * any whole pixels before the row exit. */
                            c += 29 + castle_edge(a, 8);
                            break;
                        }
                    }
                }
            }
            if (n <= 0) {
                profile->failed = true;
                return 0;
            }
            /* The return epilogue is counted up front. Skip the
             * nonuniform entry instructions when clipped. */
            unsigned from = c - 5;
            /* Trimming a run on the left disables its leading blend.
             * The setup branch rejoins at 10E18. */
            if (clip && !m && x < 0 && e > 0 && e < 320 && profile->target > from + 11 &&
                profile->target <= from + 15) {
                profile->lag = 30 + from + 15 - profile->target;
            }
            /* 11050..1105C branches to the blend setup after both
             * clipping tests succeed without trimming the span. */
            if (clip && m && x > 0 && e < 320 && profile->target > from + 8 &&
                profile->target <= from + 12) {
                profile->lag = 30 + from + 12 - profile->target;
            }
            c += ki_sprite_run_cost(n, a, b, j < end);
            unsigned setup = !clip ? 0 : (!m && x > 0 && e < 320 ? 12 : 15);
            if (!profile->lag && profile->target > from + setup && profile->target <= c - 5) {
                profile->lag = castle_full_run_delay(&from, profile->target, n, a, b, j < end);
            }
            x = e;
        }
    }
    return c;
}

/* 1180C additive sprites use a separate gap and run encoding. */
static unsigned castle_add_cost(KiCastleDisplay *profile, const KiCastleSprite *o, const uint8_t *r,
                                size_t bytes, int sy) {
    int sx = o->scale, m = o->mirror;
    int origin = (o->sx >> 8) * 16 + 2048;
    int x = origin + (m ? 1 : -1) * (int16_t)castle_word(r) * sx;
    int y = (o->sy >> 8) * 16 + 2048 + (int16_t)castle_word(r + 2) * sy;
    int rows = (castle_word(r + 4) >> 16) * sy >> 12;
    int phase = (y & 4095) ^ 4095;
    int left = (x >> 12),
        right = left + (m ? -1 : 1) * ((int)(castle_word(r + 4) & 65535) * sx >> 12);
    if (y < 0) {
        return 42;
    }
    if (m ? left < 0 : left >= 320) {
        /* Growing mirrored flashes reach 10AA8 through 10970.
         * Count its branch and delay slot even on a full reject. */
        return 103 + m - (sx > 4096) + 2 * (m ? sx > 4096 : sx > 0 && sx < 4096);
    }
    if (m ? right >= 320 : right <= 0) {
        return 109 + m - (sx > 4096) + (!m ? 3 + ((y >> 12) >= 240) : 0);
    }
    bool lead = m ? left >= 320 : left < 0, tail = m ? right < 0 : right > 320, clip = lead || tail;
    /* 10B4C rejects rows wholly below the viewport. */
    if (!m && (y >> 12) - rows >= 240) {
        return 132 + lead - (sx > 4096);
    }
    int c = 176 + (sx < 4096) + 3 * (sx != 4096) - 3 * !m + lead + (2 - m) * tail;
    if ((y >> 12) + 1 <= rows) {
        rows = (y >> 12) + 1;
        c++;
    }
    size_t start = 0, end = 8;
    int skipped = (y >> 12) - 239;
    while (skipped > 0) {
        for (;;) {
            start = castle_next_row(profile, r, bytes, &end);
            if (profile->failed) {
                return 0;
            }
            phase += sy;
            c += 6;
            if (phase > 4095) {
                break;
            }
        }
        for (;;) {
            c += 4;
            --rows;
            phase -= 4096;
            if (!--skipped) {
                break;
            }
            c += 4;
            if (phase <= 4095) {
                c += 2;
                break;
            }
        }
    }
    for (int i = 0; i < rows; i++) {
        bool fresh = phase <= 4095;
        bool skipped_row = false;
        if (fresh) {
            c += 21;
            while (1) {
                start = castle_next_row(profile, r, bytes, &end);
                if (profile->failed) {
                    return 0;
                }
                phase += sy;
                if (phase > 4095) {
                    break;
                }
                skipped_row = true;
                c += 10;
            }
        } else {
            if (!start) {
                profile->failed = true;
                return 0;
            }
            c += 14;
        }
        phase -= 4096;
        if (start == end) {
            continue;
        }
        c += 5;
        int f = (x & 4095) ^ (m ? 4095 : 0), p = left;
        size_t j = start;
        while (j < end) {
            f += r[j++] * sx;
            p += (m ? -1 : 1) * (f >> 12);
            f &= 4095;
            if (j >= end) {
                profile->failed = true;
                return 0;
            }
            c += sx == 4096 ? 4 : 11;
            /* At full scale the first gap takes four cycles instead
             * of eleven. The row branch still resumes at 11860. */
            if (!m && sx == 4096 && sy == 4096 && j == start + 1 && profile->target) {
                int back = c - (int)profile->target;
                if (back >= 16 && back < 23) {
                    profile->lag = 30 + back - 16;
                }
            }
            /* The scaled row begins with 11860, then the scale load
             * ends at 11870. A repeated row skips the source advance.
             * Targets are one-based, measured from the same call as c. */
            if (!m && sx != 4096 && j == start + 1 && profile->target && !profile->lag) {
                int back = c - (int)profile->target;
                if (back >= 19 && back < 23) {
                    profile->lag = 30 + back - 19;
                } else if (fresh && back >= 23 && back < 30) {
                    profile->lag = 30 + back - 23;
                } else if (fresh && !skipped_row && back >= 32 && back < 39) {
                    profile->lag = 30 + back - 32;
                }
            }
            do {
                unsigned start_cost = c;
                int code = r[j++];
                if (!code) {
                    profile->failed = true;
                    return 0;
                }
                f += ((code & 7) + 1) * sx;
                int count = f >> 12;
                f &= 4095;
                if (clip && (m ? p < 0 : p >= 320)) {
                    c += 14;
                    j = end;
                    break;
                }
                c += 19 - (!count) + 2 * clip;
                int to = p + (m ? -count : count);
                if (clip && count) {
                    c += 3;
                    if (m ? to >= 320 : to <= 0) {
                        c += 2;
                        count = 0;
                    } else {
                        c += 6;
                        if (m ? p >= 320 : p < 0) {
                            c += m ? 3 : 1;
                            p = m ? 319 : 0;
                            if (m && to == 319) {
                                c -= 3;
                            }
                        }
                        if (m ? to < 0 : to > 320) {
                            c += 3;
                            j = end;
                            to = m ? -1 : 320;
                        }
                        count = m ? p - to : to - p;
                    }
                }
                c += 11 * count;
                if (!m && profile->target && !profile->lag && count &&
                    profile->target > start_cost - 5 && profile->target <= (unsigned)c - 7) {
                    unsigned at = start_cost - 5;
                    unsigned target = profile->target;
                    profile->lag = altar_group(&at, 10, target);
                    if (!profile->lag && target > (unsigned)c - 7 - 11 * count) {
                        unsigned xrun = (target - (c - 7 - 11 * count) - 1) % 11;
                        profile->lag = 30 + (xrun ? 10 - xrun : 0);
                    } else if (!profile->lag && clip && p >= 0 && target >= start_cost + 6 &&
                               target <= start_cost + 20) {
                        /* 118F0 tests the left boundary before joining
                         * the untrimmed path at 11900. */
                        profile->lag = 30 + start_cost + 20 - target;
                    } else if (!profile->lag && !clip) {
                        profile->lag = altar_group(&at, 7, target);
                        if (!profile->lag) {
                            profile->lag = 30;
                        }
                    }
                }
                /* 11960 tests the row end and reads the next code. */
                if (!m && !profile->lag && count && j < end &&
                    profile->target > (unsigned)c - 7 && profile->target <= (unsigned)c - 5) {
                    profile->lag = 30 + c - 5 - profile->target;
                }
                if (!m && !clip && count && j < end && r[j] &&
                    profile->target == (unsigned)c - 3) {
                    profile->lag = 30;
                }
                p = to;
                if (j == end) {
                    break;
                }
                c += 2;
                if (!r[j]) {
                    j++;
                    c += 2;
                    break;
                }
            } while (j < end);
        }
    }
    return c;
}

/* 11AF0 and 120A4 share the first two loads. Reconstruct only
 * unclipped spans. Return zero outside a recognized instruction group. */
/* Track the same source-pixel phase as the scaled cost loop below.
 * Each group ends at a recompiler accounting point. */
static unsigned castle_run_delay(unsigned target, bool grow, unsigned phase, unsigned scale,
                                  unsigned n, unsigned a, unsigned z, bool more) {
    unsigned pos = 0, lag;
#define KI_CLOCK_GROUP(cycles)                               \
    do {                                                     \
        if ((lag = altar_group(&pos, (cycles), target))) {   \
            return lag;                                      \
        }                                                    \
    } while (0)
    KI_CLOCK_GROUP(1);
    KI_CLOCK_GROUP(grow ? 1 : 2);
    /* In the shrinking path 120C8 branches to the byte load at
     * 120D8. Compare can interrupt before that load or after it,
     * when 120DC starts the source-pixel loop. */
    KI_CLOCK_GROUP(grow ? 11 : 10);
    if (!grow) {
        KI_CLOCK_GROUP(1);
    }
    if (grow) {
        KI_CLOCK_GROUP(2);
        KI_CLOCK_GROUP(1);
        KI_CLOCK_GROUP(1);
        KI_CLOCK_GROUP(6);
    }
    bool first = true;
    for (unsigned i = 0; i < n; ++i) {
        phase += scale;
        if (!grow) {
            if (phase < 4096) {
                KI_CLOCK_GROUP(7);
                continue;
            }
            KI_CLOCK_GROUP(8);
            if (first) {
                KI_CLOCK_GROUP(5);
            } else {
                KI_CLOCK_GROUP(2);
            }
        }
        if (first && a) {
            KI_CLOCK_GROUP(3);
            KI_CLOCK_GROUP(1);
            KI_CLOCK_GROUP(2);
            KI_CLOCK_GROUP(a == 2 ? 5 : 7);
            KI_CLOCK_GROUP(1);
            KI_CLOCK_GROUP(1);
        }
        if (grow) {
            if (first) {
                KI_CLOCK_GROUP(2);
            } else {
                KI_CLOCK_GROUP(1);
                KI_CLOCK_GROUP(2);
            }
            KI_CLOCK_GROUP(2);
            if (phase >= 8192) {
                KI_CLOCK_GROUP(4);
                KI_CLOCK_GROUP(i + 1 == n ? 6 : 4);
            } else {
                KI_CLOCK_GROUP(3);
                KI_CLOCK_GROUP(i + 1 == n ? 5 : 3);
            }
        } else {
            KI_CLOCK_GROUP(1);
            KI_CLOCK_GROUP(2);
        }
        first = false;
        phase &= 4095;
    }
    if (!grow) {
        KI_CLOCK_GROUP(3);
    }
    if (!first) {
        if (z) {
            KI_CLOCK_GROUP(5);
            KI_CLOCK_GROUP(1);
            KI_CLOCK_GROUP(2);
            KI_CLOCK_GROUP(z == 2 ? 5 : 7);
            KI_CLOCK_GROUP(1);
        } else {
            KI_CLOCK_GROUP(3);
        }
    }
    KI_CLOCK_GROUP(more ? 4 : 2);
#undef KI_CLOCK_GROUP
    return 0;
}

/* 11A98 and 12044 include partially visible mirrored runs on both sides. */
static unsigned castle_scaled_body(KiCastleDisplay *profile, const KiCastleSprite *o,
                                   const uint8_t *r, size_t bytes) {
    int s = o->scale * o->stretch >> 12;
    int x0 = (o->sx >> 8) * 16 + 2048;
    if (o->mirror) {
        x0 = (321 << 12) - 1 - x0;
    }
    x0 -= (int16_t)castle_word(r) * s;
    int y = (o->sy >> 8) * 16 + 2048 + (int16_t)castle_word(r + 2) * s;
    int left = x0 >> 12;
    int right = left + ((int)(castle_word(r + 4) & 65535) * s >> 12);
    if (y < 0) {
        return 42;
    }
    if (left >= 320 + o->mirror) {
        /* 108CC clamps the vertical origin before the horizontal reject. */
        return 103 - (s > 4096) + o->mirror + ((y >> 12) >= 240);
    }
    if (right <= 0) {
        return 109 + 2 * o->mirror + (left < 0) + ((y >> 12) >= 240) - (s > 4096);
    }
    if (!s || s == 4096 || (right > 320 && s >= 4096 && (left <= 0 || s >= 8192))) {
        profile->failed = true;
        return 0;
    }
    bool grow = s > 4096;
    unsigned c = (grow ? 170 : 163) + (left < 0) + 2 * (right > 320);
    if (o->mirror) {
        if (!left) {
            ++c;
        }
        /* The mirrored shrinking contact trail enters 12044 with
         * two fewer setup cycles than the growing variant. */
        c += (grow ? 5 : 3) - (right > 320);
    }
    /* The unclipped mirrored shrink setup reaches 10C04 after
     * the branch and delay slot at the end of the first row setup. */
    if (o->mirror && !grow && left > 0 && right <= 320 && (y >> 12) < 240 &&
        profile->target > 150 && profile->target <= 152) {
        profile->lag = 30 + 152 - profile->target;
    }
    int phase = (y & 4095) ^ 4095;
    size_t end = 8, j = 0, start = 0;
    int rows = (int)(castle_word(r + 4) >> 16) * s >> 12;
    /* 108BC rejects a sprite entirely above the visible area before
     * horizontal clipping and row decoding. Measured for shrinking bats. */

    if ((y >> 12) + 1 <= rows) {
        rows = (y >> 12) + 1;
        ++c;
    }
    int skipped = (y >> 12) - 239;
    /* 10B44 rejects strictly below the screen. At equality the
     * source still decodes every skipped row. */
    if (skipped > rows) {
        /* 10A80 takes the two-instruction right-edge clip before
         * the vertical reject. 10AD8 is a single mirrored store. */
        return 129 + !grow + 2 * o->mirror + (left < 0) + (2 - o->mirror) * (right > 320);
    }
    while (skipped > 0) {
        for (;;) {
            start = castle_next_row(profile, r, bytes, &end);
            if (profile->failed) {
                return 0;
            }
            phase += s;
            c += 6;
            if (phase > 4095) {
                break;
            }
        }
        for (;;) {
            c += 4;
            --rows;
            if (!--skipped) {
                phase -= 4096;
                break;
            }
            phase -= 4096;
            c += 4;
            if (phase <= 4095) {
                c += 2;
                break;
            }
        }
    }
    bool single_run =
        !profile->target && !o->headers_only && left >= (int)o->mirror && right <= 320;
    for (int row = 0; row < rows; ++row) {
        /* 11A98 and 12044 finish the previous row with the
         * line counter, phase decrement and source-row branch.
         * The return via 10D0C is already charged five cycles. */
        if (row && phase <= 4095 && profile->target > c - 5 && profile->target <= c + 3) {
            profile->lag = 30 + c + 3 - profile->target;
        }
        c += 22;
        bool repeated = phase > 4095;
        if (repeated) {
            if (!grow || !start) {
                profile->failed = true;
                return 0;
            }
            c -= 5;
            j = start;
        }
        while (phase <= 4095) {
            j = castle_next_row(profile, r, bytes, &end);
            if (profile->failed) {
                return 0;
            }
            phase += s;
            if (phase <= 4095) {
                c += 8;
            }
        }
        /* 12074..12084 reaches the shrinking row test at 12088. */
        if (!grow && !o->mirror && row && left > 0 && right <= 320 &&
            profile->target > c - 17 && profile->target <= c - 12) {
            profile->lag = 30 + c - 12 - profile->target;
        }
        /* On a fresh expanding row, 11AC4 loads the row size.
         * The following comparison and delay slot lead to 11ADC. */
        if (grow && row && !repeated && profile->target > c - 19 &&
            profile->target <= c - 12) {
            profile->lag = 30 + c - 12 - profile->target;
        }
        start = j;
        phase -= 4096;
        if (j == end) {
            c -= 4;
        } else if (grow) {
            c -= 2;
        }
        /* Most deck rows contain one opaque span. Without a Compare
         * target or clipping only its emitted width affects the loop. */
        if (single_run && end - j > 3 && r[j + 2] == end - j - 3) {
            unsigned n = r[j + 2], flags = r[j];
            unsigned phase_x = (x0 + r[j + 1] * s) & 4095;
            unsigned count = (phase_x + n * s) >> 12;
            unsigned edges = castle_edge(flags >> 1 & 3, 8) + castle_edge(flags >> 4 & 3, 6);
            c += 2 * o->mirror;
            if (grow) {
                c += 29 + 9 * n + 2 * count + edges;
            } else {
                c += 19 + 7 * n + (count ? 6 + 6 * count + edges : 0);
            }
            continue;
        }
        int f = x0 & 4095, x = left;
        while (j < end) {
            if (end - j < 3) {
                profile->failed = true;
                return 0;
            }
            int flags = r[j], n = r[j + 2];
            f += r[j + 1] * s;
            x += f >> 12;
            int start_phase = f & 4095;
            f = start_phase + n * s;
            int count = f >> 12;
            f &= 4095;
            j += 3 + (o->headers_only ? 0 : n);
            if (!n || j > end) {
                profile->failed = true;
                return 0;
            }
            unsigned lead = castle_edge(flags >> 1 & 3, 8), trail = castle_edge(flags >> 4 & 3, 6);
            if (grow && right > 320 && x + count >= 320 + o->mirror) {

                /* 11E04 skips a fully hidden run. Otherwise 11EB8
                 * exits as soon as the output reaches the right edge.
                 * Expansion can end partway through a source pixel.
                 * The mirrored branch at 11F6C keeps an exact fit
                 * on the ordinary path. A crossing exits at 11FE0. */
                if (x >= 320) {
                    c += 19 + 2 * o->mirror;
                } else {
                    /* 11E38..11E48 falls through to 11E4C when
                     * the visible run crosses the right edge. */
                    if (!o->mirror && profile->target > c + 25 && profile->target <= c + 30) {
                        profile->lag = 30 + c + 30 - profile->target;
                    }
                    int pixels = 320 - x, consumed = (pixels * 4096 - start_phase + s - 1) / s;
                    if (consumed <= 0 || consumed > n) {
                        profile->failed = true;
                        return 0;
                    }
                    c += 54 + 2 * o->mirror + 7 * (consumed - 1) + lead + 11 * (pixels - 1);
                }
                break;
            }
            if (!grow && o->mirror && (left <= 0 || right > 320)) {
                if (x > 320) {
                    c += 16;
                    break;
                }
                if (x + count > 320) {
                    int pixels = 321 - x;
                    int consumed = (pixels * 4096 - start_phase + s - 1) / s;
                    c += 31 + 7 * consumed + lead + 12 * (pixels - 1);
                    break;
                }
                c += 23 + 2 * (j != end) + 7 * n;
                if (count) {
                    c += 9 + (x > 0 ? 7 + lead : 0) + 11 * (count - 1);
                    if (x + count > 1) {
                        c += x > 0 ? count - 1 : x + count - 1;
                    }
                }
                if (x + count > 0) {
                    c += 3 + (x > 0 && count ? trail : castle_edge(flags >> 2 & 3, 6));
                }
                x += count;
                continue;
            }
            if (!grow && right > 320 && x + count >= 320) {
                if (x >= 320) {
                    c += 16;
                } else {
                    int pixels = 320 - x;
                    int consumed = (pixels * 4096 - start_phase + s - 1) / s;
                    if (consumed <= 0 || consumed > n) {
                        profile->failed = true;
                        return 0;
                    }
                    c += 31 + 7 * consumed + lead + 12 * (pixels - 1);
                }
                break;
            }
            unsigned from = c - 5;
            /* An expanding run that passes the right clip test
             * joins the same inner loop after 19 extra instructions. */
            bool tested = right > 320 && grow;
            /* 11AF0 loads the gap and flags, then the mirrored
             * expansion path executes two additional subtracts. */
            unsigned entry = c - 5;
            if (grow && profile->target > entry && profile->target <= entry + 13 + 2 * o->mirror) {
                unsigned offset = profile->target - entry;
                profile->lag = 30 + (offset <= 2 ? 0 : 13 + 2 * o->mirror - offset);
            }
            if (!grow && !o->mirror && left >= 0 && right <= 320 && profile->target == entry) {
                profile->lag = 30; /* 1209C jumps to the first run at 120A4. */
            }
            from += 19 * tested;
            /* 120D0 and 120D4 subtract the gap twice before the same
             * 120D8 source loop used in the non-mirrored case. */
            if (!grow && o->mirror && left > 0 && right <= 320 && !profile->lag &&
                profile->target > from + 16) {
                profile->lag = castle_run_delay(profile->target - from - 2, grow, start_phase, s,
                                                 n, flags >> 1 & 3, flags >> 4 & 3, j != end);
            }
            if (profile->target > from + 14 * tested && !profile->lag && !o->mirror &&
                left >= 0 && (right <= 320 || grow) && s < 8192) {
                profile->lag = castle_run_delay(profile->target - from, grow, start_phase, s, n,
                                                 flags >> 1 & 3, flags >> 4 & 3, j != end);
            }
            c += 2 * (j != end) + 2 * o->mirror;
            if (grow) {
                /* 11F2C mirrored output clips at column one. */
                if (left < (int)o->mirror && x <= 0) {
                    if (x + count <= 0) {
                        c += 34 + (j != end);
                        x += count;
                        continue;
                    }
                    c += 40 + 7 * n + 10 * count + x + count - o->mirror +
                         castle_edge(flags >> 2 & 3, 6);
                } else {
                    c += 29 + 19 * (left < (int)o->mirror || right > 320) + 11 * n +
                         2 * (count - n) + lead + trail;
                }
            } else if (left < 0 || right > 320) {
                /* The left-clipped shrinking path returns to 12248
                 * after testing the next destination against the edge.
                 * Follow the source accumulator only when the first
                 * sample emits and the run stays on one side of zero. */
                if (!o->mirror && left < 0 && right <= 320 && profile->target &&
                    !profile->lag && start_phase + s >= 4096 && (x >= 0 || x + count <= 0) &&
                    profile->target > entry + 31 && profile->target <= entry + 60 + 19 * n) {
                    unsigned pos = entry + 5 + 26 + (x >= 0 ? 7 + lead : 0);
                    int phase_x = start_phase + s - 4096;
                    for (int pixel = 1; pixel < n && profile->target > pos; ++pixel) {
                        pos += 7;
                        phase_x += s;
                        if (phase_x >= 4096) {
                            phase_x -= 4096;
                            pos += 11 + (x >= 0);
                            if (profile->target + 5 > pos && profile->target <= pos) {
                                profile->lag = 30 + pos - profile->target;
                            }
                        }
                    }
                }
                c += 23 + 7 * n;
                if (count) {
                    c += 9 + (x >= 0 ? 7 + lead : 0) + 11 * (count - 1);
                    if (x + count > 0) {
                        c += x >= 0 ? count - 1 : x + count;
                    }
                }
                if (x + count >= 0) {
                    c += 3 + (x >= 0 && count ? trail : castle_edge(flags >> 2 & 3, 6));
                }
            } else {
                c += 19 + 7 * n;
                if (count) {
                    c += 6 + 6 * count + lead + trail;
                }
            }
            x += count;
        }
    }
    return c;
}

/* 113E8 uses half the vertical increment and a fixed horizontal phase.
 * 1146C and 11498 handle gaps in the scaled shadow. */
static unsigned castle_shade_cost(KiCastleDisplay *profile, const KiCastleSprite *o,
                                  const uint8_t *r, size_t bytes, bool fighter, bool world) {
    /* 19460 already passes the projected scale on both axes. Its
     * shadows halve the row increment only, without fighter shear. */
    int sx = o->scale, s = world ? sx : sx >> 1;
    bool unit = fighter || (!world && sx == 4096);
    bool m = o->mirror;
    int dir = m ? -1 : 1;
    if (!sx && !world) {
        return 146;
    }
    int anchor = (o->sy + ((int64_t)o->height * (fighter ? 4608 : sx) >> 4)) >> 8;
    /* 019D4 selects a positive stride. 1082C and 109C4 reverse the
     * vertical origin and fractional shear together for those stages. */
    int origin = (((int16_t)castle_word(r + 2) - (world ? 0 : 4)) * s >> 12) * s;
    int y = anchor * 16 + 2048 + (profile->reflected ? origin : -origin);
    int avail = profile->reflected ? (y >> 12) + 1 : 240 - (y >> 12);
    if (avail <= 0) {
        return 48;
    }
    int shear = world ? 0 : ((o->x >> 8) - 400) * 256;
    int phase = (y & 4095) ^ (profile->reflected ? 4095 : 0);
    int x0 = (o->sx >> 8) * 16 + 2048 - dir * (int16_t)castle_word(r) * sx +
             (((4095 - phase) * shear) >> 16);
    int acc = x0 * 16;
    int rows = (int)(castle_word(r + 4) >> 16) * s >> 12;
    int extra = ((rows >> 1) * shear) >> 16;
    int w = (int)(castle_word(r + 4) & 65535) * sx >> 12;
    int left = (x0 >> 12) + (extra < 0 ? extra : 0) - (m ? w : 0);
    int right = (x0 >> 12) + (extra > 0 ? extra : 0) + (m ? 0 : w);
    int l = left < 0, b = right > 320 - m;
    bool clip = l || b;
    if (world) {
        /* 19460 submits even zero scales. Stale X and Y select
         * different early exits before the first span is decoded. */
        if (!profile->reflected || m || fighter) {
            profile->failed = true;
            return 0;
        }
        if (left >= 320 || right <= 0) {
            return (left >= 320 ? 151 : 158) + (sx < 4096) + ((y >> 12) >= 240);
        }
        if ((y >> 12) - rows >= 240) {
            return 178 + (sx < 4096) + l + 2 * b;
        }
        if (s < 2 || s >= 8192) {
            profile->failed = true;
            return 0;
        }
    }
    unsigned c = 214 + 4 * world + (sx < 4096) + 2 * (extra >= 0) + (avail <= rows) + m * 8;
    if (m) {
        /* 10A14 jumps straight to the mirrored path for nonnegative shear.
         * Negative shear falls through 10A24 and 10A30 instead. */
        c += l + b;
        if (extra >= 0) {
            c -= 5;
        }
    } else {
        c += l + 2 * b;
    }
    if (left >= 320 || right <= 0) {
        if (fighter && !m && right <= 0 && extra < 0 && unit && !profile->reflected) {
            return 154;
        }
        return (left >= 320 ? 150 : 157) + (sx < 4096) + 2 * (extra >= 0);
    }
    size_t end = 8;
    int skip = world ? (y >> 12) - 239 : 0;
    for (int row = 0; row < rows && row < avail; row++) {
        c += 22;
        size_t j;
        bool repeated = false;
        for (;;) {
            if (end + 1 >= bytes - 5) {
                return c - 3 * unit + 10 * ((4095 - phase) / (s >> 1));
            }
            j = castle_next_row(profile, r, bytes, &end);
            if (profile->failed) {
                return 0;
            }
            /* 113F4..1140C enters the next mirrored shadow row. */
            if (fighter && unit && !world && !repeated && m && !clip && row &&
                profile->target > c - 30 &&
                profile->target <= c - 23) {
                profile->lag = 30 + c - 23 - profile->target;
            }
            /* 11418 reads the row size and branches on the source
             * phase before advancing to the first visible span. */
            if (fighter && profile->target > c - 23 && profile->target <= c - 15) {
                unsigned step = profile->target - (c - 23);
                profile->lag = 30 + (step <= 2 ? 2 : 8) - step;
            }
            /* A repeated source row reaches 11418 via the two
             * instructions at 1139C after the phase branch. */
            if (!unit && !world && repeated && profile->target > c - 22 &&
                profile->target <= c - 20) {
                profile->lag = 30 + c - 20 - profile->target;
            }
            /* A shrinking trail can consume another row after a
             * repeated source. Its 11418 load pair ends at 11420. */
            if (!fighter && !unit && !world && !clip && !m && repeated &&
                profile->target > c && profile->target <= c + 2) {
                profile->lag = 30 + c + 2 - profile->target;
            }
            phase += s >> 1;
            if (phase > 4095) {
                break;
            }
            repeated = true;
            c += 10;
        }
        /* The last repeated row advances through 11438 to 1143C.
         * A visible trail then reaches the gap dispatcher at 11460. */
        if (!fighter && !world && !m && !clip && !unit && repeated && j < end &&
            profile->target > c - 11 && profile->target <= c - 2) {
            profile->lag = 30 + c - 2 - profile->target;
        }
        if (fighter && !world && !m && !clip && unit && repeated &&
            profile->target > c - 21 && profile->target <= c - 14) {
            profile->lag = 30 + c - 14 - profile->target;
        }
        phase -= 4096;
        if (row < skip) {
            /* 11448 still advances the shadow row and its shear,
             * but omits the visible spans until the anchor enters. */
            c += 19;
            continue;
        }
        c += 16;
        int x = acc >> 16, f = (x0 & 4095) ^ (m ? 4095 : 0);
        acc += shear;
        if (j < end) {
            c += 5;
        }
        size_t first_span = j;
        while (j < end) {
            if (end - j < 3) {
                profile->failed = true;
                return 0;
            }
            bool first = j == first_span;
            f += r[j + 1] * sx;
            x += dir * (f >> 12);
            f = (f & 4095) + r[j + 2] * sx;
            int n = f >> 12;
            f &= 4095;
            j += 3 + r[j + 2];
            if (j > end) {
                profile->failed = true;
                return 0;
            }
            if (!n) {
                c += 30 - clip + 2 * (j < end);
                continue;
            }
            int target = x + dir * n;
            bool trim = false;
            if (clip) {
                if (m ? x < 0 : x >= 320) {
                    c += 25 - 15 * unit;
                    break;
                }
                if (m ? x >= 320 : x < 0) {
                    if (m ? target >= 320 : target <= 0) {
                        c += 32 - 15 * unit + 2 * (j < end);
                        x = target;
                        continue;
                    }
                    trim = m;
                    c += 5;
                    x = m ? 319 : 0;
                }
                if (m ? target < 0 : target > 320) {
                    n = m ? x + 1 : 320 - x;
                    c += 3 + m;
                } else {
                    n = dir * (target - x) + trim;
                }
            }
            c += (unit ? 7 : 22) + 8 * clip + 2 * (j < end);
            if (n <= 0) {
                profile->failed = true;
                return 0;
            }
            unsigned run = castle_span_work(profile, x, n, m);
            if (profile->target && !profile->failed) {
                /* The cost above includes the branch to the next span.
                 * 1159C performs the leading blend. Long fighter runs
                 * then repeat a load and a five-instruction group. */
                unsigned cursor = c - 2 * (j < end);
                /* 1153C..11564 checks the clipped leading pixel
                 * before the right-edge test at 11568. */
                if (!fighter && !m && clip && !unit && first && x > 0 && x + n == 320 &&
                    profile->target > cursor - 38 && profile->target <= cursor - 26) {
                    profile->lag = 30 + cursor - 26 - profile->target;
                }
                if (!fighter && !m && !clip && profile->target > cursor - 20 &&
                    profile->target <= cursor - 14) {
                    profile->lag = 30 + cursor - 14 - profile->target;
                }
                /* In a clipped shadow the last aligned block ends
                 * with the five instructions before 115F0. */
                if (!fighter && !world && !m && clip && first && n > 8 &&
                    profile->target > cursor + run - 38 && profile->target <= cursor + run - 33) {
                    profile->lag = 30 + cursor + run - 33 - profile->target;
                }
                if (fighter && !m) {
                    unsigned due = profile->target;
                    unsigned tail = cursor + run - 25;
                    /* 1159C..115B0 blends the leading pixel. The
                     * final store at 11618 precedes the row test. */
                    if (due == cursor - 23) {
                        profile->lag = 30; /* 11598 loads the first pixel. */
                    }
                    if (due > cursor - 23 && due <= cursor - 17) {
                        profile->lag = 30 + cursor - 17 - due;
                    }
                    if (due > tail - 6 && due <= tail) {
                        profile->lag = 30 + tail - due;
                    }
                    /* The row change at 113CC updates the shear
                     * before the next vertical bounds test. */
                    if (j == end && row + 1 < rows && due > tail + 7 && due <= tail + 14) {
                        profile->lag = 30 + tail + 14 - due;
                    }
                }
                if (fighter && m && !clip && n > 8) {
                    unsigned due = profile->target;
                    /* A nonempty row in 11438..11460 reaches the gap
                     * dispatcher, then 116DC reads the leading pixel. */
                    if (first && due > cursor - 43 && due <= cursor - 33) {
                        profile->lag = 30 + cursor - 33 - due;
                    }
                    /* 11734 finishes a mirrored run with a partial
                     * word load followed by four cycles to 11748. */
                    unsigned finish = cursor + run - 31;
                    if (due > finish - 4 && due <= finish) {
                        profile->lag = 30 + finish - due;
                    }
                    if (due >= cursor - 24 && due <= cursor - 8) {
                        unsigned at = cursor - 25, delay;
                        if ((delay = altar_group(&at, 1, due)) ||
                            (delay = altar_group(&at, 6, due)) ||
                            (delay = altar_group(&at, 1, due)) ||
                            (delay = altar_group(&at, 6, due)) ||
                            (delay = altar_group(&at, 2, due))) {
                            profile->lag = delay;
                        }
                    }
                }
                /* Scaled orbit shadows pay the three extra cycles
                 * included in the return total before the blend. */
                cursor += 3 * !unit;
                if ((fighter || (!m && !clip && !unit)) && n > 8 &&
                    profile->target > cursor - 8 &&
                    profile->target <= cursor - 8 + run - 28) {
                    unsigned k = (profile->target - (cursor - 8) - 1) % 6;
                    profile->lag = 30 + (k ? 5 - k : 0);
                }
            }
            c += run;
            x += dir * n;
        }
    }
    return c + 3 - 3 * unit;
}

enum KiCastleDisplayMode { KI_CASTLE_SHADE, KI_CASTLE_BODY, KI_CASTLE_GLOW };

typedef struct {
    const uint8_t *data;
    unsigned bytes;
} KiClockSpriteFrame;

static unsigned castle_frame_cost(KiCastleDisplay *profile, unsigned slot,
                                  enum KiCastleDisplayMode mode, KiCastleSprite o, int stretch_y,
                                  KiClockSpriteFrame sprite, bool additive) {
    const uint8_t *r = sprite.data;
    unsigned bytes = sprite.bytes;
    if (!r || bytes < 8) {
        profile->failed = true;
        return 0;
    }
    /* 107A8 still dispatches an invisible bat. An interior anchor
     * reaches the empty row loop instead of the left clipping exit. */
    if (!o.scale && slot >= 6 && slot <= 8 && !o.sx && !o.sy &&
        (profile->banks->retained_bats & (1u << (slot - 6)))) {
        return mode == KI_CASTLE_SHADE ? 220 : 163;
    }
    unsigned cost;
    if (mode == KI_CASTLE_SHADE) {
        cost = castle_shade_cost(profile, &o, r, bytes, slot < 2, false);
    } else if (additive) {
        int sy = o.scale * stretch_y >> 12;
        o.scale = o.scale * o.stretch >> 12;
        cost = castle_add_cost(profile, &o, r, bytes, sy);
    } else if (o.scale == 4096 && o.stretch == 4096) {
        cost = castle_regular(profile, &o, r, bytes);
    } else {
        if (stretch_y != (int)o.stretch) {
            profile->failed = true;
            return 0;
        }
        cost = castle_scaled_body(profile, &o, r, bytes);
    }

    return cost;
}

static unsigned castle_display_call(KiCastleDisplay *profile, unsigned slot,
                                    enum KiCastleDisplayMode mode, KiCastleSprite o, int stretch_y,
                                    const uint8_t *raw, unsigned bytes, unsigned frame,
                                    bool additive) {
    if (!raw || bytes < 8 || !frame || frame > raw[2] || raw[2] > (bytes - 8) / 4) {
        profile->failed = true;
        return 0;
    }
    unsigned off = castle_word(raw + 4 + 4 * frame);
    if (off > bytes - 8) {
        profile->failed = true;
        return 0;
    }
    const uint8_t *r = raw + off;
    unsigned end = bytes;
    if (mode == KI_CASTLE_SHADE && frame != raw[2]) {
        end = castle_word(raw + 8 + 4 * frame);
        if (end > bytes || end < off + 8) {
            profile->failed = true;
            return 0;
        }
    }
    return castle_frame_cost(profile, slot, mode, o, stretch_y, (KiClockSpriteFrame){r, end - off},
                             additive);
}

static const uint8_t *castle_span(const KiClockBank *bank, size_t off, size_t bytes) {
    if (off > bank->size || bytes > bank->size - off) {
        return NULL;
    }
    if (bank->read) {
        return bank->read(bank->context, off, bytes);
    }
    return bank->data ? bank->data + off : NULL;
}

/* The second read may invalidate the directory. Aliases share a physical
 * frame, so a logical successor cannot be used as the byte limit. */
static KiClockSpriteFrame castle_fighter_frame(KiCastleDisplay *profile, const KiFighterGroup *g,
                                               bool glow, unsigned frame) {
    const KiClockBank *bank = glow ? &profile->banks->glow : &profile->banks->stream;
    unsigned header = 8 + 4u * g->frames;
    if (frame && frame <= g->frames && g->frames <= UINT8_MAX && header <= g->bytes &&
        g->offset <= bank->size && g->bytes <= bank->size - g->offset) {
        const uint8_t *dir = castle_span(bank, g->offset, header);
        unsigned off;
        unsigned len = ki_fighter_frame_span(dir, g->frames, g->bytes, frame, &off);
        if (len) {
            const uint8_t *data = castle_span(bank, (size_t)g->offset + off, len);
            if (data) {
                return (KiClockSpriteFrame){data, len};
            }
        }
    }
    profile->failed = true;
    return (KiClockSpriteFrame){0};
}

static const uint8_t *castle_effect_data(KiCastleDisplay *profile, unsigned type, unsigned group,
                                         unsigned *bytes) {
    const uint8_t *fx_bank = profile->banks->effects.data;
    const uint8_t *raw = ki_sabrewulf_trail_group;
    unsigned size = sizeof ki_sabrewulf_trail_group;
    if (type == 17 && group == 57) {
        raw = ki_blood_group_57;
        size = sizeof ki_blood_group_57;
    } else if (group != 62) {
        const KiEffectGroup *bank = NULL;
        for (unsigned j = 0; j < sizeof ki_effect_groups / sizeof *ki_effect_groups; j++) {
            if (ki_effect_groups[j].group == group) {
                bank = &ki_effect_groups[j];
            }
        }
        if (!bank || bank->offset + bank->bytes > KI_FX_BYTES) {
            profile->failed = true;
            return NULL;
        }
        raw = fx_bank + bank->offset;
        size = bank->bytes;
    }
    *bytes = size;
    return raw;
}

/* The first block of a cinematic replaces the ordinary group.
 * Resolve it identically for drawing and for interrupt timing. */
static const KiFighterGroup *castle_body_group(const KiGame *g, unsigned ch, unsigned group) {
    if (ch >= KI_FIGHTER_ASSET_CHARACTERS || group >= 200) {
        return NULL;
    }
    unsigned index = g->combat.finishing.groups[ch][group];
    if (!index) {
        return ki_fighter_body_group(ch, group);
    }
    if (index > 25 || ki_cinematics[ch][index - 1].group != group) {
        return NULL;
    }
    return &ki_cinematics[ch][index - 1].body;
}

static void planar_display_work(KiCastleDisplay *profile, const KiGame *g) {
    /* Fixed work includes the two 2424 calls and the 32 priority slots. */
    bool layered = clock_layered_stage(g->simulation.stage);
    bool roof = clock_rooftop_stage(g->simulation.stage);
    unsigned first = 18, second = 4473;
    unsigned base;
    unsigned *color = profile->work->color_work;
    for (unsigned i = 2; i < 6; ++i) {
        profile->work->shade[i].length = 0;
    }
    if (layered) {
        /* Both rope sprite calls are charged separately. */
        second += 480 + (g->simulation.fighters[0].projection_scale <
                         g->simulation.fighters[1].projection_scale);
    }
    for (unsigned i = 0; i < 2; i++) {
        base = second;
        const KiFighter *f = &g->simulation.fighters[i];
        KiFighterVisual v = ki_game_visual(g, i);
        if (f->character >= KI_FIGHTER_ASSET_CHARACTERS || v.group >= 200 ||
            (roof      ? (f->projection_scale < 4 || f->projection_scale > 8192)
             : layered ? (f->projection_scale < 512 || f->projection_scale > 4096)
                       : f->projection_scale != 4096)) {
            profile->failed = true;
            return;
        }
        const KiFighterGroup *b = castle_body_group(g, f->character, v.group);
        if (!b) {
            profile->failed = true;
            return;
        }
        KiClockSpriteFrame raw;
        KiCastleSprite o = {.x = roof ? (int32_t)(0u - (uint32_t)f->x_q8) : f->x_q8,
                            .sx = f->screen_x_q16,
                            .sy = f->screen_y_q16,
                            .height = f->shadow_height_q8,
                            .scale = f->projection_scale,
                            .stretch = 4096,
                            .mirror = f->facing < 0};
        /* 1920 checks height in two-pixel units, 1930 caps the shear adjustment. */
        first += 156 + 3 * (o.height >= 8192) + (o.height >= 47104) - 2 * (v.frame == 1) -
                 (v.frame == b->frames);
        unsigned shade_start = first;
        KiCastleSprite shade = o;
        if (layered || roof) {
            /* 1938 keeps the height adjustment only on stage five. Full scale
             * uses the short span loop even on a projected stage. */
            int adjust = (o.height >> 9) - 16;
            int factor = roof ? 288 : 196 + (adjust < 0 ? 0 : adjust > 76 ? 76 : adjust);
            shade.sy += (int64_t)o.height * ((factor * o.scale) >> 8) >> 4;
            shade.height = 0;
        }
        /* At unit scale the two normal calls depend only on this pose,
         * the shear, screen position, height, facing and reflection.
         * All moving layers and all glow calls take the original path. */
        KiClockBodyCost *cached = NULL;
        if (!layered && !roof && profile->banks->body_cache) {
            unsigned slot = ((b->offset >> 4) + v.frame) % 32;
            cached = &profile->banks->body_cache->entries[slot];
        }
        if (cached && cached->group == b && cached->frame == v.frame && cached->x == o.x &&
            cached->sx == o.sx && cached->sy == o.sy && cached->height == o.height &&
            cached->mirror == o.mirror && cached->reflected == profile->reflected) {
            first += cached->shade;
            second += 256 + cached->body;
        } else {
            raw = (KiClockSpriteFrame){0};
            if (profile->banks->body_frame && !g->combat.finishing.groups[f->character][v.group]) {
                raw.data =
                    profile->banks->body_frame(i, f->character, v.group, v.frame, &raw.bytes);
            }
            if (!raw.data) {
                raw = castle_fighter_frame(profile, b, false, v.frame);
            }
            unsigned shadow =
                castle_frame_cost(profile, (roof || layered) && o.scale != 4096 ? 2 : i,
                                  KI_CASTLE_SHADE, shade, 4096, raw, false);
            unsigned body = castle_frame_cost(profile, i, KI_CASTLE_BODY, o, 4096, raw, false);
            first += shadow;
            second += 256 + body;
            if (cached && !profile->failed) {
                *cached = (KiClockBodyCost){b,      v.frame,  o.x,      o.sx,
                                            o.sy,   o.height, o.mirror, profile->reflected,
                                            shadow, body};
            }
        }
        if (v.glow) {
            if (i != 1 || v.glow >= 200) {
                profile->failed = true;
                return;
            }
            b = ki_fighter_glow_group(f->character, v.glow);
            raw = castle_fighter_frame(profile, b, true, v.frame);
            second += 89 - 2 * (v.frame == 1) +
                      castle_frame_cost(profile, i, KI_CASTLE_GLOW, o, 4096, raw, true);
        }
        profile->work->shade[i].length = 0;
        if (first <= UINT16_MAX) {
            profile->work->shade[i].start = shade_start;
            profile->work->shade[i].length = first - shade_start;
        }
        color[i] = second - base + 28;
    }
    /* 1A84..1AF8 spends 24 cycles even on empty effect slots.
     * Fighter slots also visit the four-instruction priority swap. */
    for (unsigned i = 2; i < 32; color[i++] = second - base + 24) {
        base = second;
        const KiEffect *e = &g->effects.actors[i];
        unsigned type = e->type, group = e->group, frame = e->frame;
        if (!type || type == 16 || type == 20) {
            first += 7 + 7 * (type == 16) + 13 * (type == 20);
            continue;
        }
        /* 16C4..16D0 substitutes frame one when a later emitter
         * reuses an earlier slot after its update has passed. */
        if (type == 17 && !frame) {
            if (group != 1 && group != 51) {
                profile->failed = true;
                return;
            }
            frame = 1;
            /* Combined extra lookup and draw work for the two
             * uninitialized poses, measured through 1308. */
            first += group == 1 ? 20 : 4;
        }
        KiCastleSprite o = {.x = e->x,
                            .sx = e->sx,
                            .sy = e->sy,
                            .height = e->shadow_height,
                            .scale = e->scale,
                            .stretch = e->stretch_x ? e->stretch_x : 4096,
                            .mirror = e->facing < 0};
        unsigned sy = e->stretch_y ? e->stretch_y : 4096;
        if (type == 22 && g->simulation.stage == KI1_STAGE_MOUNTAIN_TEMPLE) {
            if (group != 2 || e->character != KI_CHARACTER_GLACIUS || e->glow != 96) {
                profile->failed = true;
                return;
            }
            const KiFighterGroup *b = ki_fighter_body_group(KI_CHARACTER_GLACIUS, group);
            KiClockSpriteFrame raw = castle_fighter_frame(profile, b, false, frame);
            first += 89 - 2 * (frame == 1) - (frame == b->frames);
            second += 268 + castle_frame_cost(profile, i, KI_CASTLE_BODY, o, sy, raw, true);
            continue;
        }
        if (g->simulation.stage == KI1_STAGE_CASTLE_INTERIOR && i < 6) {
            if (type != (i == 5 ? 24 : 23)) {
                profile->failed = true;
                return;
            }
            first += i == 5 ? 86 : 83 - 2 * (frame == 1);
            second += 256;
            const uint8_t *runs = profile->banks->castle_runs;
            if (!runs) {
                profile->failed = true;
                return;
            }
            unsigned offset = i == 5 ? castle_word(runs + 4) : 0;
            if (offset >= sizeof ki_castle_runs || (i == 5 && (frame != 1 || e->scale != 4096))) {
                profile->failed = true;
                return;
            }
            o.stationary = i == 5;
            o.headers_only = true;
            second +=
                castle_display_call(profile, i, KI_CASTLE_BODY, o, sy, runs + offset,
                                    sizeof ki_castle_runs - offset, frame, false);
            continue;
        }
        if (type == 18) {
            if (group == 74 && e->character == KI_CHARACTER_FULGORE && e->glow == group) {
                const KiFighterGroup *b = ki_fighter_body_group(e->character, group);
                const KiFighterGroup *glow = ki_fighter_glow_group(e->character, group);
                first += 89 - 2 * (frame == 1) - (frame == b->frames);
                second += 268 + 82 - 2 * (frame == 1);
                second += castle_frame_cost(profile, i, KI_CASTLE_GLOW, o, sy,
                                            castle_fighter_frame(profile, glow, true, frame), true);
                second += castle_frame_cost(profile, i, KI_CASTLE_BODY, o, sy,
                                            castle_fighter_frame(profile, b, false, frame), false);
                continue;
            }
            if (group != 150 && group != 85) {
                profile->failed = true;
                return;
            }
            const KiFighterGroup *b = ki_fighter_body_group(KI_CHARACTER_SABREWULF, group);
            KiClockSpriteFrame raw = castle_fighter_frame(profile, b, false, frame);
            first += 152 - 2 * (frame == 1) - (frame == b->frames);
            unsigned shade = castle_frame_cost(profile, i, KI_CASTLE_SHADE, o, sy, raw, false);
            if (i >= 6 && i <= 9 && group == 150 && first <= UINT16_MAX && shade <= UINT16_MAX) {
                profile->work->shade[i - 4].start = first;
                profile->work->shade[i - 4].length = shade;
            }
            first += shade;
            second += 268;
            if (group == 85) {
                b = ki_fighter_glow_group(KI_CHARACTER_SABREWULF, group);
                raw = castle_fighter_frame(profile, b, true, frame);
                second += 82 - 2 * (frame == 1) +
                          castle_frame_cost(profile, i, KI_CASTLE_GLOW, o, sy, raw, true);
            } else {
                second += castle_frame_cost(profile, i, KI_CASTLE_BODY, o, sy, raw, false);
            }
            continue;
        }
        unsigned size;
        const uint8_t *raw = castle_effect_data(profile, type, group, &size);
        if (!raw) {
            return;
        }
        /* 1760 walks the group list. The first and last frames shorten 1794..17C0. */
        if (type != 17 && type != 21 && type != 26 && type != 29) {
            profile->failed = true;
            return;
        }
        if (group != 1 && group != 6 && group != 10 && group != 51 && group != 54 && group != 56 &&
            group != 57 && group != 62) {
            profile->failed = true;
            return;
        }
        unsigned lookup = group == 1    ? 76
                          : group == 6  ? 82
                          : group == 10 ? 94
                          : group == 51 ? 118
                          : group == 54 ? 124
                          : group == 56 ? 136
                          : group == 57 ? 142
                                        : 106;
        first += lookup - 2 * (frame == 1) - (frame == raw[2]);
        bool flash = type == 21 || type == 26;
        second += 256 + 12 * (group != 62 && group != 6) + 8 * flash;
        second += castle_display_call(profile, i, KI_CASTLE_BODY, o, sy, raw, size, frame, flash);
    }
    profile->work->display = first + second;
}

/* 19B0..19D4 selects the shadow stride. The final field is the
 * 1460 nameplate work for Combo and the selected opponent. */
typedef struct {
    bool reflected;
    int setup;
    unsigned labels;
} KiPlanarDisplay;

static KiPlanarDisplay planar_display_profile(unsigned stage) {
    switch (stage) {
    case KI1_STAGE_CANYON:
        return (KiPlanarDisplay){false, 0, 14573};
    case KI1_STAGE_COLISEUM:
        return (KiPlanarDisplay){false, 0, 13968};
    case KI1_STAGE_CASTLE_INTERIOR:
        return (KiPlanarDisplay){false, 0, 14526};
    case KI1_STAGE_MOUNTAIN_TEMPLE:
        return (KiPlanarDisplay){true, -4, 14342};
    case KI1_STAGE_TIGER_SHRINE:
        return (KiPlanarDisplay){true, 2, 13388};
    case KI1_STAGE_ALTAR:
        return (KiPlanarDisplay){true, 6, 13924};
    case KI1_STAGE_LAVA_BRIDGE:
        return (KiPlanarDisplay){false, 0, 13968};
    case KI1_STAGE_INDUSTRIAL_WAREHOUSE:
        return (KiPlanarDisplay){false, 0, 14424};
    default:
        return (KiPlanarDisplay){0};
    }
}

static void castle_display_work(KiCastleDisplay *profile, const KiGame *g) {
    KiPlanarDisplay layout = planar_display_profile(g->simulation.stage);
    if (!clock_active_pair(g) || !layout.labels) {
        profile->failed = true;
        return;
    }
    profile->reflected = layout.reflected;
    planar_display_work(profile, g);
    if (!profile->failed) {
        profile->work->display += layout.setup;
    }
}

static unsigned castle_label_work(KiCastleDisplay *profile, const KiComboGlyph *glyph,
                                  unsigned scale, unsigned y) {
    return castle_cost_at(profile, profile->banks->combo.data + glyph->offset, glyph->bytes, scale,
                          false, y);
}

/* B66C through B7B4. The timer is already decremented on entry here. */
static unsigned castle_combo_work(KiCastleDisplay *profile, unsigned timer, unsigned hits,
                                  unsigned due) {
    /* The ordinary rating table and single digit cover 3..9. */
    if (hits < 3 || hits > 9 || timer >= 160) {
        profile->failed = true;
        return 0;
    }
    if (timer <= 48) {
        return 92;
    }
    unsigned n = 160 - timer;
    if (n > 28) {
        n = 28;
    }
    unsigned y = n * (1280 - 28 * (n - 1));
    unsigned index = (159 - timer) & ~1u;
    unsigned id = ki_combo_flight[index + 1], scale = 32 * ki_combo_flight[index];
    unsigned c = 135;
    /* B704 queues the voice once. Its device service and the second
     * READY voice below use measured single-command durations. */
    if (timer == 136) {
        c += 10269;
    }
    if (timer < 132) {
        c += 45 + castle_label_work(profile, &ki_combo_rating[ki_combo_rating_ids[hits - 3]],
                                    id == 16 ? scale : 4096, 58 * 256);
    }
    if (timer < 113) {
        c += 83 + castle_label_work(profile, &ki_combo_digits[10], 4096, 72 * 256) +
             castle_label_work(profile, &ki_combo_digits[hits], 4096, 72 * 256);
    }
    if (id < KI_COMBO_FLYING_COUNT) {
        const KiComboGlyph *b = &ki_combo_flying[id];
        KiCastleSprite o = {.sx = 240 << 16, .sy = (int)y << 8, .scale = scale};
        /* BC54 dispatches the flying layer after rating and digits.
         * c includes the fixed return path, accounted for by the caller. */
        if (due > c) {
            profile->target = due - c;
        }
        c += castle_add_cost(profile, &o, profile->banks->combo.data + b->offset, b->bytes, scale);
    } else {
        if (id != 16) {
            profile->failed = true;
            return 0;
        }
        c -= 26;
        if (timer < 52) {
            c += 38;
        }
    }
    return c;
}

/* 234E8 treats free play as sufficient credit. Setting the credit
 * operands and testing Start takes six extra cycles even while hidden.
 * When visible, 236A8 selects PRESS START (23) instead of INSERT COIN
 * (24), adding five instructions and 272 cycles in the text renderer. */
static inline unsigned castle_prompt_work(const KiCastleBanks *banks, unsigned pass) {
    bool visible = ((banks->initial_prompt + pass) & 31) >= 13;
    return 6 * banks->freeplay + (3430 + (5 + 272) * banks->freeplay) * visible;
}

static void castle_hud_pass(KiCastleDisplay *profile, const KiGame *g, unsigned t,
                            unsigned last_round, unsigned last_timer, unsigned last_clock) {
    unsigned round = g->combat.round_ticks;
    if (round > 111) {
        profile->failed = true;
        return;
    }
    unsigned intro = 10;
    if (round || last_round) {
        unsigned age = 111 - round;
        unsigned scale = age < 26 ? age * 160 : 4096;
        unsigned y = 84 * 256;
        if (age >= 95) {
            scale = round * 256;
            y = round * 1344;
        }
        intro = 8 + 205 + 47 + (age >= 26) + (age >= 94) + 9 * (age >= 95) +
                (10274 + (t == age)) * (age == 31) + 21 +
                castle_label_work(profile, &ki_combo_ready[age >= 94], scale, y) + 8;
    }
    const KiAnnouncerState *a = &g->combat.announcer;
    /* The second-bar music change adds a cycle before B66C, after
     * the optional prompt. It shifts the score digits and both bars. */
    unsigned scores = 11096 + castle_prompt_work(profile->banks, t + 1) + !!(a->music_flags & 4);
    if (a->timer[0]) {
        profile->failed = true;
        return;
    }
    if (a->timer[1] || last_timer) {
        scores += castle_combo_work(profile, a->timer[1], a->count[1], 0);
    }
    /* Before full scale the common bar setup is even. At full
     * scale the shared odd cycle survives the two half-width sums. */
    unsigned life = t >= 32;
    for (unsigned i = 0; i < 2; i++) {
        const KiHudPlayer *p = &g->hud.players[i];
        life += castle_bars(profile, t, p->display_q8) / 2 + 100 * p->flash_tip + 2 * p->second_bar;
        if (p->life_q8 <= 8192) {
            life += 5 + 3 * !!(t & 4);
        }
        /* The danger cap takes the longer test on every life row
         * and skips two instructions in the dark pulse phase. */
        if (p->danger_tip && p->display_q8 >= 128) {
            life += 7 * ((t & 4) ? 7 : 9);
        }
        if (p->display_q8 < 128) {
            if (p->life_q8) {
                profile->failed = true;
                return;
            }
            life -= 7 * 6;
        }
    }
    unsigned clock = g->match_clock;
    /* C13C..C158 repeats all eight instructions for each borrowed byte,
     * including a decimal carry across the ones digit at 90 -> 89. */
    unsigned borrow = 0;
    for (unsigned word = last_clock; word && !(word & 255); word >>= 8) {
        borrow += 8;
    }
    unsigned timer = 387 + 3 * (t < 34) + borrow +
                     castle_clock_glyph(profile, t, clock >> 16) +
                     castle_clock_glyph(profile, t, (clock >> 8) & 255);
    if (g->combat.danger_lock) {
        /* C094 jumps to C334, skipping the remaining two checks
         * and the C0BC..C164 clock decrement. */
        timer -= 37 + borrow;
    }
    profile->work->intro = intro;
    profile->work->scores = scores;
    profile->work->hud = intro + scores + life + 10 + timer + 1293;
}

static inline bool ki_castle_display_time(const KiCastleBanks *banks, KiClockWork *work,
                                          const KiGame *before, const KiGame *after,
                                          unsigned render, uint32_t *duration) {
    if (!banks || banks->initial_prompt >= 32 || !banks->effects.data ||
        banks->effects.size < KI_FX_BYTES || !banks->hud.data || banks->hud.size < KI_HUD_BYTES ||
        !banks->combo.data || banks->combo.size < KI_COMBO_BYTES) {
        return false;
    }
    KiCastleDisplay display = {.banks = banks, .work = work};
    castle_display_work(&display, after);
    if (display.failed) {
        return false;
    }
    castle_hud_pass(&display, after, before->simulation.tick, before->combat.round_ticks,
                    before->combat.announcer.timer[1], before->match_clock);
    if (after->simulation.stage != KI1_STAGE_CASTLE_INTERIOR) {
        if (work->hud < 14526) {
            return false;
        }
        work->hud = work->hud - 14526 + planar_display_profile(after->simulation.stage).labels;
    }
    unsigned pulse = after->combat.announcer.danger_dialog;
    if (pulse || before->combat.announcer.danger_dialog) {
        if (after->combat.finishing.tint || after->combat.finishing.tint_target) {
            return false;
        }
        /* 181C..1844 folds the pre-decrement pulse, then 153C walks
         * the entire screen in groups of four pixels. D040 stores
         * the decremented byte between the nameplates and timer. */
        work->display += 9 + 29 + 2 + 19200 * 13 + (((pulse + 1) & 63) >= 32);
        work->hud += 3;
    }
    uint64_t total =
        (uint64_t)render + work->display + work->hud +
        (clock_layered_stage(after->simulation.stage) ? 25 : 1477) +
        3 * (after->combat.announcer.suppression || before->combat.announcer.suppression);
    if (display.failed || total > UINT32_MAX) {
        return false;
    }
    *duration = total;
    return true;
}

/* Projection at 1A1B4 always writes the scale. On rejection the X/Y
 * stores are skipped, so zero-scale sprites still take the clip paths
 * selected by the previous occupant of this packed projection entry. */
static uint8_t planar_clip_class(int32_t sx, int32_t sy) {
    int x = ((sx >> 8) + 128) >> 8, y = ((sy >> 8) + 128) >> 8;
    if (y < 0) {
        return 1;
    }
    if (x >= 320) {
        return 0; /* unqualified right reject at zero scale */
    }
    unsigned column = x < 0 ? 0 : x == 0 ? 1 : 2;
    return 2 + column + 3 * (y >= 240);
}

static inline bool planar_particle_time(const KiCastleBanks *banks, const KiGame *g,
                                        KiArcadeAiProjection *history, uint32_t *duration) {
    const KiSimulation *s = &g->simulation;
    if (s->stage != KI1_STAGE_INDUSTRIAL_WAREHOUSE) {
        for (unsigned i = 0; i < KI_PARTICLES; i++) {
            if (g->effects.particles[i].type) {
                return false;
            }
        }
        return true;
    }
    unsigned packed = 0;
    for (unsigned i = 0; i < 2; i++) {
        const KiFighter *f = &s->fighters[i];
        history->clip[packed++] = planar_clip_class(f->screen_x_q16, f->screen_y_q16);
    }
    for (unsigned i = 2; i < 32; i++) {
        const KiEffect *e = &g->effects.actors[i];
        if (e->type && e->type != 16 && e->type != 20) {
            history->clip[packed++] = planar_clip_class(e->sx, e->sy);
        }
    }
    KiCastleDisplay display = {.banks = banks};
    const uint8_t *group = banks->effects.data + KI_FX_GROUP_6;
    unsigned off = castle_word(group + 8);
    if (off > KI_FX_BYTES - KI_FX_GROUP_6 - 8) {
        return false;
    }
    const uint8_t *raw = group + off;
    uint64_t total = *duration;
    for (unsigned i = 0; i < KI_PARTICLES; i++) {
        const KiParticle *p = &g->effects.particles[i];
        if (!p->type) {
            continue;
        }
        if (p->type != 1) {
            return false;
        }
        int32_t pt[3];
        ki_simulation_project_point(s, p->x, p->y, p->z, pt);
        uint8_t *clip = &history->clip[packed++];
        if (pt[2]) {
            *clip = planar_clip_class(pt[0], pt[1]);
        }
        /* Both 2424 walks visit this slot. Only one draws. 257C
         * adjusts the fade palette and 2598 also scales the last eight. */
        total += 85 + 4 * (p->life < 16) + 6 * (p->life < 8);
        int scale = pt[2] >> 9;
        if (p->life < 8) {
            scale = scale * p->life >> 3;
        }
        scale >>= 1;
        if (!scale) {
            static const uint8_t cost[] = {0, 42, 112, 111, 177, 113, 112, 132};
            if (!*clip || *clip >= sizeof cost) {
                return false;
            }
            total += cost[*clip];
            continue;
        }
        KiCastleSprite o = {.sx = pt[0], .sy = pt[1], .scale = scale, .stretch = 4096};
        total += castle_add_cost(&display, &o, raw, KI_FX_BYTES - KI_FX_GROUP_6 - off, scale);
        if (display.failed) {
            return false;
        }
    }
    if (total > UINT32_MAX) {
        return false;
    }
    *duration = total;
    return true;
}
