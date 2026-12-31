/* Selects attract-mode scenes and drives their video, overlays, and sound cues. */
#include "attract.h"
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#ifndef KI_FRAME_EXPORT
#include "build/generated/attract_overlay_data.h"
#endif

static unsigned le32(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

static const uint8_t *entry(const KiAttractMedia *s, unsigned id) {
    for (unsigned i = 0; i < le32(s->data + 12); ++i) {
        const uint8_t *e = s->data + 224 + i * 16;
        if (le32(e) == id) {
            return e;
        }
    }
    return NULL;
}

unsigned ki_attract_scene_at(unsigned cycle, unsigned *tick) {
    for (unsigned i = 0;; ++i) {
        unsigned scene = ki_attract_cycle_scene(cycle, i);
        if (scene == KI_ATTRACT_SCENES) {
            return scene;
        }
        unsigned n = ki_attract_scene_ticks(scene);
        if (*tick < n) {
            return scene;
        }
        *tick -= n;
    }
}

int ki_attract_media_init(KiAttractMedia *s, const void *data, size_t bytes) {
    memset(s, 0, sizeof(*s));
    const uint8_t *p = data;
    if (!p || bytes < 528 || memcmp(p, "KIAT", 4) || le32(p + 4) != 2 || le32(p + 8) != bytes ||
        le32(p + 12) != KI_ATTRACT_STREAMS || le32(p + 16) != 32 || le32(p + 20) != 160 ||
        le32(p + 24) != 224 || le32(p + 28) != 528) {
        return 0;
    }
    s->data = p;
    s->bytes = bytes;
    for (unsigned i = 0; i < KI_ATTRACT_STREAMS; ++i) {
        const uint8_t *e = p + 224 + i * 16;
        unsigned off = le32(e + 4), n = le32(e + 8);
        KiMovie m;
        if (off < 528 || off > bytes || n > bytes - off ||
            !ki_movie_init(&m, p + off, n, p + 32, p + 160) || m.frames != le32(e + 12)) {
            return 0;
        }
        for (unsigned j = 0; j < i; ++j) {
            if (le32(e) == le32(p + 224 + j * 16)) {
                return 0;
            }
        }
    }
    for (unsigned i = 0; i < KI_ATTRACT_SCENES; ++i) {
        unsigned frames = 0;
        const KiAttractScene *c = &ki_attract_scenes[i];
        for (unsigned j = 0; j < c->segments; ++j) {
            const uint8_t *e = entry(s, c->asset + j);
            if (!e) {
                return 0;
            }
            frames += le32(e + 12);
        }
        if (frames != c->frames) {
            return 0;
        }
    }
    s->player.character = ~0u;
    return 1;
}

static int draw_scene(KiAttractMedia *s, unsigned scene, unsigned tick, uint16_t *p) {
    if (!s->data || scene == KI_ATTRACT_SCENES) {
        return 0;
    }
    const KiAttractScene *c = &ki_attract_scenes[scene];
    unsigned frame = ki_attract_scene_frame(scene, tick);
    unsigned asset = c->asset;
    const uint8_t *e = NULL;
    for (unsigned i = 0; i < c->segments; ++i, ++asset) {
        e = entry(s, asset);
        if (frame <= le32(e + 12)) {
            break;
        }
        frame -= le32(e + 12);
    }
    KiMoviePlayer *v = &s->player;
    if (v->character != asset || v->decoder.decoded > frame) {
        if (!ki_movie_init(&v->decoder, s->data + le32(e + 4), le32(e + 8), s->data + 32,
                           s->data + 160)) {
            return 0;
        }
        v->character = asset;
        memset(v->pixels, 0, sizeof(v->pixels));
    }
    while (v->decoder.decoded < frame) {
        if (ki_movie_frame_at(&v->decoder, v->pixels, c->x, c->y, 0) != 1) {
            return 0;
        }
    }
    memcpy(p, v->pixels, sizeof(v->pixels));
    return 1;
}

#ifndef KI_FRAME_EXPORT
static void scene_events(const KiAttractMedia *s, unsigned scene, unsigned tick, unsigned now,
                         KiSoundSink sink, void *ctx) {
    if ((s && !s->data) || !sink || scene == KI_ATTRACT_SCENES) {
        return;
    }
    unsigned frame = ki_attract_scene_frame(scene, tick) - 1;
    if (tick >= ki_attract_scene_ticks(scene) ||
        tick != ki_attract_scene_frame_tick(scene, frame)) {
        return;
    }
    for (unsigned i = 0; i < sizeof(ki_attract_events) / sizeof(*ki_attract_events); ++i) {
        if (ki_attract_events[i].scene == scene && ki_attract_events[i].frame == frame) {
            KiSoundEvent e = {.tick = now,
                              .source = 0x88029f48,
                              .value = ki_attract_events[i].command,
                              .direct = 1};
            sink(ctx, &e);
        }
    }
}
#endif

int ki_attract_media_draw(KiAttractMedia *s, unsigned cycle, unsigned tick, uint16_t *p) {
    unsigned scene = ki_attract_scene_at(cycle, &tick);
    return draw_scene(s, scene, tick, p);
}

#ifndef KI_FRAME_EXPORT
void ki_attract_media_events(const KiAttractMedia *s, unsigned cycle, unsigned tick, unsigned now,
                             KiSoundSink sink, void *ctx) {
    unsigned scene = ki_attract_scene_at(cycle, &tick);
    scene_events(s, scene, tick, now, sink, ctx);
}

unsigned ki_attract_arcade_scene_at(unsigned cycle, unsigned *tick) {
    for (unsigned i = 0;; ++i) {
        unsigned scene = ki_attract_arcade_scene(cycle, i);
        if (scene == KI_ATTRACT_SCENES) {
            return scene;
        }
        unsigned n = ki_attract_arcade_scene_ticks(cycle, scene);
        if (*tick < n) {
            return scene;
        }
        *tick -= n;
    }
}

int ki_attract_arcade_draw(KiAttractMedia *s, unsigned cycle, unsigned tick, uint16_t *p) {
    unsigned scene = ki_attract_arcade_scene_at(cycle, &tick);
    if (scene == KI_ATTRACT_ARCADE_BLANK) {
        memset(p, 0, 320 * 240 * sizeof(*p));
        return 1;
    }
    return draw_scene(s, scene, tick, p);
}

void ki_attract_arcade_events(const KiAttractMedia *s, unsigned cycle, unsigned tick, unsigned now,
                              KiSoundSink sink, void *ctx) {
    unsigned scene = ki_attract_arcade_scene_at(cycle, &tick);
    if (scene != KI_ATTRACT_ARCADE_BLANK) {
        scene_events(s, scene, tick, now, sink, ctx);
    }
}

static void credits_draw(KiSelection *s, uint16_t *p, unsigned credits) {
    if (!credits) {
        return;
    }
    char label[4];
    snprintf(label, sizeof label, "%u", credits > 99 ? 99 : credits);
    ki_selection_text(s, p, "CREDITS", 148, 220, 2, 0);
    ki_selection_text_source(s, p, label, 186, 221, 2, 0x7fff, 0);
}

static void price_draw(KiSelection *s, uint16_t *p, unsigned value, int x, int y) {
    char digits[4];
    snprintf(digits, sizeof digits, "%03u", value > 999 ? 999 : value);
    unsigned started = 0, scale = s->metadata[184] | s->metadata[185] << 8;
    for (unsigned i = 0; i < 3; ++i) {
        unsigned digit = digits[i] - '0';
        if (digit) {
            started = 1;
        }
        if (started || i == 2) {
            char glyph[2] = {digits[i], 0};
            ki_selection_text_source(s, p, glyph, x, y, 2, 0x3fff, 0);
        }
        x += (s->metadata[digit] * scale) >> 12;
    }
}

static void arcade_overlay(KiSelection *s, uint16_t *p, unsigned cycle, unsigned tick,
                           unsigned credits, unsigned start_price, unsigned continue_price,
                           bool coinage, bool rgba) {
    unsigned index = 0;
    for (;; ++index) {
        unsigned scene = ki_attract_arcade_scene(cycle, index);
        if (scene == KI_ATTRACT_SCENES) {
            return;
        }
        unsigned length = ki_attract_arcade_scene_ticks(cycle, scene);
        if (tick < length) {
            break;
        }
        tick -= length;
    }
    unsigned scene = ki_attract_arcade_scene(cycle, index);
    if (index >= 2 || cycle) {
        if (rgba) {
            ki_selection_art_logo_rgba(&s->art, p);
        } else {
            ki_selection_art_logo(&s->art, p);
        }
    }
    if (coinage && index == 7 + (cycle ? 2 : 0)) {
        memset(p + 80 * 320, 0, 160 * 320 * sizeof(*p));
        ki_selection_text_color(s, p, " CREDITS TO START", 170, 145, 2, 0x3fff);
        ki_selection_text_color(s, p, " CREDITS TO CONTINUE", 170, 156, 2, 0x3fff);
        price_draw(s, p, start_price, 70, 145);
        price_draw(s, p, continue_price, 55, 156);
        ki_selection_text_color(s, p, "1 CREDIT/1 COIN", 160, 167, 2, 0x7fef);
        ki_selection_art_logo(&s->art, p);
        credits_draw(s, p, credits);
        return;
    }
    if (scene < 6 || scene >= KI_ATTRACT_SCENES) {
        if (coinage) {
            credits_draw(s, p, credits);
        }
        return;
    }
    const KiAttractText *block = &ki_attract_text[(cycle ? 10 : 0) + scene - 6];
    unsigned completed = 0, chars = 0, wait = 0, finished = 0;
    unsigned updates = ki_attract_story_step(scene, tick);
    /* Original29fdc checks the byte before the text on the first update.
     * A zero pause marks the line complete, so it appears whole on the next draw.
     * Other lines type at two updates per character, then pause. */
    for (unsigned n = 0; n < updates && completed < block->count; ++n) {
        const unsigned char *line = block->lines[completed];
        unsigned length = (unsigned)strlen((const char *)line + 3);
        if (!finished && (chars ? chars - 1 >= length : line[2] == 0)) {
            finished = 1;
            wait = line[2];
        }
        if (wait) {
            --wait;
        }
        if (!wait) {
            if (finished) {
                ++completed;
                chars = 0;
                finished = 0;
            } else {
                ++chars;
            }
            wait = 2;
        }
    }
    static const uint16_t colors[] = {0x7fff, 0, 0x001f, 0x03e0, 0x7c00};
    for (unsigned i = 0; i < block->count && i <= completed; ++i) {
        const unsigned char *line = block->lines[i];
        char label[128];
        size_t length = strlen((const char *)line + 3);
        if (i == completed && length > (chars ? chars - 1 : 0)) {
            length = chars ? chars - 1 : 0;
        }
        if (length >= sizeof label) {
            length = sizeof(label) - 1;
        }
        memcpy(label, line + 3, length);
        label[length] = 0;
        if (rgba) {
            ki_selection_text_source_rgba(s, p, label, block->x + (int8_t)line[0],
                                          block->y + (int)i * 17, 2, colors[line[1]], 0);
        } else {
            ki_selection_text_source(s, p, label, block->x + (int8_t)line[0],
                                     block->y + (int)i * 17, 2, colors[line[1]], 0);
        }
    }
    if (coinage) {
        credits_draw(s, p, credits);
    }
}

void ki_attract_arcade_overlay(KiSelection *s, uint16_t *p, unsigned cycle, unsigned tick,
                               unsigned credits, unsigned start_price, unsigned continue_price) {
    arcade_overlay(s, p, cycle, tick, credits, start_price, continue_price, true, false);
}

void ki_attract_home_overlay(KiSelection *s, uint16_t *p, unsigned cycle, unsigned tick) {
    arcade_overlay(s, p, cycle, tick, 0, 0, 0, false, false);
}

void ki_attract_home_overlay_rgba(KiSelection *s, uint16_t *p, unsigned cycle, unsigned tick) {
    arcade_overlay(s, p, cycle, tick, 0, 0, 0, false, true);
}

void ki_attract_sound_events(unsigned cycle, unsigned tick, unsigned now, KiSoundSink sink,
                             void *ctx) {
    unsigned scene = ki_attract_scene_at(cycle, &tick);
    scene_events(NULL, scene, tick, now, sink, ctx);
}
#endif
