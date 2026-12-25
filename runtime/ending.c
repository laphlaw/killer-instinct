/* Loads ending and boss clips and schedules their overlays, credits, and sound. */
#include "ending.h"
#include <string.h>

static unsigned le16(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8;
}

static unsigned le32(const uint8_t *p) {
    return le16(p) | le16(p + 2) << 16;
}

static const uint8_t *prefix_source(const uint8_t *p, unsigned address, unsigned n) {
    unsigned base = le32(p + 16), bytes = le32(p + 20);
    return address >= base && address - base <= bytes && n <= bytes - (address - base)
               ? p + 32 + address - base
               : NULL;
}

static const uint8_t *source(const KiEndings *s, unsigned address, unsigned n) {
    return prefix_source(s->data, address, n);
}

static unsigned directory_count(const uint8_t *p) {
    return (le32(p + 28) - le32(p + 24) - 64) / 16;
}

static const uint8_t *directory_entry(const uint8_t *p, unsigned asset) {
    const uint8_t *t = p + le32(p + 24);
    for (unsigned i = 0; i < directory_count(p); ++i) {
        if (le32(t + i * 16) == asset) {
            return t + i * 16;
        }
    }
    return NULL;
}

static const uint8_t *entry(const KiEndings *s, unsigned asset) {
    return directory_entry(s->data, asset);
}

static int directory_valid(const uint8_t *p, size_t prefix_bytes, size_t logical_bytes) {
    if (!p || prefix_bytes < KI_ENDINGS_LEGACY_DIRECTORY_BYTES ||
        logical_bytes < KI_ENDINGS_LEGACY_DIRECTORY_BYTES || logical_bytes > UINT32_MAX ||
        memcmp(p, "KIED", 4) || le32(p + 4) != 2 || le32(p + 8) != logical_bytes ||
        le32(p + 12) != 32 || le32(p + 16) != 0x8803cf28 || le32(p + 20) != 0x414f0 - 0x3cf28 ||
        le32(p + 24) != 32 + le32(p + 20) ||
        (le32(p + 28) != KI_ENDINGS_DIRECTORY_BYTES &&
         le32(p + 28) != KI_ENDINGS_LEGACY_DIRECTORY_BYTES) ||
        le32(p + 28) > prefix_bytes || le32(p + 28) > logical_bytes) {
        return 0;
    }
    const uint8_t *z = p + le32(p + 28) - 64;
    for (unsigned i = 0; i < 64; ++i) {
        if (z[i] > 238 || (z[i] & 1) || (z[i] % 32) > 14) {
            return 0;
        }
    }
    for (unsigned i = 0; i < directory_count(p); ++i) {
        const uint8_t *e = p + le32(p + 24) + i * 16;
        unsigned off = le32(e + 4), n = le32(e + 8), frames = le32(e + 12);
        if (off < le32(p + 28) || off > logical_bytes || n < 5 || n > UINT32_MAX / 8u ||
            n > logical_bytes - off || !frames || frames > UINT16_MAX) {
            return 0;
        }
        for (unsigned j = 0; j < i; ++j) {
            if (le32(e) == le32(p + le32(p + 24) + j * 16)) {
                return 0;
            }
        }
    }
    unsigned clips = le32(p + 28) == KI_ENDINGS_DIRECTORY_BYTES ? KI_ENDING_MOVIE_CLIPS : 35;
    for (unsigned clip = 0; clip < clips; ++clip) {
        const KiEndingSceneInfo *info = ki_ending_clip(clip);
        unsigned id = info->id;
        const uint8_t *d = prefix_source(p, 0x8803dc10 + id * 28, 28);
        unsigned count = 0;
        if (!d || le16(d + 2) != info->asset || (le16(d) & 7) + 1 != info->segments ||
            le32(d + 16) != info->hold) {
            return 0;
        }
        for (unsigned i = 0; i < info->segments; ++i) {
            const uint8_t *e = directory_entry(p, info->asset + i);
            if (!e) {
                return 0;
            }
            count += le32(e + 12);
        }
        if (count != info->frames) {
            return 0;
        }
        unsigned tp = le32(d + 12);
        const uint8_t *t = tp ? prefix_source(p, tp, 8) : NULL;
        if (tp && !t) {
            return 0;
        }
        if (t) {
            unsigned lines = le32(t + 4);
            if (lines > 32 || !prefix_source(p, tp + 8, lines * 4)) {
                return 0;
            }
            for (unsigned i = 0; i < lines; ++i) {
                const uint8_t *l = prefix_source(p, le32(t + 8 + i * 4), 4);
                if (!l || l[1] > 4 || l[2] > 127) {
                    return 0;
                }
                unsigned n = 0;
                while (n < 127) {
                    const uint8_t *c = prefix_source(p, le32(t + 8 + i * 4) + 3 + n, 1);
                    if (!c) {
                        return 0;
                    }
                    if (!*c) {
                        break;
                    }
                    ++n;
                }
                if (n == 127) {
                    return 0;
                }
            }
        }
        unsigned ep = le32(d + 8);
        if (ep) {
            unsigned i = 0;
            for (; i < 512; ++i) {
                const uint8_t *e = prefix_source(p, ep + i * 4, 4);
                if (!e) {
                    return 0;
                }
                if ((int16_t)le16(e) < 0) {
                    break;
                }
            }
            if (i == 512) {
                return 0;
            }
        }
    }
    return 1;
}

int ki_endings_view_init(KiEndingsView *s, const void *prefix, size_t prefix_bytes,
                         size_t logical_bytes) {
    if (!s) {
        return 0;
    }
    *s = (KiEndingsView){0};
    if (!directory_valid(prefix, prefix_bytes, logical_bytes)) {
        return 0;
    }
    s->data = prefix;
    s->bytes = logical_bytes;
    return 1;
}

static KiEndingsView metadata_view(const KiEndings *s) {
    return (KiEndingsView){s ? s->data : NULL, s ? s->bytes : 0};
}

static const uint8_t *view_source(const KiEndingsView *s, unsigned address, unsigned n) {
    return prefix_source(s->data, address, n);
}

int ki_endings_clip_info(const void *prefix, size_t prefix_bytes, size_t logical_bytes,
                         unsigned asset, KiMovieClipInfo *info) {
    if (!info) {
        return 0;
    }
    *info = (KiMovieClipInfo){0};
    const uint8_t *p = prefix;
    if (!directory_valid(p, prefix_bytes, logical_bytes)) {
        return 0;
    }
    const uint8_t *e = directory_entry(p, asset);
    if (!e) {
        return 0;
    }
    *info = (KiMovieClipInfo){le32(e + 4), le32(e + 8), le32(e + 12)};
    return 1;
}

int ki_endings_init(KiEndings *s, const void *data, size_t bytes) {
    if (!s) {
        return 0;
    }
    memset(s, 0, sizeof(*s));
    const uint8_t *p = data;
    if (!directory_valid(p, bytes, bytes)) {
        return 0;
    }
    const uint8_t *q = prefix_source(p, 0x88041470, 128), *z = p + le32(p + 28) - 64;
    for (unsigned i = 0; i < directory_count(p); ++i) {
        const uint8_t *e = p + le32(p + 24) + i * 16;
        KiMovie m;
        if (!ki_movie_init(&m, p + le32(e + 4), le32(e + 8), q, z) || m.frames != le32(e + 12)) {
            return 0;
        }
    }
    s->data = p;
    s->bytes = bytes;
    s->player.character = ~0u;
    return 1;
}

int ki_endings_selected_init(KiEndings *s, const void *prefix, size_t prefix_bytes,
                             size_t logical_bytes, const unsigned *asset_ids,
                             const void *const *clips, const size_t *clip_bytes, unsigned count) {
    if (!s) {
        return 0;
    }
    memset(s, 0, sizeof(*s));
    const uint8_t *p = prefix;
    if (count > KI_ENDINGS_SELECTED_CLIPS || (count && (!asset_ids || !clips || !clip_bytes)) ||
        !directory_valid(p, prefix_bytes, logical_bytes)) {
        return 0;
    }
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *e = directory_entry(p, asset_ids[i]);
        KiMovie m;
        if (!e || clip_bytes[i] != le32(e + 8) ||
            !ki_movie_init(&m, clips[i], clip_bytes[i], prefix_source(p, 0x88041470, 128),
                           p + le32(p + 28) - 64) ||
            m.frames != le32(e + 12)) {
            return 0;
        }
        for (unsigned j = 0; j < i; ++j) {
            if (asset_ids[i] == asset_ids[j]) {
                return 0;
            }
        }
    }
    s->data = p;
    s->bytes = logical_bytes;
    s->selected = 1;
    s->selected_count = count;
    s->player.character = ~0u;
    for (unsigned i = 0; i < count; ++i) {
        s->selected_assets[i] = asset_ids[i];
        s->selected_data[i] = clips[i];
        s->selected_bytes[i] = clip_bytes[i];
    }
    return 1;
}

static const uint8_t *clip_data(const KiEndings *s, unsigned asset, const uint8_t *e,
                                size_t *bytes) {
    if (s->selected) {
        for (unsigned i = 0; i < s->selected_count; ++i) {
            if (s->selected_assets[i] == asset) {
                *bytes = s->selected_bytes[i];
                return s->selected_data[i];
            }
        }
        return NULL;
    }
    *bytes = le32(e + 8);
    return s->data + le32(e + 4);
}

typedef void (*EndingTextDraw)(KiSelection *, uint16_t *, const char *, int, int, unsigned,
                               unsigned, uint16_t);

static void text(const KiEndingsView *s, KiSelection *selection, const uint8_t *t, unsigned updates,
                 uint16_t *p, EndingTextDraw draw) {
    const uint8_t *colors = view_source(s, 0x8803daec, 10);
    unsigned n = le32(t + 4), completed = 0, chars = 0;
    int wait = 0, finished = 0;
    for (unsigned i = 0; i < updates && completed < n; ++i) {
        const uint8_t *l = view_source(s, le32(t + 8 + completed * 4), 4);
        const char *str = (const char *)l + 3;
        unsigned last = chars ? (unsigned char)str[chars - 1] : l[2];
        if (!last && !finished) {
            finished = 1;
            wait = l[2];
        }
        if (--wait <= 0) {
            if (finished) {
                ++completed;
                chars = ~0u;
                finished = 0;
            }
            ++chars;
            wait = 2;
        }
    }
    int x = (int16_t)le16(t), y = (int16_t)le16(t + 2);
    for (unsigned i = 0; i < completed; ++i) {
        const uint8_t *l = view_source(s, le32(t + 8 + i * 4), 4);
        draw(selection, p, (const char *)l + 3, x + (int8_t)l[0], y, 2, 1, le16(colors + 2 * l[1]));
        y += 17;
    }
    if (completed < n && chars) {
        const uint8_t *l = view_source(s, le32(t + 8 + completed * 4), 4);
        char prefix[128];
        unsigned len = chars - 1;
        size_t length = strlen((const char *)l + 3);
        if (len > length) {
            len = (unsigned)length;
        }
        memcpy(prefix, l + 3, len);
        prefix[len] = 0;
        draw(selection, p, prefix, x + (int8_t)l[0], y, 2, 1, le16(colors + 2 * l[1]));
    }
}

static int endings_overlay(const KiEndingsView *s, KiSelection *selection, unsigned id,
                           unsigned local, uint16_t *p, EndingTextDraw draw) {
    if (!s || !s->data || s->bytes < KI_ENDINGS_LEGACY_DIRECTORY_BYTES || !selection ||
        !selection->data || !selection->metadata || !selection->bank || !selection->palettes ||
        selection->bank_size < 256 || !p) {
        return 0;
    }
    const KiEndingSceneInfo *info = ki_ending_source_scene(id);
    if (!info || local >= ki_ending_scene_ticks(info)) {
        return 0;
    }
    const uint8_t *d = view_source(s, 0x8803dc10 + id * 28, 28);
    if (!d) {
        return 0;
    }
    unsigned tp = le32(d + 12);
    if (tp) {
        text(s, selection, view_source(s, tp, 8), ki_ending_picture_step(info, local), p, draw);
    }
    return 1;
}

int ki_endings_view_overlay(const KiEndingsView *s, KiSelection *selection, unsigned id,
                            unsigned local, uint16_t *p) {
    return endings_overlay(s, selection, id, local, p, ki_selection_text_left_ink);
}

int ki_endings_view_overlay_rgba(const KiEndingsView *s, KiSelection *selection, unsigned id,
                                 unsigned local, uint16_t *p) {
    return endings_overlay(s, selection, id, local, p, ki_selection_text_left_ink_rgba);
}

int ki_endings_overlay(const KiEndings *s, KiSelection *selection, unsigned id, unsigned local,
                       uint16_t *p) {
    KiEndingsView v = metadata_view(s);
    return ki_endings_view_overlay(&v, selection, id, local, p);
}

static int scene_draw(KiEndings *s, KiSelection *selection, const KiEndingSceneInfo *info,
                      unsigned local, uint16_t *p) {
    if (!s->data || !info) {
        return 0;
    }
    unsigned frame = local / info->cadence + 1;
    if (frame > info->frames) {
        frame = info->frames;
    }
    unsigned asset = info->asset;
    const uint8_t *e = NULL;
    for (unsigned i = 0; i < info->segments; ++i, ++asset) {
        e = entry(s, asset);
        if (!e) {
            return 0;
        }
        if (frame <= le32(e + 12)) {
            break;
        }
        frame -= le32(e + 12);
    }
    size_t bytes = 0;
    const uint8_t *clip = clip_data(s, asset, e, &bytes);
    if (!clip) {
        return 0;
    }
    KiMoviePlayer *player = &s->player;
    if (player->character != asset || player->decoder.decoded > frame) {
        if (!ki_movie_init(&player->decoder, clip, bytes, source(s, 0x88041470, 128),
                           s->data + le32(s->data + 28) - 64)) {
            return 0;
        }
        player->character = asset;
        memset(player->pixels, 0, sizeof(player->pixels));
    }
    while (player->decoder.decoded < frame) {
        if (ki_movie_frame_at(&player->decoder, player->pixels, info->x, info->y, 0) != 1) {
            return 0;
        }
    }
    memcpy(p, player->pixels, sizeof(player->pixels));
    return ki_endings_overlay(s, selection, info->id, local, p);
}

static void scene_events(const KiEndingsView *s, unsigned ch, const KiEndingSceneInfo *info,
                         unsigned local, unsigned session_tick, KiSoundSink sink, void *context) {
    if (!s || !s->data || s->bytes < KI_ENDINGS_LEGACY_DIRECTORY_BYTES || !sink) {
        return;
    }
    if (!info || local >= info->frames * info->cadence || local % info->cadence) {
        return;
    }
    unsigned index = local / info->cadence;
    const uint8_t *d = view_source(s, 0x8803dc10 + info->id * 28, 28);
    unsigned ep = le32(d + 8);
    if (ep) {
        for (unsigned i = 0; i < 512; ++i) {
            const uint8_t *e = view_source(s, ep + i * 4, 4);
            if ((int16_t)le16(e) < 0) {
                break;
            }
            if (le16(e) == index) {
                KiSoundEvent event = {.tick = session_tick,
                                      .source = 0x88029f48,
                                      .value = le16(e + 2),
                                      .character = ch,
                                      .side = 0,
                                      .direct = 1};
                sink(context, &event);
            }
        }
    }
}

int ki_endings_draw(KiEndings *s, KiSelection *sel, unsigned ch, unsigned tick, uint16_t *p) {
    unsigned local = 0;
    const KiEndingSceneInfo *i = ki_ending_at(ch, tick, &local);
    return scene_draw(s, sel, i, local, p);
}

int ki_boss_draw(KiEndings *s, KiSelection *sel, unsigned death_kind, unsigned tick, uint16_t *p) {
    unsigned local = 0;
    const KiEndingSceneInfo *i = ki_boss_at(death_kind, tick, &local);
    return scene_draw(s, sel, i, local, p);
}

void ki_endings_view_events(const KiEndingsView *s, unsigned ch, unsigned tick, unsigned now,
                            KiSoundSink sink, void *c) {
    unsigned local = 0;
    const KiEndingSceneInfo *i = ki_ending_at(ch, tick, &local);
    scene_events(s, ch, i, local, now, sink, c);
}

void ki_boss_view_events(const KiEndingsView *s, unsigned death_kind, unsigned tick, unsigned now,
                         KiSoundSink sink, void *c) {
    unsigned local = 0;
    const KiEndingSceneInfo *i = ki_boss_at(death_kind, tick, &local);
    scene_events(s, 10, i, local, now, sink, c);
}

typedef void (*CreditsTextDraw)(KiSelection *, uint16_t *, const char *, int, int, unsigned,
                                uint16_t);

static int credits_canvas(const KiEndingsView *s, KiSelection *sel, int y, uint16_t *p,
                          CreditsTextDraw draw) {
    unsigned at = 0x8803cf39;
    uint16_t color = 0x7fff;
    for (unsigned line = 0; line < 200; ++line) {
        const uint8_t *q = view_source(s, at, 1);
        if (!q) {
            return 0;
        }
        if (*q == 128) {
            return 1;
        }
        if (!*q) {
            y += 16;
            ++at;
            color = 0x7fff;
            continue;
        }
        const char *str = (const char *)q;
        unsigned n = 0;
        while (n < 128) {
            const uint8_t *c = view_source(s, at + n, 1);
            if (!c) {
                return 0;
            }
            if (!*c) {
                break;
            }
            ++n;
        }
        if (n == 128) {
            return 0;
        }
        if (y >= -16 && y < 240) {
            draw(sel, p, str, 160, y, 2, color);
        }
        y += 16;
        at += n + 1;
        color = 0x7fef;
    }
    return 0;
}

int ki_credits_view_draw(const KiEndingsView *s, KiSelection *sel, unsigned tick, uint16_t *p) {
    /* Derive both source displays from the timeline. Drawing never advances or
     * retains the scroll: sparse/restore/window renders must agree. */
    if (!s || !s->data || s->bytes < KI_ENDINGS_LEGACY_DIRECTORY_BYTES || !sel || !p) {
        return 0;
    }
    memset(p, 0, 320 * 240 * 2);
    int y = 239 - (int)(tick / 2);
    if (!credits_canvas(s, sel, y, p, ki_selection_text_color)) {
        return 0;
    }
    if (tick & 1) {
        for (unsigned i = 0; i < 320 * 240; ++i) {
            unsigned a = p[i], b = i + 320 < 320 * 240 ? p[i + 320] : 0;
            p[i] = ((a + b) - ((a ^ b) & 0x421)) >> 1;
        }
    }
    return 1;
}

int ki_credits_view_raster_rgba(const KiEndingsView *s, KiSelection *sel, unsigned tick,
                                uint16_t *p) {
    return s && s->data && s->bytes >= KI_ENDINGS_DIRECTORY_BYTES && sel && p &&
           credits_canvas(s, sel, 239 - (int)(tick / 2), p, ki_selection_text_color_rgba);
}

void ki_endings_events(const KiEndings *s, unsigned ch, unsigned tick, unsigned now,
                       KiSoundSink sink, void *c) {
    KiEndingsView v = metadata_view(s);
    ki_endings_view_events(&v, ch, tick, now, sink, c);
}

void ki_boss_events(const KiEndings *s, unsigned kind, unsigned tick, unsigned now,
                    KiSoundSink sink, void *c) {
    KiEndingsView v = metadata_view(s);
    ki_boss_view_events(&v, kind, tick, now, sink, c);
}

int ki_credits_draw(const KiEndings *s, KiSelection *sel, unsigned tick, uint16_t *p) {
    KiEndingsView v = metadata_view(s);
    return ki_credits_view_draw(&v, sel, tick, p);
}

void ki_credits_events(unsigned tick, unsigned session_tick, KiSoundSink sink, void *context) {
    /* Both tracks use DCS channel 0. Allow the entry stop to execute before
     * the opening credits track replaces its program. */
    if (tick != 1 && tick != 1877) {
        return;
    }
    const KiSoundEvent event = {.tick = session_tick,
                                .source = tick == 1 ? 0x8802a4dc : 0x8802a5f8,
                                .value = tick == 1 ? 77 : 78,
                                .direct = 1};
    sink(context, &event);
}
