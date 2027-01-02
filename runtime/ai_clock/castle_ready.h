#pragma once
#include "castle.h"
#include "core/simulation/animation.h"
#include "core/simulation/flat_effect_projection.h"
#include "runtime/session.h"
#include "runtime/movie.h"

/* The direct selection path supplies 04C4 and the last timer and
 * cylinder. These inputs are machine state, independent of difficulty. */
typedef struct {
    uint64_t now, timer;
    unsigned tick, cylinder;
} KiCastleSelection;

static uint64_t castle_start_due(KiCastleSelection *c) {
    return c->timer + 2 * 0xcb735u;
}

static unsigned castle_start_service(KiCastleSelection *c, uint64_t stamp) {
    c->timer = stamp;
    c->tick = (c->tick + 1) % 60;
    return 291 + 11 * (c->tick == 59);
}

typedef struct {
    uint64_t video, samples[3];
    unsigned prompt;
} KiCastlePortrait;

/* Each decode begins on the first video edge following the prior
 * selection pass. At 25E28 both pads are sampled after the two
 * decoders, before the loop returns to 2B178. Bound the setup and
 * overlay work separately. Reject ambiguous samples or extra polls. */
static inline bool ki_castle_movie_schedule(const KiPortraitWork *work, uint64_t *long_frames) {
    if (!work || !long_frames) {
        return false;
    }
    const unsigned period = 1695456;
    uint64_t mask = 0;
    for (unsigned i = 0; i < KI_PORTRAIT_FRAMES; ++i) {
        uint64_t decode = (uint64_t)work->left[i] + work->right[i];
        /* First pair also initializes both clips. At most three
         * Compare handlers precede the read. The early overlay
         * animates before settling into the ordinary prompt. */
        uint64_t early = decode + (i ? 25320 : 589000) + 108;
        uint64_t late = decode + (i ? 25368 : 590000) + 109 + 3 * 302;
        unsigned tail = i < 4 ? 2000 : i < 24 ? 55000 : 18000;
        unsigned edges = early / period;
        if (edges < 1 || edges > 2 || (late + tail) / period != edges) {
            return false;
        }
        if (edges == 2) {
            mask |= UINT64_C(1) << i;
        }
    }
    *long_frames = mask;
    return true;
}

#if defined(KI_CASTLE_CLOCK) || defined(KI_CABINET_CLOCK)
#include "boot.h"
#include "selection_backdrop.h"
#include "selection_ladder.h"
#include "selection_glyph.h"

static bool castle_start_read(KiCastleSelection *c, unsigned lba, unsigned count);

/* Limit this reconstruction to the cold opening. The first Compare
 * service is between a half and two thirds of a period after the boot
 * Count read. In this interval accumulated interrupt delay stays inside
 * that same band, so the quotient gives the preincrement timer index.
 * Never use this after the opening or across a timer reset. */
static inline bool ki_cold_portrait_state(KiCastleSelection *selection, uint64_t boot,
                                          unsigned right_actor) {
    if (!selection || selection->timer <= boot ||
        right_actor >= sizeof ki_portrait_transfers / sizeof ki_portrait_transfers[0]) {
        return false;
    }
    const unsigned period = 2 * 0xcb735u;
    uint64_t elapsed = selection->timer - boot;
    unsigned phase = elapsed % period;
    if (elapsed / period >= 788 || phase <= period / 2 || phase >= 2 * period / 3) {
        return false;
    }
    const uint32_t *clip = ki_portrait_transfers[right_actor];
    selection->cylinder = (clip[0] + clip[1] - 1) / 560;
    selection->tick = (elapsed / period) % 60;
    return true;
}

/* Cold one-player selection with no carousel movement. The opponent
 * joins on the pass after confirmation. Both portraits keep animating
 * during the ladder scroll, then freeze individually at frame 10.
 * The 30-pass hold counts the first pass where both are frozen. */
static inline bool ki_cold_prompt_passes(uint64_t wait, unsigned start, unsigned confirm,
                                         unsigned pairs, uint64_t long_frames, unsigned *passes) {
    if (!passes || !start || confirm <= start ||
        (pairs && pairs != 1 && pairs != 25 && pairs != 46)) {
        return false;
    }
    uint64_t pass = (uint64_t)confirm - start + 1;
    unsigned left = pass % 80, right = 1;
    unsigned scroll = KI_SESSION_LADDER_BOUTS * 56, hold = 30;
    while (hold) {
        ++pass;
        if (scroll || left != 10) {
            left = (left + 1) % 80;
        }
        if (scroll || right != 10) {
            right = (right + 1) % 80;
        }
        if (scroll) {
            scroll -= 4;
        } else if (left == 10 && right == 10) {
            --hold;
        }
    }
    /* One latch pass and one clip load precede the paired decodes.
     * The load adds a video edge, cancelling the callback index offset.
     * Each paired decode spends one or two extra edges. */
    pass += 1 + (pairs != 0) + pairs;
    uint64_t video = start + pass + pairs - !pairs;
    for (unsigned i = 0; i < pairs; ++i) {
        video += (long_frames >> i) & 1;
    }
    if (wait / 1695456u != video || pass > UINT32_MAX) {
        return false;
    }
    *passes = (unsigned)pass;
    return true;
}

/* 25034..250E4 draws the VS widget after the countdown. The
 * first visible frame also publishes sound 231 and loads its palette.
 * Use the selection bank's actual RLE runs for the moving frames. */
static inline bool ki_portrait_overlay(const uint8_t *ui, size_t bytes, unsigned pair,
                                       unsigned *cycles, unsigned due, unsigned *boundary) {
    *boundary = 0;
    unsigned frame = ki_portrait_logo(pair);
    if (!frame) {
        *cycles = 1713;
        return true;
    }
    if (!ui || bytes < 18720 + 80 || memcmp(ui, "KISU", 4) || castle_word(ui + 8) != bytes ||
        castle_word(ui + 20) != 18720) {
        return false;
    }
    ui += 18720;
    bytes -= 18720;
    unsigned group = castle_word(ui + 0x4c) - 0x885a0000u;
    if (group > bytes - 8 || frame >= (bytes - group - 8) / 4) {
        return false;
    }
    const uint8_t *raw = ui + group;
    unsigned limit = castle_word(raw + 4);
    unsigned offset = castle_word(raw + 8 + frame * 4);
    if (frame >= raw[2] || limit > bytes - group || offset >= limit || limit - offset < 8) {
        return false;
    }
    KiCastleSprite logo = {.sx = 160 << 16, .sy = 208 << 16, .scale = 4096, .stretch = 4096};
    /* 2B228 through 25BA4. 107A8 uses a one-based target. */
    unsigned lead = 347 + (frame == 41) + 4 * (frame <= 4) + 10652 * (frame == 2);
    KiCastleDisplay display = {.target = due >= lead ? due - lead + 1 : 0};
    unsigned draw = castle_regular(&display, &logo, raw + offset, limit - offset);
    if (!display.lag && due >= lead && due < lead + draw) {
        display.lag = altar_sprite_delay(raw + offset, limit - offset, false, due - lead);
    }
    if (display.lag) {
        *boundary = due + display.lag - 29;
    }
    *cycles = lead + draw + 1487;
    return !display.failed;
}

/* 2C928 wraps F60E every 51 flips. The title also hands off a
 * separate alternating screen page for the backdrop decoder. */
typedef struct {
    unsigned flip, parity;
    bool freeplay;
    unsigned prior_backdrop, prompt;
} KiSelectionPages;

typedef struct {
    uint64_t video, portrait, wait, samples[4];
    unsigned count, flip;
} KiCastleMoviePass;

/* 2B1DC calls 2BEE4 until both movie streams become active. Replay
 * the same selection generator as the backdrop. C598 walks 320x240
 * pixels, with seven more instructions per color run and five per row.
 * The alternate framebuffer takes three extra setup instructions. */
static inline bool ki_cold_backdrop(KiBackdropClock *clock, const uint8_t *ui, size_t bytes,
                                    unsigned passes, bool freeplay) {
    if (!ki_backdrop_cold(clock, ui, bytes, freeplay)) {
        return false;
    }
    for (unsigned pass = 1; pass <= passes; ++pass) {
        ki_selection_backdrop_step(&clock->animation);
    }
    return true;
}

/* 29EF4 returns to the fading name. 224E0 resets the glyph fade
 * before the text draw. Interrupts can occur throughout the label. */
static inline unsigned ki_portrait_name_boundary(const uint8_t *ui, size_t bytes, unsigned length,
                                                 unsigned offset, unsigned side, bool freeplay) {
    unsigned label = side ? (freeplay ? 31461 : 38316) : 23171;
    if (!ui || bytes < 18720 + 0xc4 || length < label) {
        return 0;
    }
    KiSelectionFonts fonts = {ui + 18720, bytes - 18720};
    /* 224E0 to 2B1FC spans 23114 cycles on the left. The right
     * name setup is 24 cycles shorter for each omitted letter. */
    unsigned work = length - label + (side ? 55 + (freeplay ? 249 : 297) : 57 + 201);
    for (const char *p = side ? (freeplay ? "THUNDER" : "SABREWULF") : "COMBO"; *p; ++p) {
        if (offset < work) {
            return 0;
        }
        unsigned end;
        unsigned cost = ki_selection_bank_glyph(fonts, 1, *p - 'A' + 10, 0, offset - work, &end);
        if (!cost) {
            return 0;
        }
        if (end) {
            return work + end;
        }
        work += cost + 28;
    }
    return 0;
}

static inline bool ki_castle_movie_history(const KiSelectionPages *pages, KiCastlePortrait *result,
                                           KiCastleSelection *selection, unsigned passes,
                                           const KiPortraitWork *work, const uint8_t *bank,
                                           size_t bytes, const uint8_t *ui, size_t ui_bytes,
                                           int first, KiCastleMoviePass *history) {
    if (!selection || !work || !history || (first != -1 && first != 1 && first != 25) ||
        (passes != (unsigned)(361 + first) && passes != (unsigned)(362 + first))) {
        return false;
    }
    KiCastleSelection c = *selection;
    const unsigned period = 1695456;
    KiBackdropClock backdrop;
    if (pages && (!result || first != -1 || pages->flip >= 51 || pages->parity > 1)) {
        return false;
    }
    KiSelectionPages screen = pages ? *pages : (KiSelectionPages){.flip = 10};
    unsigned opponent = screen.freeplay ? KI_CHARACTER_THUNDER : KI_CHARACTER_SABREWULF;
    if (work->opponent != opponent) {
        return false;
    }
    unsigned tick = first == 1 ? 30 + (passes - 362) : 18 + 2 * (passes - 386);
    if (first < 0) {
        if (!ki_cold_backdrop(&backdrop, ui, ui_bytes, passes + screen.prior_backdrop, screen.freeplay) ||
            c.cylinder != (screen.prior_backdrop ? 0 : KI_TITLE_LAST_SECTOR / 560)) {
            return false;
        }
        if (screen.prior_backdrop) {
            /* The retry clock already serviced the whole first bout.
             * The cold epoch quotient no longer determines its tick. */
            if (screen.freeplay || c.tick >= 60 || screen.prompt >= 32) {
                return false;
            }
            tick = c.tick;
        } else if (pages) {
            /* Verify the live title clock against the independent
             * cold Count epoch before accepting the two clip reads. */
            KiCastleSelection cold = c;
            if (!ki_cold_portrait_state(&cold, ki_fresh_boot_sample() + screen.freeplay,
                                        opponent)) {
                return false;
            }
            tick = cold.tick;
        } else {
            tick = 25 + (passes - 360);
        }
    } else if (c.cylinder >= 419) {
        return false;
    }
    if (c.now > UINT64_MAX - 100 * period || c.timer >= c.now || c.tick != tick ||
        castle_start_due(&c) <= c.now) {
        return false;
    }
    unsigned unused;
    unsigned ladder = ki_selection_ladder(155, UINT32_MAX, &unused);
    for (int i = first; i < 46 + !!pages; ++i, ++passes) {
        KiCastleMoviePass row = {.flip = (passes + screen.flip) % 51};
        uint64_t edge = c.now + period - c.now % period;
        /* 12638 polls in six-cycle steps. An interrupt takes time
         * away from the wait without moving the video edge. */
        if (castle_start_due(&c) < edge) {
            uint64_t due = castle_start_due(&c);
            uint64_t end = due + 6 - (due - c.now) % 6;
            row.samples[row.count++] = end + 29;
            c.now += castle_start_service(&c, end + 29);
            if (c.now >= edge || end + 302 >= edge) {
                return false;
            }
        }
        row.video = edge + 6 - (edge - c.now) % 6;
        c.now = row.video + (row.flip == 50);
        if (i <= 0) {
            c.now += 271 + 8 * screen.freeplay;
            if (castle_start_due(&c) < c.now) {
                return false;
            }
            unsigned boundary;
            unsigned cost = ki_backdrop_step(&backdrop, passes + 1 + screen.parity,
                                             castle_start_due(&c) - c.now, &boundary);
            if (boundary && !pages) {
                return false;
            }
            if (boundary) {
                uint64_t sample = c.now + boundary + 29;
                row.samples[row.count++] = sample;
                c.now += castle_start_service(&c, sample);
            }
            c.now += cost + 25079;
        } else {
            c.now += 283 + 8 * screen.freeplay + ladder;
        }
        if (i < 0) {
            /* 2419C reaches 2D940 for each clip. The intervening
             * stream initialization includes 31504 quantization and
             * the name draw. Costs here are for Combo and the opening CPU opponent. */
            const uint32_t *left = ki_portrait_transfers[KI_CHARACTER_COMBO];
            const uint32_t *right = ki_portrait_transfers[opponent];
            c.now += 62;
            uint64_t previous = c.timer;
            if (castle_start_due(&c) <= c.now || !castle_start_read(&c, left[0], left[1]) ||
                (!pages && c.timer == previous)) {
                return false;
            }
            if (c.timer != previous) {
                row.samples[row.count++] = c.timer;
            }
            previous = c.timer;
            c.now += 29536;
            if (castle_start_due(&c) <= c.now || !castle_start_read(&c, right[0], right[1])) {
                return false;
            }
            if (pages && c.timer != previous) {
                row.samples[row.count++] = c.timer;
            }
            row.portrait = c.now + (screen.freeplay ? 37764 : 44619) + 6;
            row.wait = row.portrait + 1618;
            if (!row.count || c.timer != row.samples[row.count - 1] ||
                castle_start_due(&c) <= row.wait) {
                return false;
            }
            c.now = row.wait;
            history[0] = row;
            continue;
        }
        if (castle_start_due(&c) < c.now) {
            uint64_t start = c.now - ladder;
            uint64_t due = castle_start_due(&c);
            if (!i || i == 46 || due < start) {
                return false;
            }
            unsigned boundary;
            ki_selection_ladder(155, due - start, &boundary);
            if (!boundary) {
                return false;
            }
            uint64_t end = start + boundary;
            row.samples[row.count++] = end + 29;
            c.now += castle_start_service(&c, end + 29);
        }
        for (unsigned side = 0; side < 2; ++side) {
            unsigned length = (side ? work->right : work->left)[i];
            while (castle_start_due(&c) < c.now + length) {
                uint64_t due = castle_start_due(&c);
                if (due < c.now || row.count >= 4) {
                    return false;
                }
                unsigned offset = due - c.now;
                unsigned end = ki_movie_portrait_boundary(work, bank, bytes, side, i, offset);
                if (!end && ((pages && i < 46) || (side && i == 45))) {
                    end = ki_portrait_name_boundary(ui, ui_bytes, length, offset, side,
                                                    screen.freeplay);
                }
                if (!end) {
                    return false;
                }
                uint64_t sample = c.now + end + 29;
                row.samples[row.count++] = sample;
                c.now += castle_start_service(&c, sample);
            }
            c.now += length;
        }
        row.portrait = c.now + 6 + ((passes + 1 + screen.prompt) % 79 == 0);
        unsigned overlay, boundary;
        if (!ki_portrait_overlay(ui, ui_bytes, i, &overlay, castle_start_due(&c) - row.portrait,
                                 &boundary)) {
            return false;
        }
        /* The last pair exits at 2B3BC without the eleven-cycle loop back. */
        row.wait = row.portrait + overlay - 11 * (i == 46);
        if (castle_start_due(&c) <= row.wait) {
            /* The unblended lead takes the branch to 10E18 on the
             * settled logo. Reject deadlines outside that group. */
            uint64_t end = row.portrait + 7804;
            if (i == 46 || row.count >= 4) {
                return false;
            }
            if (pages && boundary) {
                end = row.portrait + boundary;
            } else if (ki_portrait_logo(i) != 41 || castle_start_due(&c) < end - 4 ||
                       castle_start_due(&c) >= end) {
                return false;
            }
            row.samples[row.count++] = end + 29;
            row.wait += castle_start_service(&c, end + 29);
        }
        if (i == 46) {
            /* The live path includes every earlier pass. The final
             * three services can straddle the video edge. */
            if (row.count != 3 || overlay != 17255) {
                return false;
            }
            /* 2B9BC stores a flag only for slot six (Sabrewulf). */
            c.now = row.wait + 13 + 10357 + 27 + (opponent == KI_CHARACTER_SABREWULF) + 38 + 13;
            if (castle_start_due(&c) <= c.now) {
                return false;
            }
            *result = (KiCastlePortrait){.video = row.video, .prompt = (passes + 1 + screen.prompt) % 79};
            memcpy(result->samples, row.samples, sizeof result->samples);
        } else {
            c.now = row.wait;
            history[i - first] = row;
        }
    }
    *selection = c;
    return true;
}

/* Detached portrait replays retain their narrower phase checks. */
static inline bool ki_castle_movie_tail(KiCastleSelection *selection, unsigned passes,
                                        const KiPortraitWork *work, const uint8_t *bank,
                                        size_t bytes, const uint8_t *ui, size_t ui_bytes, int first,
                                        KiCastleMoviePass *history) {
    return ki_castle_movie_history(NULL, NULL, selection, passes, work, bank, bytes, ui, ui_bytes,
                                   first, history);
}

/* Cold single-player Combo selection, after the penultimate portrait draw.
 * The input at 2B178 precedes the final video wait. Times below measure
 * work in the two 2419C calls, excluding timer service. Only accept deadlines
 * inside the two tile loops. */
static inline bool ki_castle_portrait(KiCastleSelection *selection, unsigned passes,
                                      const KiPortraitWork *work, const uint8_t *bank, size_t bytes,
                                      const KiCastleMoviePass *proof, KiCastlePortrait *result) {
    if (!selection || !work || work->opponent != KI_CHARACTER_SABREWULF || !result ||
        (passes != 407 && passes != 408)) {
        return false;
    }
    KiCastleSelection c = *selection;
    /* The preceding turn includes both decoders, three services,
     * prompt and loop back. VIDEO follows the edge by 1..6 cycles. */
    const unsigned video = 1695456, left = 25362, last = KI_PORTRAIT_FRAMES - 1;
    unsigned previous =
        (left + work->left[last - 1] + work->right[last - 1] + 3 * 291 + 6 + 17244 + 11) % video;
    if (c.now > UINT64_MAX - 4 * video || c.timer >= c.now || c.tick != passes - 404 ||
        c.cylinder >= 419 || c.now % video <= previous || c.now % video > previous + 6) {
        return false;
    }
    /* Validate the supplied last sample against the preceding frame.
     * Work after its right decoder consists of the final service,
     * prompt and return to 2B178. A detached stamp cannot establish
     * the incoming deadline of a name draw. Preserve its narrow
     * 22A68 check unless the full preceding pass was simulated. */
    unsigned prior = work->right[last - 1];
    unsigned tail = prior + 291 + 6 + 17244 + 11;
    if (c.now - c.timer + 29 >= tail) {
        return false;
    }
    unsigned boundary = tail - (unsigned)(c.now - c.timer) - 29;
    if (proof) {
        unsigned pre_video = proof->samples[0] < proof->video;
        if (proof->wait != c.now || proof->count != 3 + pre_video ||
            proof->samples[2 + pre_video] != c.timer || proof->portrait + 17244 + 11 != c.now) {
            return false;
        }
    } else if (boundary != prior - 38316 + 27 + 7831 &&
               ki_movie_portrait_boundary(work, bank, bytes, 1, last - 1, boundary - 1) !=
                   boundary) {
        return false;
    }
    /* 12624 and 12638 poll Cause in six-cycle steps. No timer can
     * intervene before this edge on the supported selection paths. */
    uint64_t edge = c.now + video - c.now % video;
    c.now = edge + 6 - (edge - c.now) % 6;
    if (castle_start_due(&c) <= c.now) {
        return false;
    }
    const unsigned right = left + work->left[last];
    const unsigned portrait = right + work->right[last] + 6;
    KiCastlePortrait prediction = {.video = c.now, .prompt = (passes + 1) % 79};
    unsigned service = 0, n = 0;
    while (castle_start_due(&c) < c.now + portrait + service) {
        uint64_t due = castle_start_due(&c);
        if (n == 3 || due < c.now + left + service) {
            return false;
        }
        unsigned offset = due - c.now - service;
        unsigned side = offset >= right;
        unsigned start = side ? right : left;
        unsigned end = ki_movie_portrait_boundary(work, bank, bytes, side, last, offset - start);
        if (!end) {
            return false;
        }
        prediction.samples[n] = c.now + service + start + end + 29;
        service += castle_start_service(&c, prediction.samples[n++]);
    }
    /* 2B228 to 2B3BC, selection exit, sound, 398, 490 and 4C4. */
    c.now += portrait + service + 17244 + 13 + 10357 + 28 + 38 + 13;
    if (n != 3 || castle_start_due(&c) <= c.now) {
        return false;
    }
    *selection = c;
    *result = prediction;
    return true;
}
#endif

static bool castle_start_read(KiCastleSelection *c, unsigned lba, unsigned count) {

    /* The second attract clip is above the fight loader's range. */
    if (count >= 65536 || (lba > 419 * 560 - count && !(lba == 0x3d38b && count == 0x2ad))) {
        return false;
    }
    if (!count) {
        c->now += 3;
    } else {
        if (!(count % 256)) {
            return false;
        }
    }
    for (unsigned block = count % 256; count; block = 256) {
        c->now += 4112;
        if (castle_start_due(c) < c->now) {
            /* 2DB64/2DB84 have two-cycle branch loops. A deadline
             * inside the final divide stalls until the register read.
             * Only one such phase has been verified. */
            unsigned left = c->now - castle_start_due(c);
            if (!(left == 23 || (left > 100 && left < 2000) || (left > 2100 && left < 4000))) {
                return false;
            }
            unsigned delay = left == 23 ? 46 : 30 + (left & 1);
            c->now += castle_start_service(c, castle_start_due(c) + delay);
        }

        c->now += 2;
        unsigned delta = abs((int)(lba / 560) - (int)c->cylinder);
        unsigned wait = castle_start_wait(delta, 0);
        count -= block;
        lba += block;
        c->cylinder = (lba - 1) / 560;
        for (unsigned i = 0; i < block; i++) {
            if (castle_start_due(c) < c->now) {
                return false;
            }
            uint64_t d = castle_start_due(c) - c->now;
            if (d < wait) {
                unsigned phase = d + 30;
                while (phase % 7 != 4 && phase % 7 != 5) {
                    phase++;
                }
                unsigned cost = castle_start_service(c, c->now + phase);
                if (phase + cost < wait) {
                    if (!delta) {
                        return false;
                    }
                    wait = castle_start_wait(delta, cost);
                } else {
                    /* The device can complete during service after
                     * either the poll branch or the following load.
                     * The first 2DBC8 follows the counter setup at
                     * 2DBC0. Later iterations branch back to 2DBC4
                     * and omit that initial instruction. */
                    unsigned remaining = phase % 7 == 4 || phase == 33;
                    if (!i || phase - 29 + remaining > wait) {
                        return false;
                    }
                    wait = phase - 29 + remaining + cost;
                }
            }
            c->now += wait;
            wait = 32;
            /* 2DBDC through 2D978, including 256 halfword copies.
             * A service after the final store can cover the next poll. */
            unsigned transfer = 1295 + (i + 1 < block ? 2 : 0);
            if (castle_start_due(c) < c->now + transfer) {
                unsigned offset = castle_start_due(c) - c->now;
                unsigned phase = offset + 30;
                if (offset == 1295) {
                    /* Due on the 2D978 branch. Service waits through
                     * its delay slot and overlaps the next sector. */
                    phase++;
                } else if (offset == 2 || offset == 6 || offset == 8) {
                    /* 2DBDC returns through the device load in its
                     * delay slot. Resume at 2D96C after eight cycles. */
                    phase = 8 + 29;
                } else {
                    if (offset < 10 || offset > 1293) {
                        return false;
                    }
                    while (phase % 5 != 2 && phase % 5 != 4) {
                        phase++;
                    }
                }
                transfer += castle_start_service(c, c->now + phase);
                if (offset == 1290 || offset == 1293 || offset == 1295) {
                    if (i + 1 >= block) {
                        return false;
                    }
                    /* At 2DC5C the device also completes during
                     * service but the return has no extra cycle. */
                    transfer += offset != 1290;
                    wait = 4;
                }
            }
            c->now += transfer;
        }
        if (count) {
            c->now++;
        }
    }

    return true;
}

/* 15EE8: three passes over eight 64x64 textures. At each pixel the
 * 3x3 filter clips the edges, then divides the three color components.
 * Only the observed service phases inside this loop are qualified. */
static bool castle_start_filter(KiCastleSelection *c) {
    c->now += 17;
    for (unsigned pass = 0; pass < 3; pass++) {
        c->now += 3;
        for (unsigned texture = 0; texture < 8; texture++) {
            c->now += 18;
            for (int y = 0; y < 64; y++) {
                c->now++;
                for (int x = 0; x < 64; x++) {
                    c->now += 9;
                    for (int v = y - 1; v <= y + 1; v++) {
                        c->now += 2;
                        for (int u = x - 1; u <= x + 1; u++) {
                            unsigned cycles = u < 0     ? 10
                                              : u >= 64 ? 8
                                              : v < 0   ? 14
                                              : v >= 64 ? 12
                                                        : 30;
                            if (castle_start_due(c) < c->now + cycles) {
                                if (castle_start_due(c) < c->now) {
                                    return false;
                                }
                                unsigned d = castle_start_due(c) - c->now;
                                unsigned phase;
                                if (cycles == 30) {
                                    phase = d <= 9 ? 9 : d == 10 ? 10 : d <= 24 ? 24 : 29;
                                } else {
                                    if (cycles != 14 || d != 9) {
                                        return false;
                                    }
                                    phase = 13;
                                }
                                c->now += castle_start_service(c, c->now + phase + 30);
                            }
                            c->now += cycles;
                        }
                        c->now += 4;
                    }
                    /* 16038..1607C. The three DIVs each cost 34 extra
                     * cycles. Service waits until the final delay slot. */
                    if (castle_start_due(c) < c->now) {
                        return false;
                    }
                    if (castle_start_due(c) < c->now + 120) {
                        c->now += castle_start_service(c, c->now + 149);
                    }
                    c->now += 120;
                }
                c->now += 4;
            }
            c->now += 10;
        }
        c->now += 3;
    }
    c->now += 2;
    return true;
}

/* Static costs measured between the 13D90 setup calls, excluding
 * timer handlers. They qualify these three stage layouts only. */
static bool castle_start_roof(KiCastleSelection *c, unsigned stage) {
    static const struct {
        unsigned geometry, camera, scene, tail;
    } setup[] = {{17185, 839, 463143, 83}, {17643, 1011, 921897, 8}, {17790, 194, 811195, 55}};

    unsigned i = stage - 6;
    c->now += 4 + 10 + 52 + 229 + setup[i].geometry + setup[i].camera;
    if (castle_start_due(c) <= c->now) {
        return false;
    }
    if (castle_start_due(c) < c->now + setup[i].scene) {
        c->now += castle_start_service(c, castle_start_due(c) + 31);
    }
    c->now += setup[i].scene;
    if (!castle_start_filter(c)) {
        return false;
    }
    c->now += setup[i].tail + 2 + 6720 + 49 + 51 + 6 + 10 + 46;
    return true;
}

/* Stage and opponent use arcade selection indices, not native enums.
 * The result ends at frame zero. Each READY provider admits its own pair.
 * 04C4 mixes Count into 7268. The warm clear at 002AC leaves
 * that word intact, including when a Continue repeats the bout. */
static inline bool ki_select_with_rng(KiCastleSelection selection, uint64_t epoch, unsigned stage,
                                      unsigned opponent, uint32_t prior, unsigned result,
                                      KiArcadeAiFrame *frame, uint32_t *seed) {
    KiCastleSelection *c = &selection;
    const uint32_t *p = NULL;
    for (size_t i = 0; i < sizeof ki_selection_profiles / sizeof ki_selection_profiles[0]; ++i) {
        const uint32_t *row = ki_selection_profiles[i];
        if (row[0] == stage && row[1] == opponent) {
            p = row + 2;
            break;
        }
    }
    if (!p || !frame || !seed || c->tick >= 60 || c->cylinder >= 419 || c->timer < epoch ||
        c->timer >= c->now || c->now > UINT64_MAX - UINT32_MAX ||
        castle_start_due(c) <= c->now + 120) {
        return false;
    }
    if (result && (result != 2 || stage != KI1_STAGE_CASTLE_INTERIOR)) {
        return false;
    }
    uint32_t rng = ki_cpu_ai_random_mix(prior, (c->now + 2 + 7 - epoch) >> 1);
    /* 04DC selects one of two stage pairs before E188 loads the
     * background. E16C changes 6238 to Canyon but keeps the original
     * stage 20 transfer. Reject an incompatible requested profile. */
    if (opponent >= sizeof ki_castle_stages / 4 ||
        ki_castle_stages[4 * opponent + (rng & 2)] != stage) {
        return false;
    }
    bool alternate = stage == 20;
    c->now += 15 + 18 + 34 + 52 + (stage == 5) + 4 * alternate;
    if (alternate) {
        stage = 5;
    }
    if (!castle_start_read(c, p[0], p[1])) {
        return false;
    }
    c->now += 6 + 16;
    if (!castle_start_read(c, p[2], p[3])) {
        return false;
    }
    c->now += (stage < 5 ? 13 : 11) + (stage < 5 || stage >= 10 ? 739 : 0) + 29;
    if (!castle_start_read(c, p[4], p[5])) {
        return false;
    }
    c->now += 31;
    if (!castle_start_read(c, p[7], p[8])) {
        return false;
    }
    c->now += 11 + (stage == 1 ? 219 : 71) + 589;
    /* 105B0 masks interrupts around IDENTIFY before 10770 walks both lists. */
    if (castle_start_due(c) <= c->now) {
        return false;
    }
    if (castle_start_due(c) < c->now + 1812) {
        c->now += castle_start_service(c, c->now + 1842);
    }
    c->now += 3454 + 10 * p[6] + 3458 + 10 * p[9];
    if (stage >= 6 && stage <= 8) {
        if (!castle_start_roof(c, stage)) {
            return false;
        }
    } else {
        /* 0744 indexes different Canyon setup data for the boss. */
        unsigned scene = alternate ? 144 : stage == 5 ? 116 : 5;
        c->now += (stage < 6 ? 7 : 10) + scene + 10 + (stage == 5 ? 847 : 61);
    }
    /* 0350 preserves the previous 6204 result in DC29. D2D0
     * branches straight to the store on reset. A second-slot win
     * adds the positive camera offset via D2D8 and D2E4..D2EC. */
    if (result) {
        c->now += 5;
    }
    c->now += 10263 + 2;
    if (castle_start_due(c) <= c->now) {
        return false;
    }
    *frame = (KiArcadeAiFrame){
        .frame = c->now, .epoch = epoch, .timer = {c->timer, c->timer, c->tick}, .flip = 1};
    *seed = rng;
    return true;
}

static inline bool ki_direct_select(KiCastleSelection selection, uint64_t epoch, unsigned stage,
                                    unsigned opponent, KiArcadeAiFrame *frame, uint32_t *seed) {
    return ki_select_with_rng(selection, epoch, stage, opponent, 0, 0, frame, seed);
}

static inline bool ki_castle_select(KiCastleSelection selection, uint64_t epoch,
                                    KiArcadeAiFrame *frame, uint32_t *seed) {
    return ki_direct_select(selection, epoch, 1, 7, frame, seed);
}

typedef struct {
    uint64_t cycles[3], actors, epoch;
    unsigned expected, cursor;
    uint32_t rng;
} KiCastleReady;

static bool castle_ready_plan(void *context, const KiCpuAiClock *engine, const KiGame *g,
                              const uint8_t trails[2]) {
    KiCastleReady *s = context;
    uint64_t entry = engine->entry_cycles;
    if (engine->return_cycles || s->expected || trails[1] || entry > UINT64_MAX - 1695456u ||
        entry < engine->count_epoch || g->simulation.stage != KI1_STAGE_CASTLE_INTERIOR ||
        g->combat.cpu_mask != 2 || g->simulation.fighters[0].character != KI_CHARACTER_COMBO ||
        g->simulation.fighters[1].character != KI_CHARACTER_SABREWULF ||
        g->simulation.tick >= KI_SESSION_CPU_START ||
        g->combat.round_ticks != KI_SESSION_READY_TICKS - g->simulation.tick) {
        return false;
    }
    s->epoch = engine->count_epoch;
    unsigned tick = g->simulation.tick;
    bool first = !tick;
    uint64_t cycle = entry + 36; /* EBAC early return to 0918 */
    for (unsigned p = 0; p < 2; p++) {
        const KiAnimationState *a = &g->animation[p];
        const KiFighter *f = &g->simulation.fighters[p];
        unsigned start = ki_animation_idle_entry(a, p, f);
        if (first != (start == 1)) {
            return false;
        }
        if (!p) {
            /* 0918 to 2060, then through 384C to 6670. */
            cycle += 33 + 276 + (first ? 11 : 0);
        } else {
            /* First actor 3C28 through 2060, then the Sabre prefix. */
            cycle += 219 + 284;
            unsigned bats = g->combat.commands[p].orbit_count;
            if (!(tick & 31) && bats < 3) {
                /* 2B54 / 5044. Six cycles per extra occupied slot,
                 * with a different first initialization path. */
                cycle += first ? 276 : 265 + 6 * bats;
            }
        }

        if (start) {
            s->cycles[s->expected++] = cycle + (first ? 33 : 62);
        }
        /* 6670..67E0. A new timed pose includes DIVU, and the
         * script end runs cleanup and reselects before that pose. */
        cycle += first ? 99 : start ? 131 : a->timer_q8 < 256 ? 59 : 9;
        cycle += (p ? 439 : 64) + (first ? 3 : 0);
    }
    s->cycles[s->expected++] = cycle + 19; /* 3C28 to 3CA4 sample */
    s->rng = engine->rng_state;
    for (unsigned i = 0; i < s->expected; ++i) {
        ki_cpu_ai_random_advance(&s->rng, (s->cycles[i] - s->epoch) >> 1);
    }
    KiCastleClock cost = {0};
    uint8_t order[32];
    bool uncharged_check = !(s->rng & 15);
    memcpy(order, g->effects.order, 32);
    castle_reorder(&cost, order, 1, 1); /* The idle pair reasserts its priority at 0399C. */
    unsigned elapsed = 217 + (uncharged_check ? 12 : 0); /* 03CB8 uncharged check. */
    unsigned intervals[9];
    elapsed += castle_object_cost(&cost, g, order, intervals);
    unsigned bats = g->combat.commands[1].orbit_count;
    if (!(tick & 31) && bats < 3) {
        /* 050C4 fresh script setup, initial height and scale. */
        if (!castle_reorder(&cost, order, 6 + bats, 30)) {
            return false;
        }
        elapsed += 729;
        bats++;
    }

    s->actors = s->cycles[s->expected - 1] + elapsed + 8 * (26 - bats) + 1224;
    return !cost.failed;
}

static uint64_t castle_ready_sample(void *context, const KiCpuAiClock *engine, bool damage,
                                    unsigned victim, unsigned range) {
    (void)victim;
    (void)range;
    KiCastleReady *s = context;
    if (damage || engine->count_epoch != s->epoch || s->cursor >= s->expected) {
        return 0;
    }
    return s->cycles[s->cursor++];
}

/* Direct 09A4..1300 with two idle fighters, four stationary stage
 * objects and no camera shake. 19F44 visits all occupied actors, but
 * a bat can fail either the near-plane or X-range check. */
static unsigned castle_ready_world(const KiGame *g, unsigned decode) {
    unsigned bats = g->combat.commands[1].orbit_count;

    unsigned projection = 652 + 29 * (bats - 1);
    for (unsigned i = 6; i < 6 + bats; i++) {
        const KiEffect *bat = &g->effects.actors[i];
        if (bat->scale) {
            projection += 27;
        } else {
            const float c = 0.998451173305511474609375f;
            const float sn = 0.0556353218853473663330078125f;
            const float cz = (68608.0f - 58368.0f * c) / 65536.0f;
            const KiFlatEffectCamera view =
                ki_flat_effect_camera(g->simulation.camera_x_q8, g->simulation.camera_y_q8);
            float y = (bat->y * 0.0000152f + 3.0f) - view.y;
            float z = bat->z * 0.0000152f - cz;
            if (z * c - y * sn >= 0.05f) {
                projection += 12;
            }
        }
    }
    unsigned prepare = 12 + 1821 + 15 * (bats - 1) + 12 + 7;
    unsigned background = 2 + 1192 + 453 + 21 * (bats - 1) + 8 + 205 + 2 + decode + 9 + 2;
    /* 0EEC selects the higher P2. 0F00..0F04 run when the
     * higher fighter is at least 32 pixels above the floor. */
    int y0 = g->simulation.fighters[0].elevation_q8;
    int y1 = g->simulation.fighters[1].elevation_q8;
    unsigned height = (y1 > y0) + 2 * ((y1 > y0 ? y1 : y0) >= 32 * 256);
    return prepare + projection + background + height;
}

/* READY has a single timer gate and two nines on the HUD. The digit
 * setup shortens after frame 33. The first voice uses one additional
 * cycle relative to the second call. */
static inline bool ki_castle_ready_finish(const KiCastleReady *ready, const KiCastleBanks *banks,
                                          const KiGame *before, const KiGame *after,
                                          const KiArcadeAiFrame *phase, KiCpuAiFrameWindow *next) {
    unsigned t = before->simulation.tick;
    if (t >= KI_SESSION_CPU_START || after->simulation.tick != t + 1 ||
        after->combat.commands[1].orbit_count != 1 + t / 32 || !ready->expected ||
        ready->cursor != ready->expected || ready->epoch != phase->epoch ||
        after->simulation.camera_x_q8 < 0 || ready->actors > UINT64_MAX - 2 * 1695456u) {
        return false;
    }
    KiCastleClock cost = {0};
    unsigned camera = castle_camera_cost(&cost, after->simulation.camera_x_q8);
    /* 00DF0..00E10 takes one extra move when the midpoint step
     * saturates. Tick zero sets the previous winner offset inside the
     * trial, before the first camera update. */
    int delta = after->simulation.target_x_q8 - before->simulation.camera_x_q8;
    bool capped = t ? (delta < -8192 || delta >= 8200)
                    : after->simulation.camera_x_q8 != after->simulation.target_x_q8;
    unsigned world = castle_ready_world(after, camera) + capped;
    uint32_t duration;
    if (cost.failed ||
        !ki_castle_display_time(banks, &cost.work, before, after, world, &duration)) {
        return false;
    }
    uint64_t gate = ready->actors + duration;
    uint64_t end = ready->actors + world;
    if (!ki_cpu_ai_frame_window_bounded(next, phase->epoch, phase->frame, ready->actors, gate,
                                        phase->flip, phase->timer, 64)) {
        /* A second service may approach the video edge. Bound the
         * first service in the map decoder before predicting the wait. */
        const unsigned period = 2 * 0xcb735u;
        uint64_t due = phase->timer.latest + period;
        if (due >= end || due < end - camera - 11) {
            return false;
        }
        KiCpuAiTimerWindow mid = {phase->timer.earliest + period + 30, due + 64,
                                  (phase->timer.tick + 1) % 60};
        castle_work_timer(&mid, phase->timer, banks, after, end - camera - 11, end,
                          cost.work.display, &cost.work);
        if (mid.latest >= due + 64 ||
            !ki_cpu_ai_frame_window_bounded(next, phase->epoch, phase->frame, ready->actors, gate,
                                            phase->flip, phase->timer, mid.latest - due)) {
            return false;
        }
    }
    if (next->service_in_work) {
        const unsigned period = 2 * 0xcb735u;
        KiCpuAiTimerWindow mid = {phase->timer.earliest + period + 30,
                                  phase->timer.latest + period + 64, (phase->timer.tick + 1) % 60};
        castle_work_timer(next->service_in_wait ? &mid : &next->timer, phase->timer, banks, after,
                          end - camera - 11, end, cost.work.display + (t == 31 ? 0 : cost.work.hud),
                          &cost.work);
        if (next->service_in_wait) {
            castle_wait_timer(&next->timer, mid, next->gate);
        }
    }
    return true;
}

/* Run on a disposable trial, like ki_arcade_ai_step_clocked. A rejected
 * step must not replace the live state. Buffer any external sound sink. */
static inline bool ki_castle_ready_trial(KiArcadeAi *ai, KiGame *game, const KiTickInput *input,
                                         KiSoundSink sound, void *context,
                                         const KiCastleBanks *banks, const KiGame *before,
                                         const KiArcadeAiFrame *phase, KiCastleReady *ready,
                                         KiCpuAiFrameWindow *next) {
    if (!game || !ai || !input || !before || before == game || !phase || !ready || !next ||
        !banks || !banks->effects.data || banks->effects.size < KI_FX_BYTES ||
        phase->frame > UINT64_MAX - 1695456u || input->tick >= KI_SESSION_CPU_START ||
        input->tick != before->simulation.tick || input->tick != game->simulation.tick) {
        return false;
    }
    *ready = (KiCastleReady){0};
    KiArcadeAiTiming time = {.frame = phase->frame,
                             .entry = phase->frame + 140,
                             .epoch = phase->epoch,
                             .plan_actors = castle_ready_plan,
                             .sample = castle_ready_sample,
                             .context = ready};
    return ki_arcade_ai_step_clocked(ai, game, banks->effects.data, input, sound, context, &time) &&
           ai->rng_state == ready->rng &&
           ki_castle_ready_finish(ready, banks, before, game, phase, next);
}
