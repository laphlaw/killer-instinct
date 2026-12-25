#pragma once

#include <stdbool.h>
#include <string.h>
#include "attract.h"
#include "ending.h"

enum {
    EXTRA_STORY,
    EXTRA_VERSUS,
    EXTRA_VICTORY,
    EXTRA_ENDING,
    EXTRA_OPENING,
    EXTRA_BOSS_1,
    EXTRA_BOSS_2,
    EXTRA_CREDITS,
    EXTRA_CLIPS
};

enum { FMV_EXTRAS, FMV_CATEGORIES, FMV_FIGHTER, FMV_ARCADE, FMV_SOUND_TEST };

enum { FMV_UP, FMV_DOWN, FMV_LEFT, FMV_RIGHT, FMV_SELECT, FMV_BACK };

enum { KI_FMV_HOLD_LEFT = 1, KI_FMV_HOLD_RIGHT = 2, KI_FMV_HOLD_HORIZONTAL = 3 };

typedef struct {
    unsigned next_tick;
    unsigned held_direction;
    double repeat_ticks;
    bool paused, loop;
} KiFmvTransport;

static inline void ki_fmv_arm_repeat(KiFmvTransport *transport, unsigned direction) {
    transport->held_direction = direction;
    transport->repeat_ticks = 18;
}

static inline unsigned ki_fmv_repeat(KiFmvTransport *transport, unsigned held, double ticks) {
    if (!transport->paused || (held & KI_FMV_HOLD_HORIZONTAL) != transport->held_direction) {
        transport->held_direction = 0;
        return 0;
    }
    if (!transport->held_direction) {
        return 0;
    }
    transport->repeat_ticks -= ticks;
    if (transport->repeat_ticks > 0) {
        return 0;
    }
    transport->repeat_ticks = 5;
    return transport->held_direction;
}

typedef struct {
    uint8_t page, row, character;
    bool sound_playing, eyedol_victory;
} KiFmvMenu;

/* Original arcade DCS music commands. Arena entries use the opening segment
 * of each distinct fight theme. */
static const struct {
    const char *title;
    unsigned command;
} ki_sound_test_tracks[] = {
    {"Character select", 9},
    {"Continue", 14},
    {"Boxing Gym", 10},
    {"Mountain Temple", 1},
    {"Industrial Warehouse", 70},
    {"Tiger Shrine", 30},
    {"Altar", 18},
    {"Lava Bridge", 24},
    {"Castle Interior", 39},
    {"Chicago Alley", 15},
    {"Desert Rooftop", 20},
    {"Canyon", 36},
    {"Sky Platform", 44},
    {"Castle Rooftop", 66},
    {"Credits", 77},
};

static inline unsigned ki_fmv_menu_rows(const KiFmvMenu *menu) {
    return menu->page < FMV_FIGHTER ? 2 : menu->page < FMV_SOUND_TEST ? 4 : 0;
}

static const unsigned ki_fmv_story_scene[] = {6, 7, 15, 9, 11, 14, 8, 10, 12, 13};
static const char *const ki_fmv_labels[] = {"Story",          "Versus",          "Victory",
                                            "Ending",         "Attract opening", "Eyedol outro 1",
                                            "Eyedol outro 2", "Credits"};

static inline unsigned ki_fmv_menu_clip(const KiFmvMenu *menu) {
    return menu->row + (menu->page == FMV_ARCADE ? EXTRA_OPENING : 0);
}

static inline bool ki_fmv_has_clip(unsigned clip, const KiFmvMenu *menu, bool eyedol_ending) {
    return clip >= EXTRA_OPENING || clip == EXTRA_VERSUS || menu->character < 10 ||
           (clip == EXTRA_VICTORY && menu->eyedol_victory) ||
           (clip == EXTRA_ENDING && eyedol_ending);
}

static inline bool ki_fmv_fighter_unlocked(const KiFmvMenu *menu, unsigned arcade_clears) {
    return menu->page != FMV_FIGHTER || (arcade_clears & (1u << menu->character));
}

/* Back from Extras and Play from a clip list are handled by the host. */
static inline void ki_fmv_menu_move(KiFmvMenu *menu, unsigned command) {
    if (menu->page == FMV_SOUND_TEST) {
        const unsigned count = sizeof ki_sound_test_tracks / sizeof *ki_sound_test_tracks;
        if (command == FMV_LEFT || command == FMV_UP) {
            menu->row = (menu->row + count - 1) % count;
        } else if (command == FMV_RIGHT || command == FMV_DOWN) {
            menu->row = (menu->row + 1) % count;
        } else if (command == FMV_BACK) {
            menu->page = FMV_EXTRAS;
            menu->row = 1;
        }
        return;
    }
    const unsigned count = ki_fmv_menu_rows(menu);
    switch (command) {
    case FMV_UP:
        menu->row = (menu->row + count - 1) % count;
        break;
    case FMV_DOWN:
        menu->row = (menu->row + 1) % count;
        break;
    case FMV_LEFT:
    case FMV_RIGHT:
        if (menu->page == FMV_FIGHTER) {
            menu->character = (menu->character + (command == FMV_LEFT ? 10 : 1)) % 11;
        }
        break;
    case FMV_SELECT:
        if (menu->page < FMV_FIGHTER) {
            menu->page = menu->page == FMV_EXTRAS
                             ? (menu->row == 0 ? FMV_CATEGORIES : FMV_SOUND_TEST)
                             : FMV_FIGHTER + menu->row;
            menu->row = 0;
        }
        break;
    case FMV_BACK:
        if (menu->page >= FMV_FIGHTER) {
            menu->row = menu->page - FMV_FIGHTER;
            menu->page = FMV_CATEGORIES;
        } else if (menu->page == FMV_CATEGORIES) {
            menu->page = FMV_EXTRAS;
            menu->row = 0;
        }
        break;
    }
}

static inline unsigned ki_fmv_story_tick(unsigned character, unsigned tick) {
    for (unsigned i = 0;; ++i) {
        unsigned scene = ki_attract_arcade_scene(1, i);
        if (scene == ki_fmv_story_scene[character]) {
            return tick;
        }
        tick += ki_attract_arcade_scene_ticks(1, scene);
    }
}

static inline unsigned ki_fmv_duration(unsigned clip, unsigned character) {
    switch (clip) {
    case EXTRA_STORY:
        return ki_attract_scene_ticks(ki_fmv_story_scene[character]);
    case EXTRA_VERSUS:
        return ki_movie_versus_frames(character) * 2;
    case EXTRA_VICTORY:
        return ki_movie_victory_frames(character) * KI_MOVIE_VICTORY_FRAME_TICKS;
    case EXTRA_ENDING:
        return ki_ending_ticks(character);
    case EXTRA_BOSS_1:
    case EXTRA_BOSS_2:
        return ki_boss_ticks(clip == EXTRA_BOSS_2);
    case EXTRA_CREDITS:
        return KI_CREDITS_TICKS;
    case EXTRA_OPENING: {
        unsigned ticks = 0;
        for (unsigned i = 0;; ++i) {
            unsigned scene = ki_attract_arcade_scene(0, i);
            ticks += ki_attract_arcade_scene_ticks(0, scene);
            if (scene == 5) {
                return ticks;
            }
        }
    }
    }
    return 0;
}

static inline const KiEndingSceneInfo *ki_fmv_ending(unsigned clip, unsigned character,
                                                     unsigned tick, unsigned *local) {
    if (clip == EXTRA_ENDING) {
        return ki_ending_at(character, tick, local);
    }
    if (clip == EXTRA_BOSS_1 || clip == EXTRA_BOSS_2) {
        return ki_boss_at(clip == EXTRA_BOSS_2, tick, local);
    }
    return NULL;
}

/* An authored picture can span several simulation ticks. Include scene changes
 * and the animated text/scroll steps that continue after a decoded movie holds. */
typedef struct {
    unsigned scene, frame;
} KiFmvPicture;

static inline KiFmvPicture ki_fmv_picture(unsigned clip, unsigned character, unsigned tick) {
    switch (clip) {
    case EXTRA_STORY:
        return (KiFmvPicture){ki_fmv_story_scene[character],
                              ki_attract_story_step(ki_fmv_story_scene[character], tick)};
    case EXTRA_OPENING: {
        unsigned scene = ki_attract_arcade_scene_at(0, &tick);
        return (KiFmvPicture){
            scene, scene == KI_ATTRACT_ARCADE_BLANK ? 0 : ki_attract_scene_frame(scene, tick)};
    }
    case EXTRA_ENDING:
    case EXTRA_BOSS_1:
    case EXTRA_BOSS_2: {
        unsigned local = 0;
        const KiEndingSceneInfo *scene = ki_fmv_ending(clip, character, tick, &local);
        return (KiFmvPicture){scene->id, ki_ending_picture_step(scene, local)};
    }
    case EXTRA_VICTORY:
        return (KiFmvPicture){0, tick / KI_MOVIE_VICTORY_FRAME_TICKS};
    default:
        return (KiFmvPicture){0, tick / 2};
    }
}

static inline unsigned ki_fmv_tick(const KiFmvTransport *transport) {
    return transport->next_tick ? transport->next_tick - 1 : 0;
}

typedef KiFmvPicture (*KiFmvPictureAt)(void *, unsigned);

static inline void ki_fmv_step(KiFmvTransport *transport, unsigned duration, bool forward,
                               KiFmvPictureAt picture_at, void *context) {
    unsigned tick = ki_fmv_tick(transport);
    const KiFmvPicture current = picture_at(context, tick);
    while (forward ? tick + 1 < duration : tick > 0) {
        tick = forward ? tick + 1 : tick - 1;
        const KiFmvPicture other = picture_at(context, tick);
        if (current.scene != other.scene || current.frame != other.frame) {
            if (!forward) {
                while (tick) {
                    const KiFmvPicture previous = picture_at(context, tick - 1);
                    if (previous.scene != other.scene || previous.frame != other.frame) {
                        break;
                    }
                    --tick;
                }
            }
            transport->next_tick = tick + 1;
            break;
        }
    }
    transport->paused = true;
}

static inline void ki_fmv_draw_arrows(uint16_t *pixels, unsigned y, uint16_t color) {
    for (unsigned row = 0; row < 11; ++row) {
        const unsigned inset = row < 5 ? 5 - row : row - 5;
        uint16_t *line = pixels + (y + row) * 320;
        line[58 + inset] = line[59 + inset] = color;
        line[260 - inset] = line[261 - inset] = color;
    }
}

typedef enum {
    FMV_HINT_SELECT,
    FMV_HINT_PLAY,
    FMV_HINT_STOP,
    FMV_HINT_NO_CLIP,
    FMV_HINT_NEEDS_PACK,
    FMV_HINT_LOCKED,
} KiFmvMenuHint;

typedef void (*KiFmvMenuText)(KiSelection *, uint16_t *, const char *, int y, unsigned font,
                              bool selected, bool rgba);

static inline KiFmvMenuHint ki_fmv_draw_sound_test(const KiFmvMenu *menu, KiSelection *selection,
                                                   uint16_t *pixels, bool rgba,
                                                   KiFmvMenuText text) {
    text(selection, pixels, "Sound test", 32, 1, false, rgba);
    text(selection, pixels, ki_sound_test_tracks[menu->row].title, 110, 2, false, rgba);
    ki_fmv_draw_arrows(pixels, 110, rgba ? 0xffff : 0x7fff);
    return menu->sound_playing ? FMV_HINT_STOP : FMV_HINT_PLAY;
}

static inline KiFmvMenuHint ki_fmv_draw_menu_body(const KiFmvMenu *menu, unsigned available,
                                                  bool eyedol_ending, unsigned arcade_clears,
                                                  KiSelection *selection, uint16_t *pixels,
                                                  bool rgba, KiFmvMenuText text) {
    static const char *const titles[] = {"Extras", "FMV viewer", "Fighter movies", "Arcade movies"};
    static const char *const groups[] = {"Fighter movies", "Arcade movies"};
    static const char *const names[] = {"TJ Combo", "Fulgore",       "Sabrewulf", "Jago",
                                        "Orchid",   "Chief Thunder", "Glacius",   "Cinder",
                                        "Riptor",   "Spinal",        "Eyedol"};
    const unsigned count = ki_fmv_menu_rows(menu);
    if (!rgba) {
        ki_selection_art_background(&selection->art, pixels);
    }
    if (menu->page == FMV_SOUND_TEST) {
        return ki_fmv_draw_sound_test(menu, selection, pixels, rgba, text);
    }
    text(selection, pixels, titles[menu->page], 32, 1, false, rgba);
    if (menu->page == FMV_FIGHTER) {
        text(selection, pixels, names[menu->character], 68, 1, false, rgba);
        ki_fmv_draw_arrows(pixels, 68, rgba ? 0xffff : 0x7fff);
    }
    if (!ki_fmv_fighter_unlocked(menu, arcade_clears)) {
        text(selection, pixels, "Locked", 110, 2, false, rgba);
        text(selection, pixels, "Beat Arcade with this fighter", 141, 2, false, rgba);
        return FMV_HINT_LOCKED;
    }
    for (unsigned i = 0; i < count; ++i) {
        unsigned y = 102 + i * 19;
        const char *label = menu->page == FMV_EXTRAS ? (i ? "Sound test" : "FMV viewer")
                            : menu->page == FMV_CATEGORIES
                                ? groups[i]
                                : ki_fmv_labels[i + (menu->page == FMV_ARCADE ? EXTRA_OPENING : 0)];
        text(selection, pixels, label, y, 2, i == menu->row, rgba);
    }
    if (menu->page >= FMV_FIGHTER) {
        unsigned clip = ki_fmv_menu_clip(menu);
        return !ki_fmv_has_clip(clip, menu, eyedol_ending) ? FMV_HINT_NO_CLIP
               : !(available & (1u << clip))               ? FMV_HINT_NEEDS_PACK
                                                           : FMV_HINT_PLAY;
    }
    return FMV_HINT_SELECT;
}

static inline void ki_fmv_arcade_menu_text(KiSelection *selection, uint16_t *pixels,
                                           const char *text, int y, unsigned font, bool selected,
                                           bool rgba) {
    /* The arcade font used by this renderer only contains uppercase glyphs. */
    char uppercase[40];
    unsigned i = 0;
    for (; i + 1 < sizeof uppercase && text[i]; ++i) {
        const char c = text[i];
        uppercase[i] = c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
    }
    uppercase[i] = '\0';
    if (selected) {
        ki_selection_menu_highlight(pixels, y, 65, 255, rgba);
    }
    ki_selection_text(selection, pixels, uppercase, 160, y, font, 0);
}

static inline void ki_fmv_draw_menu(const KiFmvMenu *menu, unsigned available, bool eyedol_ending,
                                    unsigned arcade_clears, KiSelection *selection,
                                    uint16_t *pixels) {
    static const char *const labels[] = {
        [FMV_HINT_SELECT] = "SELECT   BACK",
        [FMV_HINT_PLAY] = "PLAY   BACK",
        [FMV_HINT_STOP] = "STOP   BACK",
        [FMV_HINT_NO_CLIP] = "NO CLIP   BACK",
        [FMV_HINT_NEEDS_PACK] = "NEEDS FMV PACK   BACK",
    };
    KiFmvMenuHint hint = ki_fmv_draw_menu_body(menu, available, eyedol_ending, arcade_clears,
                                               selection, pixels, false, ki_fmv_arcade_menu_text);
    if (hint != FMV_HINT_LOCKED) {
        ki_selection_text(selection, pixels, labels[hint], 160, 201, 2, 0);
    }
}
