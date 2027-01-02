/* Decodes arcade movie frames and manages versus and victory clip playback. */
#include "movie.h"
#include <string.h>
#ifndef KI_FRAME_EXPORT
#include "build/generated/victory_audio_data.h"
#endif

static unsigned le16(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8;
}

static unsigned le32(const uint8_t *p) {
    return le16(p) | le16(p + 2) << 16;
}

static unsigned bits(KiMovie *m, unsigned n) {
    if (m->error || m->bit > m->bytes * 8 || n > m->bytes * 8 - m->bit) {
        m->error = 1;
        return 0;
    }
    uint64_t v = 0;
    unsigned shift = m->bit % 8, bytes = (shift + n + 7) / 8;
    for (unsigned i = 0; i < bytes; ++i) {
        v |= (uint64_t)m->data[m->bit / 8 + i] << (i * 8);
    }
    m->bit += n;
    return (unsigned)((v >> shift) & ((UINT64_C(1) << n) - 1));
}

int ki_movie_init(KiMovie *m, const uint8_t *p, size_t bytes, const uint8_t *q, const uint8_t *z) {
    memset(m, 0, sizeof(*m));
    if (!p || !q || !z || bytes < 5 || p[0] != 3 || !le16(p + 1) || !p[3] || !p[4]) {
        return 0;
    }
    m->data = p;
    m->bytes = bytes;
    m->quant = q;
    m->zigzag = z;
    m->frames = le16(p + 1);
    /* Source31504: DC uses header byte4, AC byte3, chroma divisors*3;
     * floor before the source's minimum2 for AC. */
    for (unsigned c = 0; c < 2; ++c) {
        for (unsigned i = 0; i < 64; ++i) {
            unsigned v = (q[c * 64 + i] * 8) / ((i ? p[3] : p[4]) * (c ? 3 : 1));
            m->quantized[c][i] = (i && v < 2) ? 2 : v;
        }
    }
    size_t at = 5;
    for (unsigned i = 0; i < 6; ++i) {
        if (at > bytes || bytes - at < 2) {
            return 0;
        }
        unsigned n = le16(p + at);
        at += 2;
        if (!n || n > bytes - at) {
            return 0;
        }
        m->trees[i] = at;
        m->tree_end[i] = at + n;
        at += n;
    }
    for (unsigned i = 0; i < 64; ++i) {
        if (z[i] > 238 || (z[i] & 1) || (z[i] % 32) > 14) {
            return 0;
        }
    }
    m->bit = at * 8;
    return 1;
}

/* The optional clock follows 3228C while decoding. Normal playback
 * always passes NULL, including the frame exporter. */
#if defined(KI_CASTLE_CLOCK) || defined(KI_CABINET_CLOCK)
#include "ai_clock/movie.h"
#define MOVIE_CLOCK(expr)                                                                          \
    do {                                                                                           \
        if (work) {                                                                                \
            expr;                                                                                  \
        }                                                                                          \
    } while (0)
#else
typedef void MovieClock;
#define MOVIE_CLOCK(expr) ((void)work)
#endif
static int leaf(KiMovie *m, unsigned tree, MovieClock *work) {
    size_t at = m->trees[tree], end = m->tree_end[tree];
    /* Source3228c's branch-delay pair chooses the jump on a zero bit. */
    while (!m->error) {
        if (at >= end) {
            m->error = 1;
            break;
        }
        unsigned raw = m->data[at++], jump = raw;
        if (!jump) {
            MOVIE_CLOCK(node(work, 0, 0, 0));
            if (end - at < 2) {
                m->error = 1;
                break;
            }
            return (int16_t)le16(m->data + at);
        }
        if (jump & 128) {
            if (at >= end) {
                m->error = 1;
                break;
            }
            jump = ((jump & 127) << 8) | m->data[at++];
        }
        int zero = !bits(m, 1);
        MOVIE_CLOCK(node(work, m->bit - 1, raw, zero));
        if (zero) {
            if (jump > end - at) {
                m->error = 1;
                break;
            }
            at += jump;
        }
    }
    return 0;
}

/* Integer transform32330, expressed as its coefficient matrix. Both passes
 * arithmetic-shift6 and store signed16; replacing this with floating IDCT
 * changes the original pixels. Rows follow the original output store order. */
#ifndef KI_MOVIE_FAST_IDCT
#define KI_MOVIE_FAST_IDCT 0
#endif
#if !KI_MOVIE_FAST_IDCT
static const int transform[8][8] = {
    {23, 32, 29, 26, 24, 16, 14, 4},     {23, 26, 12, -6, -24, -32, -28, -16},
    {23, 16, -12, -32, -24, 4, 28, 28},  {23, 6, -29, -16, 24, 28, -14, -32},
    {23, -6, -29, 16, 24, -28, -14, 32}, {23, -16, -12, 32, -24, -4, 28, -28},
    {23, -26, 12, 6, -24, 32, -28, 16},  {23, -32, 29, -26, 24, -16, 14, -4}};
#endif
static int shift6(int v) {
    return v >= 0 ? v / 64 : -((-v + 63) / 64);
}
#if KI_MOVIE_FAST_IDCT
/* The matrix's symmetric output pairs share their even contribution and
 * negate their odd contribution. Keep every sum at full int precision before
 * the original shift/store; no intermediate rounding or transform scaling.
 * Absolute coefficient sums are at most172, so signed16 inputs cannot overflow
 * signed32 sums. This also applies to the signed16 output of the first pass. */
static inline void idct8(const int16_t in[8], int16_t out[8]) {
    int a = 23 * in[0], b = 24 * in[4], c = 29 * in[2] + 14 * in[6], d = 12 * in[2] - 28 * in[6];
    int even0 = a + b + c, even1 = a - b + d, even2 = a - b - d, even3 = a + b - c;
    int odd0 = 32 * in[1] + 26 * in[3] + 16 * in[5] + 4 * in[7];
    int odd1 = 26 * in[1] - 6 * in[3] - 32 * in[5] - 16 * in[7];
    int odd2 = 16 * in[1] - 32 * in[3] + 4 * in[5] + 28 * in[7];
    int odd3 = 6 * in[1] - 16 * in[3] + 28 * in[5] - 32 * in[7];
    out[0] = (int16_t)shift6(even0 + odd0);
    out[7] = (int16_t)shift6(even0 - odd0);
    out[1] = (int16_t)shift6(even1 + odd1);
    out[6] = (int16_t)shift6(even1 - odd1);
    out[2] = (int16_t)shift6(even2 + odd2);
    out[5] = (int16_t)shift6(even2 - odd2);
    out[3] = (int16_t)shift6(even3 + odd3);
    out[4] = (int16_t)shift6(even3 - odd3);
}
#endif
static void block(KiMovie *m, unsigned component, int16_t out[8][8], MovieClock *work) {
    /* 31C58 clears the block and multiplies DC. Each nonzero AC
     * also multiplies. Both multiplies take two extra cycles. */
    MOVIE_CLOCK(clear_block(work));
    int16_t c[8][8] = {{0}}, tmp[8][8];
    const int *q = m->quantized[!!component];
    c[0][0] = (int16_t)(leaf(m, component * 2, work) * q[0] + (component ? 0 : 991));
    MOVIE_CLOCK(dc_work(work));
    unsigned index = 0;
    while (!m->error) {
        int value = leaf(m, component * 2 + 1, work);
        MOVIE_CLOCK(loads(work, 2));
        if (!value) {
            MOVIE_CLOCK(commit_work(work, 3));
            break;
        }
        unsigned run = value & 63;
        if (!run || run >= 64 - index) {
            m->error = 1;
            break;
        }
        MOVIE_CLOCK(ac_work(work));
        index += run;
        unsigned off = m->zigzag[index];
        c[off / 32][off % 32 / 2] = (int16_t)(q[index] * shift6(value));
    }
#if KI_MOVIE_FAST_IDCT
    for (unsigned x = 0; x < 8; ++x) {
        int16_t input[8], result[8];
        for (unsigned k = 0; k < 8; ++k) {
            input[k] = c[k][x];
        }
        idct8(input, result);
        for (unsigned y = 0; y < 8; ++y) {
            tmp[y][x] = result[y];
        }
    }
    for (unsigned y = 0; y < 8; ++y) {
        idct8(tmp[y], out[y]);
    }
#else
    for (unsigned y = 0; y < 8; ++y) {
        for (unsigned x = 0; x < 8; ++x) {
            int sum = 0;
            for (unsigned k = 0; k < 8; ++k) {
                sum += transform[y][k] * c[k][x];
            }
            tmp[y][x] = (int16_t)shift6(sum);
        }
    }
    for (unsigned y = 0; y < 8; ++y) {
        for (unsigned x = 0; x < 8; ++x) {
            int sum = 0;
            for (unsigned k = 0; k < 8; ++k) {
                sum += tmp[y][k] * transform[x][k];
            }
            out[y][x] = (int16_t)shift6(sum);
        }
    }
#endif
    MOVIE_CLOCK(transform_work(work, c, tmp));
}

static unsigned color(int v) {
    return (v < 0 ? 0 : v > 255 ? 255 : (unsigned)v) >> 3;
}

static int frame_canvas(KiMovie *m, uint16_t *p, unsigned x, unsigned y, unsigned mirror,
                        unsigned height, void (*service)(void), MovieClock *work) {
    if (m->error) {
        return -1;
    }
    if (m->decoded >= m->frames) {
        return 0;
    }
    if (bits(m, 32) != 0x56494d31u) {
        m->error = 1;
        return -1;
    }
    unsigned w = bits(m, 12), h = bits(m, 12), cols = (w + 15) / 16, rows = (h + 15) / 16;
    if (!w || !h || w > 320 || h > height || x > 320 - cols * 16 || rows * 16 > height ||
        y > height - rows * 16) {
        m->error = 1;
        return -1;
    }
    m->width = w;
    m->height = h;
    for (unsigned by = 0; by < rows; ++by) {
        for (unsigned bx = 0; bx < cols; ++bx) {
            int16_t samples[6][8][8];
            unsigned present = bits(m, 1);
            /* 31690/31974 clear an absent macroblock in 16 rows.
             * Otherwise convert 64 groups of four pixels each. */
            MOVIE_CLOCK(start_tile(work, m->bit - 1, present));
            if (present) {
                for (unsigned i = 0; i < 6; i++) {
                    MOVIE_CLOCK(commit_work(work, i == 0 ? 4 : i < 4 ? 6 : 7));
                    block(m, i < 4 ? 0 : i - 3, samples[i], work);
                }
            }
            if (m->error) {
                return -1;
            }
            for (unsigned dy = 0; dy < 16; ++dy) {
                for (unsigned dx = 0; dx < 16; ++dx) {
                    unsigned px = bx * 16 + dx, py = by * 16 + dy;
                    uint16_t value = 0;
                    if (present) {
                        int luma = samples[(dy / 8) * 2 + dx / 8][dy % 8][dx % 8];
                        int u = samples[4][dy / 2][dx / 2], v = samples[5][dy / 2][dx / 2];
                        value = color(luma + 2 * v) | (color(luma - v - u) << 5) |
                                (color(luma + 4 * u) << 10);
                    }
                    p[(y + py) * 320 + x + (mirror ? cols * 16 - 1 - px : px)] = value;
                }
            }
            MOVIE_CLOCK(finish_tile(work, present, samples, bx, by, cols, rows));
            if (service && bx + 1 == cols) {
                service();
            }
        }
    }
    ++m->decoded;
    return 1;
}

#undef MOVIE_CLOCK

#if defined(KI_CASTLE_CLOCK) || defined(KI_CABINET_CLOCK)
#include "core/simulation/simulation.h"

/* 31250 decodes a single full-screen title frame. Include its
 * header and return, with group boundaries from the tile decoder. */
unsigned ki_movie_title_work(const uint8_t *clip, size_t bytes, const uint8_t *bank,
                             size_t bank_bytes, unsigned due, unsigned *boundary) {
    KiMovie m;
    if (!boundary) {
        return 0;
    }
    *boundary = 0;
    if (!bank || bank_bytes < KI_MOVIE_DIRECTORY_BYTES || memcmp(bank, "KIMV", 4) ||
        !ki_movie_init(&m, clip, bytes, bank + 164, bank + 292) ||
        !((bytes == 50 * 512 && m.frames == 1) ||
          (bytes == 0x2ad * 512 && m.frames == 126))) {
        return 0;
    }
    uint16_t scratch[320 * 240];
    MovieClock clock = {.start = m.bit, .elapsed = 69, .pending = 5, .due = due};
    if (frame_canvas(&m, scratch, 0, 0, 0, 240, NULL, &clock) != 1 || m.width != 320 ||
        m.height != 240) {
        return 0;
    }
    *boundary = clock.end;
    return clock.elapsed + 23;
}

/* Both cold cabinet openings play Combo on the left. */
static int portrait_decoder(KiMovie *m, const uint8_t *bank, size_t bytes, unsigned side,
                            unsigned opponent) {
    KiMovieClipInfo clip;
    unsigned ch = side ? opponent : KI_CHARACTER_COMBO;
    return bank && ki_movies_clip_info(bank, bytes, bytes, 0, ch, &clip) &&
           ki_movie_init(m, bank + clip.offset, clip.bytes, bank + 164, bank + 292) &&
           m->frames == KI_PORTRAIT_FRAMES;
}

/* 2B1EC to 2B1FC and 2B1FC to 2B204. The elapsed time starts at
 * the last memory access before the tile loop. Five setup instructions
 * retire with the first call. The last ten loop instructions retire
 * with the trailing drawing work. Neither interval includes service. */
static int portrait_frame(KiMovie *m, unsigned side, MovieClock *clock) {
    uint16_t scratch[320 * 240];
    clock->elapsed = (side ? 125 : 123) - 2 * (m->decoded == 0);
    clock->pending = 5;
    return frame_canvas(m, scratch, 0, 0, side, 240, NULL, clock) == 1 && m->width == 160 &&
           m->height == 240;
}

/* Host asset reduction uses the same tile walk as the live clock.
 * The fixed costs for the fighter's label are supplied separately. */
int ki_movie_clip_work(unsigned *out, const uint8_t *bank, size_t bytes, unsigned character,
                       unsigned side) {
    KiMovieClipInfo clip;
    KiMovie m;
    if (!out || !bank || side > 1 ||
        !ki_movies_clip_info(bank, bytes, bytes, 0, character, &clip) ||
        !ki_movie_init(&m, bank + clip.offset, clip.bytes, bank + 164, bank + 292) ||
        m.frames != ki_movie_versus_frames(character) || m.frames > KI_PORTRAIT_FRAMES) {
        return 0;
    }
    size_t start = m.bit;
    for (unsigned i = 0; i < m.frames; ++i) {
        MovieClock clock = {.start = start};
        if (!portrait_frame(&m, side, &clock)) {
            return 0;
        }
        out[i] = clock.elapsed + 2 * (i + 1 == m.frames);
    }
    return 1;
}

int ki_movie_portrait_work(KiPortraitWork *out, const uint8_t *bank, size_t bytes) {
    return ki_movie_pair_work(out, bank, bytes, KI_CHARACTER_SABREWULF);
}

int ki_movie_pair_work(KiPortraitWork *out, const uint8_t *bank, size_t bytes, unsigned opponent) {
    if (!out || (opponent != KI_CHARACTER_SABREWULF && opponent != KI_CHARACTER_THUNDER)) {
        return 0;
    }
    out->opponent = opponent;
    for (unsigned side = 0; side < 2; ++side) {
        KiMovie m;
        if (!portrait_decoder(&m, bank, bytes, side, opponent)) {
            return 0;
        }
        size_t start = m.bit;
        for (unsigned i = 0; i < m.frames; ++i) {
            out->bit[side][i] = m.bit;
            MovieClock clock = {.start = start};
            if (!portrait_frame(&m, side, &clock)) {
                return 0;
            }
            /* 29E04 marks the exhausted clip with a two-cycle store. */
            (side ? out->right : out->left)[i] =
                clock.elapsed +
                (side ? (opponent == KI_CHARACTER_THUNDER ? 31461 : 38316) : 23171) +
                2 * (i + 1 == m.frames);
        }
    }
    return 1;
}

/* Seek to the frame header. The reservoir phase is relative to the
 * beginning of the stream, so seeking does not reset its refill cost.
 * Deadlines outside the tile loop have no known boundary here. */
unsigned ki_movie_portrait_boundary(const KiPortraitWork *work, const uint8_t *bank, size_t bytes,
                                    unsigned side, unsigned frame, unsigned due) {
    KiMovie m;
    if (!work || side > 1 || frame >= KI_PORTRAIT_FRAMES ||
        !portrait_decoder(&m, bank, bytes, side, work->opponent)) {
        return 0;
    }
    MovieClock clock = {.start = m.bit, .due = due};
    m.decoded = frame;
    m.bit = work->bit[side][frame];
    if (m.bit < clock.start || !portrait_frame(&m, side, &clock)) {
        return 0;
    }
    return clock.end;
}
#endif

int ki_movie_frame_at(KiMovie *m, uint16_t *p, unsigned x, unsigned y, unsigned mirror) {
    return frame_canvas(m, p, x, y, mirror, 240, NULL, NULL);
}

int ki_movie_frame_fall(KiMovie *m, uint16_t *p, unsigned height) {
    return ki_movie_frame_fall_with_service(m, p, height, NULL);
}

int ki_movie_frame_fall_with_service(KiMovie *m, uint16_t *p, unsigned height,
                                     void (*service)(void)) {
    /* The first original fall image is320x480, the second320x240. Existing
     * screen/movie entry points keep their strict240-row destination bounds. */
    if (height != 240 && height != 480) {
        return -1;
    }
    return frame_canvas(m, p, 0, 0, 0, height, service, NULL);
}

int ki_movie_frame(KiMovie *m, uint16_t *p, unsigned x, unsigned mirror) {
    return ki_movie_frame_at(m, p, x, 0, mirror);
}

int ki_movie_frame_with_service(KiMovie *m, uint16_t *p, void (*service)(void)) {
    return frame_canvas(m, p, 0, 0, 0, 240, service, NULL);
}

/* In eleven-clip KIVC banks, the last directory word marks the end of movie data.
 * Earlier banks can have (frame, command) audio pairs after that offset. */
static unsigned movie_directory_count(const uint8_t *p, size_t directory_bytes, size_t asset_bytes,
                                      unsigned victory) {
    if (victory > 1 || !p || directory_bytes < KI_MOVIE_DIRECTORY_BYTES ||
        asset_bytes < KI_MOVIE_DIRECTORY_BYTES || asset_bytes > UINT32_MAX ||
        memcmp(p, victory ? "KIVC" : "KIMV", 4) || le32(p + 4) != 1 || le32(p + 12) != 32 ||
        le32(p + 16) != 164 || le32(p + 20) != 292 || le32(p + 24) != KI_MOVIE_DIRECTORY_BYTES ||
        le32(p + 28) != asset_bytes) {
        return 0;
    }
    unsigned count = le32(p + 8);
    if (victory && count == 11) {
        unsigned audio = le32(p + 356);
        if (audio < KI_MOVIE_DIRECTORY_BYTES || audio > asset_bytes || (asset_bytes - audio) % 4) {
            return 0;
        }
        return count;
    }
    return count == (victory ? 10u : 11u) ? count : 0;
}

static int movies_init(KiMovies *s, const void *data, size_t bytes, unsigned victory) {
    memset(s, 0, sizeof(*s));
    const uint8_t *p = data;
    unsigned count = movie_directory_count(p, bytes, bytes, victory);
    if (!count) {
        return 0;
    }
    size_t clip_end = victory && count == 11 ? le32(p + 356) : bytes;
    for (unsigned ch = 0; ch < count; ++ch) {
        const uint8_t *entry = p + 32 + ch * 12;
        unsigned off = le32(entry), n = le32(entry + 4),
                 frames = victory ? ki_movie_victory_frames(ch) : ki_movie_versus_frames(ch);
        KiMovie m;
        if (off < KI_MOVIE_DIRECTORY_BYTES || off > clip_end || n > clip_end - off ||
            le32(entry + 8) != frames || !ki_movie_init(&m, p + off, n, p + 164, p + 292) ||
            m.frames != frames) {
            return 0;
        }
    }
    for (size_t at = clip_end; at < bytes; at += 4) {
        if (le16(p + at) >= ki_movie_victory_frames(10)) {
            return 0;
        }
    }
    s->data = p;
    s->bytes = bytes;
    s->victory = victory;
    s->players[0].character = s->players[1].character = 11;
    return 1;
}

int ki_movies_init(KiMovies *s, const void *data, size_t bytes) {
    return movies_init(s, data, bytes, 0);
}

int ki_movies_victory_init(KiMovies *s, const void *data, size_t bytes) {
    return movies_init(s, data, bytes, 1);
}

int ki_movies_has_victory(const KiMovies *s, unsigned character) {
    return s && s->data && s->victory && character < le32(s->data + 8) &&
           (!s->selected || s->selected_characters[0] == character);
}

int ki_movies_clip_info(const void *directory, size_t directory_bytes, size_t asset_bytes,
                        unsigned victory, unsigned character, KiMovieClipInfo *info) {
    if (!info) {
        return 0;
    }
    *info = (KiMovieClipInfo){0};
    const uint8_t *p = directory;
    unsigned count = movie_directory_count(p, directory_bytes, asset_bytes, victory);
    if (character >= count) {
        return 0;
    }
    for (unsigned i = 0; i < 64; ++i) {
        if (p[292 + i] > 238 || (p[292 + i] & 1) || (p[292 + i] % 32) > 14) {
            return 0;
        }
    }
    size_t clip_end = victory && count == 11 ? le32(p + 356) : asset_bytes;
    for (unsigned ch = 0; ch < count; ++ch) {
        const uint8_t *entry = p + 32 + ch * 12;
        unsigned off = le32(entry), n = le32(entry + 4);
        unsigned frames = victory ? ki_movie_victory_frames(ch) : ki_movie_versus_frames(ch);
        if (off < KI_MOVIE_DIRECTORY_BYTES || off > clip_end || n < 5 || n > UINT32_MAX / 8u ||
            n > clip_end - off || le32(entry + 8) != frames) {
            return 0;
        }
    }
    const uint8_t *entry = p + 32 + character * 12;
    *info = (KiMovieClipInfo){le32(entry), le32(entry + 4), le32(entry + 8)};
    return 1;
}

int ki_movies_selected_init(KiMovies *s, const void *directory, size_t directory_bytes,
                            size_t asset_bytes, unsigned victory, const unsigned characters[2],
                            const void *const clips[2], const size_t clip_bytes[2]) {
    if (!s) {
        return 0;
    }
    memset(s, 0, sizeof(*s));
    if (!characters || !clips || !clip_bytes) {
        return 0;
    }
    const uint8_t *p = directory;
    KiMovieClipInfo info[2];
    unsigned count = victory ? 1 : 2;
    for (unsigned side = 0; side < count; ++side) {
        KiMovie m;
        if (!ki_movies_clip_info(directory, directory_bytes, asset_bytes, victory, characters[side],
                                 &info[side]) ||
            clip_bytes[side] != info[side].bytes ||
            !ki_movie_init(&m, clips[side], clip_bytes[side], p + 164, p + 292) ||
            m.frames != info[side].frames) {
            return 0;
        }
    }
    s->data = p;
    s->bytes = asset_bytes;
    s->victory = victory;
    s->selected = 1;
    for (unsigned side = 0; side < count; ++side) {
        s->selected_data[side] = clips[side];
        s->selected_bytes[side] = clip_bytes[side];
        s->selected_characters[side] = characters[side];
    }
    s->players[0].character = s->players[1].character = 11;
    return 1;
}

static KiMoviePlayer *movie_seek(KiMovies *s, unsigned character, unsigned side, unsigned frame) {
    if (s->selected && s->selected_characters[side] != character) {
        return NULL;
    }
    KiMoviePlayer *player = &s->players[side];
    if (player->character != character || player->decoder.decoded > frame) {
        const uint8_t *entry = s->data + 32 + character * 12;
        const uint8_t *clip = s->selected ? s->selected_data[side] : s->data + le32(entry);
        size_t bytes = s->selected ? s->selected_bytes[side] : le32(entry + 4);
        if (!ki_movie_init(&player->decoder, clip, bytes, s->data + 164, s->data + 292)) {
            return NULL;
        }
        player->character = character;
    }
    while (player->decoder.decoded < frame) {
        if (ki_movie_frame(&player->decoder, player->pixels, 0, 0) != 1) {
            return NULL;
        }
    }
    return player;
}

int ki_movies_draw_one(KiMovies *s, unsigned character, unsigned side, unsigned tick, uint16_t *p) {
    if (character >= 11 || side >= 2 || !s->data || s->victory) {
        return 0;
    }
    unsigned frame = tick / 2 + 1, n = ki_movie_versus_frames(character);
    if (frame > n) {
        frame = n;
    }
    KiMoviePlayer *player = movie_seek(s, character, side, frame);
    if (!player) {
        return 0;
    }
    if (player->decoder.width != 160 || player->decoder.height != 240) {
        return 0;
    }
    for (unsigned y = 0; y < 240; ++y) {
        for (unsigned x = 0; x < 160; ++x) {
            p[y * 320 + side * 160 + x] = player->pixels[y * 320 + (side ? 159 - x : x)];
        }
    }
    return 1;
}

int ki_movies_draw(KiMovies *s, const unsigned characters[2], unsigned tick, uint16_t *p) {
    return ki_movies_draw_one(s, characters[0], 0, tick, p) &&
           ki_movies_draw_one(s, characters[1], 1, tick, p);
}

int ki_movies_victory_draw(KiMovies *s, unsigned character, unsigned tick, uint16_t *p) {
    if (!ki_movies_has_victory(s, character)) {
        return 0;
    }
    unsigned frame = tick / KI_MOVIE_VICTORY_FRAME_TICKS + 1,
             n = ki_movie_victory_frames(character);
    if (frame > n) {
        frame = n;
    }
    KiMoviePlayer *player = movie_seek(s, character, 0, frame);
    if (!player) {
        return 0;
    }
    if (player->decoder.width != 320 || player->decoder.height != 240) {
        return 0;
    }
    memcpy(p, player->pixels, sizeof(player->pixels));
    return 1;
}

#ifndef KI_FRAME_EXPORT
void ki_movie_victory_events(unsigned character, unsigned tick, unsigned session_tick,
                             unsigned side, KiSoundSink sink, void *context) {
    if (side >= 2 || !sink || tick % KI_MOVIE_VICTORY_FRAME_TICKS) {
        return;
    }
    unsigned frame = tick / KI_MOVIE_VICTORY_FRAME_TICKS;
    if (frame >= ki_movie_victory_frames(character)) {
        return;
    }
    for (unsigned i = 0; i < sizeof ki_victory_audio / sizeof *ki_victory_audio; ++i) {
        if (ki_victory_audio[i].character == character && ki_victory_audio[i].frame == frame) {
            KiSoundEvent event = {.tick = session_tick,
                                  .source = 0x88029f48,
                                  .value = ki_victory_audio[i].command,
                                  .character = character,
                                  .side = side,
                                  .direct = 1};
            sink(context, &event);
        }
    }
}

void ki_movies_victory_events(const KiMovies *s, unsigned character, unsigned tick,
                              unsigned session_tick, unsigned side, KiSoundSink sink,
                              void *context) {
    if (ki_movies_has_victory(s, character)) {
        ki_movie_victory_events(character, tick, session_tick, side, sink, context);
    }
}
#endif
