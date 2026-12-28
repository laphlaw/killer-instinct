#include "player_menu.h"
#include "platform/n64/src/frontend/menu_draw.h"
#include "platform/n64/src/arenas/arena_renderer.h"
#include "platform/n64/src/arenas/playable_stages.h"
#include "platform/n64/src/audio/audio.h"
#include "platform/n64/src/audio/ultra64_voice.h"
#include "platform/n64/src/io/records_store.h"
#include "platform/n64/src/render/effects/blood_visual_policy.h"
#include "platform/n64/src/render/hud/hud_batch.h"
#include "core/ai/cpu_ai_difficulty.h"
#include "core/simulation/simulation.h"
#include "core/stages.h"
#include "runtime/bug_fixes.h"
#include "runtime/combo_challenges.h"
#include <string.h>
#include <stdio.h>

enum {
    BINDINGS = 8,
    ACTIONS = 7,
    VISIBLE_MOVES = 3,
    VISIBLE_STAGES = 5,
    CONTROLLER_OFFSET = KI_N64_SETTINGS_END - 32,
    BREAKER_OFFSET = CONTROLLER_OFFSET - 8,
    OVERSCAN_OFFSET = BREAKER_OFFSET - 8,
    AUDIO_OFFSET = OVERSCAN_OFFSET - 8,
    CPU_OPTIONS_OFFSET = AUDIO_OFFSET - 8,
    FIGHT_SETTINGS_OFFSET = CPU_OPTIONS_OFFSET - 16,
    COMBO_PROGRESS_OFFSET = KI_N64_SETTINGS_START + 56,
    BUG_FIXES_OFFSET = COMBO_PROGRESS_OFFSET - 8,
    SHORTCUT_OFFSET = CONTROLLER_OFFSET + 16,
    SHORTCUTS = KI_PLAYER_RESTORE_POSITION - KI_PLAYER_FIRST_BAR + 1
};

enum {
    OPTIONS_CONTROLS,
    OPTIONS_RESET_SCORES,
    OPTIONS_GAMEPLAY,
    OPTIONS_LADDER_ALTERNATE_STAGES,
    OPTIONS_CPU_DIFFICULTY,
    OPTIONS_CPU_BREAKERS,
    OPTIONS_BREAKER_DIFFICULTY,
    OPTIONS_TV_OVERSCAN,
    OPTIONS_CRT_HUD_OFFSET,
    OPTIONS_BUG_FIXES,
    OPTIONS_AUDIO,
    OPTIONS_ANNOUNCER,
    OPTIONS_SELECT_MUSIC,
    OPTIONS_CREDITS_MUSIC,
    OPTIONS_BLOOD_LEVEL,
    OPTIONS_ROWS
};

enum {
    PAUSE_RESUME,
    PAUSE_TRAINING,
    PAUSE_CHARACTERS,
    PAUSE_MOVES,
    PAUSE_RESTART,
    PAUSE_STAGE,
    PAUSE_OPTIONS,
    PAUSE_COMBOS,
    PAUSE_QUIT
};

enum { FIGHT_PAUSE_OPTIONS_ROW = 2, COMBO_BACK_ROW = KI_COMBO_FIGHTER_COUNT };

static const unsigned fight_pause_actions[] = {
    PAUSE_RESUME, PAUSE_MOVES, [FIGHT_PAUSE_OPTIONS_ROW] = PAUSE_OPTIONS, PAUSE_QUIT};

enum {
    TRAINING_HEALTH,
    TRAINING_DUMMY,
    TRAINING_SAVE,
    TRAINING_RESTORE,
    TRAINING_SHORTCUTS,
    TRAINING_CLOCK,
    TRAINING_AUTO_REFRESH,
    TRAINING_BREAKER_POWER,
    TRAINING_ROWS
};

_Static_assert(FIGHT_SETTINGS_OFFSET % 8 == 0 &&
                   FIGHT_SETTINGS_OFFSET >= KI_N64_SETTINGS_START + 8 &&
                   SHORTCUT_OFFSET + 8 <= KI_N64_SETTINGS_END - 8 && SHORTCUTS == 6,
               "Player settings overlap records, the diagnostic marker or CRT settings");

static const char *const button_names[BINDINGS] = {"A",      "B",       "C left", "C up",
                                                   "C down", "C right", "L",      "R"};
/* Configure controller lists the attacks, then the buttons left unused. */
static const char *const action_names[ACTIONS] = {"Light punch", "Medium punch", "Hard punch",
                                                  "Light kick",  "Medium kick",  "Hard kick",
                                                  "Not used"};

enum { CONTROL_ROWS = ACTIONS + 1 };

#define DEFAULT_BINDINGS {3, 0, 1, 2, 4, 5, 2, 5}
static const uint8_t defaults[BINDINGS] = DEFAULT_BINDINGS;
static uint8_t bindings[BINDINGS] = DEFAULT_BINDINGS;
static bool bindings_dirty;
static bool easy_combo_breakers, breaker_difficulty_dirty;
static uint8_t bug_fixes = KI_BUG_FIX_MASK;
static bool bug_fixes_dirty;
static uint8_t cpu_difficulty = KI_ARCADE_DIFFICULTY_MEDIUM;
static uint8_t cpu_breaker_frequency;
static bool ladder_alternate_stages, cpu_options_dirty;

enum { LADDER_ALTERNATE_STAGES_BIT = 1u << 5 };

enum { OVERSCAN_MAX_PERCENT = 10 };

/* Disable TV overscan for now because resampling blurs the picture. */
static const bool tv_overscan_enabled = false;
static unsigned overscan_percent;
static bool overscan_dirty;
static unsigned audio_available, audio_choices;
static bool audio_dirty;
static const unsigned audio_flags[OPTIONS_ROWS] = {
    [OPTIONS_ANNOUNCER] = KI_AUDIO_ANNOUNCER,
    [OPTIONS_SELECT_MUSIC] = KI_AUDIO_SELECT_MUSIC,
    [OPTIONS_CREDITS_MUSIC] = KI_AUDIO_CREDITS_MUSIC,
};

static void apply_audio_choices(void) {
    // Retain preferences for missing clips when switching between ROM builds.
    ki_n64_audio_set_overrides(audio_choices & audio_available);
    debugf("AUDIO_OPTIONS available=%u selected=%u\n", audio_available, audio_choices);
}

static const char *const cpu_difficulty_labels[KI_ARCADE_DIFFICULTY_COUNT] = {
    "Extra easy", "Easy", "Medium", "Hard", "Extra hard"};
static const char *const cpu_breaker_labels[KI_CPU_BREAKERS_COUNT] = {
    [KI_CPU_BREAKERS_ARCADE] = "Arcade",
    [KI_CPU_BREAKERS_REDUCED] = "Reduced",
    [KI_CPU_BREAKERS_OFF] = "Off"};

unsigned ki_n64_tv_overscan(void) {
    return tv_overscan_enabled ? overscan_percent : 0;
}

bool ki_n64_easy_combo_breakers(void) {
    return easy_combo_breakers;
}

uint8_t ki_n64_bug_fixes(void) {
    return bug_fixes;
}

bool ki_n64_ladder_alternate_stages(void) {
    return ladder_alternate_stages;
}

uint8_t ki_n64_cpu_difficulty(void) {
    return cpu_difficulty;
}

uint8_t ki_n64_cpu_breaker_frequency(void) {
    return cpu_breaker_frequency;
}

/* Menu action order: first bar, second bar, Ultra, Danger, save, restore. */
#define DEFAULT_SHORTCUTS {3, 4, 1, 0, 2, 5}
static const uint8_t shortcut_defaults[SHORTCUTS] = DEFAULT_SHORTCUTS;
static uint8_t shortcuts[SHORTCUTS] = DEFAULT_SHORTCUTS;
static bool shortcuts_dirty;

static const char *shortcut_name(unsigned shortcut) {
    return shortcut < KI_P2_HEALTH_STATES    ? ki_practice_health_name(shortcut)
           : shortcut == KI_P2_HEALTH_STATES ? "Save position"
                                             : "Restore position";
}

static const char *const dummy_names[KI_DUMMY_BEHAVIORS] = {"Stand", "Crouch", "Jump", "Block",
                                                            "Auto block"};

static unsigned button_mask(joypad_buttons_t b) {
    return b.a | b.b << 1 | b.c_left << 2 | b.c_up << 3 | b.c_down << 4 | b.c_right << 5 |
           b.l << 6 | b.r << 7;
}

KiN64PlayerIntent ki_n64_practice_shortcut(joypad_buttons_t pressed) {
    const unsigned mask = button_mask(pressed);
    for (unsigned i = 0; i < SHORTCUTS; ++i) {
        if (mask & (1u << shortcuts[i])) {
            return KI_PLAYER_FIRST_BAR + i;
        }
    }
    return KI_PLAYER_STAY;
}

uint8_t ki_n64_player_attacks(joypad_buttons_t b) {
    const unsigned held = button_mask(b);
    unsigned attacks = 0;
    for (unsigned i = 0; i < BINDINGS; ++i) {
        if (held & (1u << i)) {
            attacks |= 1u << bindings[i];
        }
    }
    return attacks & 63;
}

static uint32_t setting_checksum(const uint8_t *bytes, unsigned count) {
    uint32_t checksum = 2166136261u;
    for (unsigned i = 0; i < count; ++i) {
        checksum = (checksum ^ bytes[i]) * 16777619u;
    }
    return checksum;
}

/* KCC2 stores 24 completion bits in the same EEPROM block as KCC1. */
_Static_assert(BUG_FIXES_OFFSET >= KI_N64_SETTINGS_START + 8 &&
                   COMBO_PROGRESS_OFFSET + 8 <= FIGHT_SETTINGS_OFFSET,
               "Combo progress overlaps player settings");

static uint32_t combo_completed;
static bool combo_progress_loaded, combo_progress_dirty;

static uint16_t combo_progress_check(uint16_t completed) {
    return (uint16_t)(completed * 251u ^ 0xa159u);
}

static void combo_progress_load(void) {
    if (combo_progress_loaded || ki_n64_eeprom_ready() != 1) {
        return;
    }
    uint8_t bytes[8];
    if (!ki_n64_eeprom_read(bytes, COMBO_PROGRESS_OFFSET, sizeof bytes)) {
        return;
    }
    const uint16_t completed = (uint16_t)(bytes[4] << 8 | bytes[5]);
    if (!memcmp(bytes, "KCC2", 4) && bytes[7] == (uint8_t)setting_checksum(bytes, 7)) {
        combo_completed |= (uint32_t)bytes[4] << 16 | (uint32_t)bytes[5] << 8 | bytes[6];
    } else if (!memcmp(bytes, "KCC1", 4) &&
               (bytes[6] << 8 | bytes[7]) == combo_progress_check(completed)) {
        combo_completed |= completed;
    }
    combo_progress_loaded = true;
}

static unsigned combo_progress_flag(unsigned index, unsigned fighter) {
    _Static_assert(KI_CHARACTER_COUNT + KI_COMBO_CHALLENGE_COUNT - KI_COMBO_LEGACY_ULTRA_COUNT <=
                       24,
                   "Combo progress must fit the save format");
    /* Keep the original Ultra flags at their legacy fighter bit positions. */
    return 1u << (index < KI_COMBO_LEGACY_ULTRA_COUNT
                      ? fighter
                      : KI_CHARACTER_COUNT + index - KI_COMBO_LEGACY_ULTRA_COUNT);
}

void ki_n64_combo_record(unsigned fighter, KiComboKind kind, unsigned hits) {
    for (unsigned i = 0; i < KI_COMBO_CHALLENGE_COUNT; ++i) {
        const KiComboChallenge *challenge = &ki_combo_challenges[i];
        if (fighter == challenge->fighters[challenge->seat] && kind == challenge->kind &&
            hits >= challenge->hits) {
            const unsigned flag = combo_progress_flag(i, fighter);
            if (!(combo_completed & flag)) {
                combo_completed |= flag;
                combo_progress_dirty = true;
            }
        }
    }
}

/* KIF1: four-byte tag, eight bytes of settings and a four-byte checksum. */
_Static_assert(sizeof(KiN64FightSettings) == 8, "Fight settings must fit the EEPROM record");

bool ki_n64_fight_settings_read(KiN64FightSettings *settings) {
    if (ki_n64_eeprom_ready() != 1) {
        return false;
    }
    uint8_t bytes[16];
    uint32_t stored;
    ki_n64_eeprom_read(bytes, FIGHT_SETTINGS_OFFSET, sizeof bytes);
    memcpy(&stored, bytes + 12, sizeof stored);
    if (memcmp(bytes, "KIF1", 4) || stored != setting_checksum(bytes, 12)) {
        return false;
    }
    memcpy(settings, bytes + 4, sizeof *settings);
    return true;
}

bool ki_n64_fight_settings_write(const KiN64FightSettings *settings) {
    if (!ki_n64_settings_ready()) {
        return false;
    }
    uint8_t bytes[16] = {'K', 'I', 'F', '1'};
    memcpy(bytes + 4, settings, sizeof *settings);
    const uint32_t checksum = setting_checksum(bytes, 12);
    memcpy(bytes + 12, &checksum, sizeof checksum);
    return ki_n64_eeprom_write(bytes, FIGHT_SETTINGS_OFFSET, sizeof bytes);
}

void ki_n64_player_settings_load(void) {
    audio_available = ki_n64_audio_available_overrides();
    if (ki_n64_eeprom_ready() != 1) {
        return;
    }
    uint8_t bytes[16];
    uint32_t stored;
    ki_n64_eeprom_read(bytes, BREAKER_OFFSET, 8);
    memcpy(&stored, bytes + 4, sizeof stored);
    if (!memcmp(bytes, "KB1", 3) && bytes[3] <= 1 && stored == setting_checksum(bytes, 4)) {
        easy_combo_breakers = bytes[3] != 0;
    }

    ki_n64_eeprom_read(bytes, BUG_FIXES_OFFSET, 8);
    memcpy(&stored, bytes + 4, sizeof stored);
    if (!memcmp(bytes, "KBX", 3) && stored == setting_checksum(bytes, 4)) {
        bug_fixes = bytes[3] & KI_BUG_FIX_MASK;
    }

    ki_n64_eeprom_read(bytes, OVERSCAN_OFFSET, 8);
    memcpy(&stored, bytes + 4, sizeof stored);
    /* KO1 saved a step of 5 percent; KO2 saves the percent itself. */
    if (!memcmp(bytes, "KO1", 3) && bytes[3] <= 2 && stored == setting_checksum(bytes, 4)) {
        overscan_percent = bytes[3] * 5;
    } else if (!memcmp(bytes, "KO2", 3) && bytes[3] <= OVERSCAN_MAX_PERCENT &&
               stored == setting_checksum(bytes, 4)) {
        overscan_percent = bytes[3];
    }

    if (audio_available) {
        // KU1 stored just the announcer in bit zero. KU2 adds both music choices
        // in the same eight-byte record, leaving all scores and settings in place.
        if (ki_n64_eeprom_read(bytes, AUDIO_OFFSET, 8)) {
            memcpy(&stored, bytes + 4, sizeof stored);
            const bool legacy = !memcmp(bytes, "KU1", 3) && bytes[3] <= 1;
            const bool current = !memcmp(bytes, "KU2", 3) && bytes[3] <= 7;
            if ((legacy || current) && stored == setting_checksum(bytes, 4)) {
                audio_choices = bytes[3];
            }
        }
        apply_audio_choices();
    }

    ki_n64_eeprom_read(bytes, CPU_OPTIONS_OFFSET, 8);
    memcpy(&stored, bytes + 4, sizeof stored);
    const bool ladder_record = !memcmp(bytes, "KC2", 3);
    const unsigned difficulty = bytes[3] & 7u;
    const unsigned frequency = (bytes[3] >> 3) & 3u;
    const unsigned max_flags =
        ladder_record ? (LADDER_ALTERNATE_STAGES_BIT << 1) - 1u : LADDER_ALTERNATE_STAGES_BIT - 1u;
    if ((ladder_record || !memcmp(bytes, "KC1", 3)) && bytes[3] <= max_flags &&
        stored == setting_checksum(bytes, 4) && difficulty < KI_ARCADE_DIFFICULTY_COUNT &&
        frequency < KI_CPU_BREAKERS_COUNT) {
        cpu_difficulty = difficulty;
        cpu_breaker_frequency = frequency;
        ladder_alternate_stages = (bytes[3] & LADDER_ALTERNATE_STAGES_BIT) != 0;
    }

    ki_n64_eeprom_read(bytes, CONTROLLER_OFFSET, sizeof bytes);
    memcpy(&stored, bytes + 12, sizeof stored);
    if (!memcmp(bytes, "KIP1", 4) && stored == setting_checksum(bytes, 12)) {
        bool valid = true;
        for (unsigned i = 0; i < BINDINGS; ++i) {
            valid &= bytes[4 + i] < ACTIONS;
        }
        if (valid) {
            memcpy(bindings, bytes + 4, BINDINGS);
        }
    }
    ki_n64_eeprom_read(bytes, SHORTCUT_OFFSET, 8);
    const unsigned check = (unsigned)bytes[6] << 8 | bytes[7];
    if (memcmp(bytes, "KS1", 3) || check != (uint16_t)setting_checksum(bytes, 6)) {
        return;
    }
    uint8_t saved[SHORTCUTS];
    unsigned used = 0;
    for (unsigned i = 0; i < SHORTCUTS; ++i) {
        saved[i] = (bytes[3 + i / 2] >> (4 * (i % 2))) & 15;
        if (saved[i] == BINDINGS) {
            continue;
        }
        if (saved[i] > BINDINGS || (used & (1u << saved[i]))) {
            return;
        }
        used |= 1u << saved[i];
    }
    memcpy(shortcuts, saved, sizeof shortcuts);
}

void ki_n64_player_settings_poll(void) {
    if (combo_progress_dirty && ki_n64_settings_ready()) {
        combo_progress_load();
        if (!combo_progress_loaded) {
            return;
        }
        uint8_t bytes[8] = {
            'K', 'C', 'C', '2', combo_completed >> 16, combo_completed >> 8, combo_completed, 0};
        bytes[7] = (uint8_t)setting_checksum(bytes, 7);
        combo_progress_dirty = !ki_n64_eeprom_write(bytes, COMBO_PROGRESS_OFFSET, sizeof bytes);
    }
    if ((!bindings_dirty && !shortcuts_dirty && !breaker_difficulty_dirty && !overscan_dirty &&
         !audio_dirty && !cpu_options_dirty && !bug_fixes_dirty) ||
        !ki_n64_settings_ready()) {
        return;
    }
    if (cpu_options_dirty) {
        uint8_t bytes[8] = {'K', 'C', '2',
                            cpu_difficulty | (cpu_breaker_frequency << 3) |
                                (ladder_alternate_stages ? LADDER_ALTERNATE_STAGES_BIT : 0u)};
        const uint32_t checksum = setting_checksum(bytes, 4);
        memcpy(bytes + 4, &checksum, sizeof checksum);
        cpu_options_dirty = !ki_n64_eeprom_write(bytes, CPU_OPTIONS_OFFSET, sizeof bytes);
        return;
    }
    if (bug_fixes_dirty) {
        uint8_t bytes[8] = {'K', 'B', 'X', bug_fixes};
        const uint32_t checksum = setting_checksum(bytes, 4);
        memcpy(bytes + 4, &checksum, sizeof checksum);
        bug_fixes_dirty = !ki_n64_eeprom_write(bytes, BUG_FIXES_OFFSET, sizeof bytes);
        return;
    }
    if (breaker_difficulty_dirty) {
        uint8_t bytes[8] = {'K', 'B', '1', easy_combo_breakers};
        const uint32_t checksum = setting_checksum(bytes, 4);
        memcpy(bytes + 4, &checksum, sizeof checksum);
        breaker_difficulty_dirty = !ki_n64_eeprom_write(bytes, BREAKER_OFFSET, sizeof bytes);
        return;
    }
    if (overscan_dirty) {
        uint8_t bytes[8] = {'K', 'O', '2', overscan_percent};
        const uint32_t checksum = setting_checksum(bytes, 4);
        memcpy(bytes + 4, &checksum, sizeof checksum);
        overscan_dirty = !ki_n64_eeprom_write(bytes, OVERSCAN_OFFSET, sizeof bytes);
        return;
    }
    if (audio_dirty) {
        uint8_t bytes[8] = {'K', 'U', audio_choices <= 1 ? '1' : '2', audio_choices};
        const uint32_t checksum = setting_checksum(bytes, 4);
        memcpy(bytes + 4, &checksum, sizeof checksum);
        audio_dirty = !ki_n64_eeprom_write(bytes, AUDIO_OFFSET, sizeof bytes);
        return;
    }
    if (bindings_dirty) {
        uint8_t bytes[16] = {'K', 'I', 'P', '1'};
        memcpy(bytes + 4, bindings, BINDINGS);
        const uint32_t checksum = setting_checksum(bytes, 12);
        memcpy(bytes + 12, &checksum, sizeof checksum);
        bindings_dirty = !ki_n64_eeprom_write(bytes, CONTROLLER_OFFSET, sizeof bytes);
    }
    if (shortcuts_dirty) {
        uint8_t bytes[8] = {'K', 'S', '1'};
        for (unsigned i = 0; i < SHORTCUTS; ++i) {
            bytes[3 + i / 2] |= shortcuts[i] << (4 * (i % 2));
        }
        const uint16_t checksum = setting_checksum(bytes, 6);
        bytes[6] = checksum >> 8;
        bytes[7] = checksum;
        shortcuts_dirty = !ki_n64_eeprom_write(bytes, SHORTCUT_OFFSET, sizeof bytes);
    }
}

static void show_page(KiN64PlayerMenu *menu, KiN64PlayerPage page) {
    menu->page = page;
    menu->binding = false;
    menu->row = page == KI_PLAYER_PRACTICE_STAGE ? VISIBLE_STAGES / 2 : 0;
    menu->notice = NULL;
}

void ki_n64_player_menu_open(KiN64PlayerMenu *menu, KiN64PlayerPage page, bool home) {
    show_page(menu, page);
    menu->home = home;
    menu->move_page = menu->move_scroll = 0;
}

static unsigned wrap(unsigned value, int direction, unsigned count) {
    return (value + count + direction) % count;
}

static unsigned crt_hud_rows;
static unsigned crt_hud_saved_rows;
static bool crt_hud_persistent;
static bool crt_hud_saving;

void ki_n64_crt_hud_load(void) {
    crt_hud_persistent = ki_n64_hud_offset_load(&crt_hud_rows);
    crt_hud_saved_rows = crt_hud_rows;
    ki_n64_hud_set_offset(crt_hud_rows);
    debugf("CRT_HUD_LOAD rows=%u persistent=%u\n", crt_hud_rows, crt_hud_persistent);
}

unsigned ki_n64_crt_hud_rows(void) {
    return crt_hud_rows;
}

bool ki_n64_crt_hud_adjust(int direction) {
    const unsigned count = KI_HUD_OFFSET_MAX / KI_HUD_OFFSET_STEP + 1;
    crt_hud_rows = wrap(crt_hud_rows / KI_HUD_OFFSET_STEP, direction, count) * KI_HUD_OFFSET_STEP;
    ki_n64_hud_set_offset(crt_hud_rows);
    debugf("CRT_HUD_OFFSET rows=%u\n", crt_hud_rows);
    return crt_hud_persistent;
}

void ki_n64_crt_hud_poll(bool menu_open) {
    if (crt_hud_saving) {
        int ready = ki_n64_eeprom_ready();
        if (ready == 0) {
            return;
        }
        crt_hud_saving = false;
        if (ready < 0) {
            crt_hud_persistent = false;
        }
        debugf("CRT_HUD_SAVE rows=%u persisted=%u\n", crt_hud_saved_rows,
               !ki_n64_hud_offset_save_failed());
    }
    if (!menu_open && crt_hud_rows != crt_hud_saved_rows && ki_n64_settings_ready() &&
        ki_n64_hud_offset_write(crt_hud_rows)) {
        crt_hud_saved_rows = crt_hud_rows;
        crt_hud_saving = true;
    }
}

static unsigned pause_rows(const KiN64PlayerMenu *m) {
    return m->practice.active ? PAUSE_QUIT + 1
                              : sizeof fight_pause_actions / sizeof *fight_pause_actions;
}

static unsigned pause_action(const KiN64PlayerMenu *m, unsigned row) {
    return m->practice.active ? row : fight_pause_actions[row];
}

static bool pause_opens_submenu(unsigned action) {
    return action == PAUSE_TRAINING || action == PAUSE_MOVES || action == PAUSE_STAGE ||
           action == PAUSE_OPTIONS || action == PAUSE_COMBOS;
}

static unsigned next_random_stage(unsigned stage) {
    do {
        stage = ki_n64_stage_menu_next(stage);
    } while (!ki_n64_arena_spec(stage));
    return stage;
}

static unsigned step_practice_stage(unsigned stage, int direction) {
    do {
        stage = ki_practice_stage_step(stage, direction);
    } while (!ki_n64_arena_spec(stage));
    return stage;
}

unsigned ki_n64_practice_random_stage(uint32_t seed) {
    unsigned count = 1;
    for (unsigned arena = next_random_stage(KI1_STAGE_BOXING_GYM); arena != KI1_STAGE_BOXING_GYM;
         arena = next_random_stage(arena)) {
        ++count;
    }
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    unsigned arena = KI1_STAGE_BOXING_GYM;
    for (unsigned skip = seed % count; skip > 0; --skip) {
        arena = next_random_stage(arena);
    }
    return arena;
}

static KiN64PlayerIntent update_practice_stage(KiN64PlayerMenu *m, joypad_buttons_t pad,
                                               int horizontal, int vertical) {
    if (pad.b) {
        show_page(m, KI_PLAYER_PAUSE);
        m->row = PAUSE_STAGE;
        return KI_PLAYER_STAY;
    }
    const int direction = vertical ? vertical : horizontal;
    if (direction) {
        m->practice_stage = step_practice_stage(m->practice_stage, direction);
        if (direction < 0 && m->row > 0) {
            --m->row;
        } else if (direction > 0 && m->row + 1 < VISIBLE_STAGES) {
            ++m->row;
        }
    }
    if (pad.a) {
        show_page(m, KI_PLAYER_CLOSED);
        return KI_PLAYER_CHANGE_STAGE;
    }
    return KI_PLAYER_STAY;
}

/* Indexed by the renderer's blood mode, which also defines the saved values. */
static const char *const blood_level_labels[] = {"Full", "Half", "Off"};

static unsigned option_rows(const KiN64PlayerMenu *m, unsigned rows[OPTIONS_ROWS]) {
    unsigned count = 0;
    if (m->page == KI_PLAYER_GAMEPLAY) {
        if (m->home) {
            rows[count++] = OPTIONS_LADDER_ALTERNATE_STAGES;
        }
        rows[count++] = OPTIONS_CPU_DIFFICULTY;
        rows[count++] = OPTIONS_CPU_BREAKERS;
        rows[count++] = OPTIONS_BREAKER_DIFFICULTY;
        if (m->home) {
            rows[count++] = OPTIONS_BUG_FIXES;
        }
        rows[count++] = OPTIONS_BLOOD_LEVEL;
    } else if (m->page == KI_PLAYER_AUDIO) {
        for (unsigned i = 0; i < OPTIONS_ROWS; ++i) {
            if (audio_available & audio_flags[i]) {
                rows[count++] = i;
            }
        }
    } else {
        rows[count++] = OPTIONS_CONTROLS;
        if (m->home) {
            rows[count++] = OPTIONS_RESET_SCORES;
        }
        rows[count++] = OPTIONS_GAMEPLAY;
        if (tv_overscan_enabled) {
            rows[count++] = OPTIONS_TV_OVERSCAN;
        }
        rows[count++] = OPTIONS_CRT_HUD_OFFSET;
        if (audio_available) {
            rows[count++] = OPTIONS_AUDIO;
        }
    }
    return count;
}

static void return_to_option(KiN64PlayerMenu *m, KiN64PlayerPage page, unsigned option) {
    show_page(m, page);
    unsigned rows[OPTIONS_ROWS];
    const unsigned count = option_rows(m, rows);
    for (unsigned i = 0; i < count; ++i) {
        if (rows[i] == option) {
            m->row = i;
            break;
        }
    }
}

/* B returns to the page this one opened from. */
static void back_from_page(KiN64PlayerMenu *m) {
    switch (m->page) {
    case KI_PLAYER_P2_HEALTH:
    case KI_PLAYER_SHORTCUTS:
        show_page(m, KI_PLAYER_TRAINING);
        break;
    case KI_PLAYER_COMBO_CHALLENGES:
        show_page(m, KI_PLAYER_PAUSE);
        m->row = PAUSE_COMBOS;
        break;
    case KI_PLAYER_FIGHTER_COMBOS:
        show_page(m, KI_PLAYER_COMBO_CHALLENGES);
        m->row = m->combo_fighter_row;
        break;
    case KI_PLAYER_TRAINING:
        show_page(m, KI_PLAYER_PAUSE);
        m->row = PAUSE_TRAINING;
        break;
    case KI_PLAYER_CONTROLS:
    case KI_PLAYER_RESET_SCORES:
        show_page(m, KI_PLAYER_OPTIONS);
        break;
    case KI_PLAYER_AUDIO:
        return_to_option(m, KI_PLAYER_OPTIONS, OPTIONS_AUDIO);
        break;
    case KI_PLAYER_GAMEPLAY:
        return_to_option(m, KI_PLAYER_OPTIONS, OPTIONS_GAMEPLAY);
        break;
    case KI_PLAYER_BUG_FIXES:
        return_to_option(m, KI_PLAYER_GAMEPLAY, OPTIONS_BUG_FIXES);
        break;
    case KI_PLAYER_MOVES:
        show_page(m, KI_PLAYER_PAUSE);
        m->row = m->practice.active ? PAUSE_MOVES : 1;
        break;
    case KI_PLAYER_OPTIONS:
        show_page(m, m->home ? KI_PLAYER_CLOSED : KI_PLAYER_PAUSE);
        if (!m->home) {
            m->row = m->practice.active ? PAUSE_OPTIONS : FIGHT_PAUSE_OPTIONS_ROW;
        }
        break;
    default:
        show_page(m, KI_PLAYER_CLOSED);
        break;
    }
}

static KiN64PlayerIntent update_pause(KiN64PlayerMenu *m, joypad_buttons_t pad, int vertical) {
    m->row = wrap(m->row, vertical, pause_rows(m));
    if (!pad.a) {
        return KI_PLAYER_STAY;
    }
    switch (pause_action(m, m->row)) {
    case PAUSE_RESUME:
        show_page(m, KI_PLAYER_CLOSED);
        break;
    case PAUSE_MOVES:
        m->move_page = m->move_scroll = 0;
        show_page(m, KI_PLAYER_MOVES);
        break;
    case PAUSE_OPTIONS:
        show_page(m, KI_PLAYER_OPTIONS);
        break;
    case PAUSE_QUIT:
        return KI_PLAYER_HOME;
    case PAUSE_CHARACTERS:
        show_page(m, KI_PLAYER_CLOSED);
        return KI_PLAYER_SELECT_PRACTICE_FIGHTERS;
    case PAUSE_RESTART:
        return KI_PLAYER_RESTART_PRACTICE;
    case PAUSE_STAGE:
        show_page(m, KI_PLAYER_PRACTICE_STAGE);
        break;
    case PAUSE_COMBOS:
        combo_progress_load();
        show_page(m, KI_PLAYER_COMBO_CHALLENGES);
        break;
    case PAUSE_TRAINING:
        show_page(m, KI_PLAYER_TRAINING);
        break;
    }
    return KI_PLAYER_STAY;
}

static KiN64PlayerIntent update_training(KiN64PlayerMenu *m, joypad_buttons_t pad, int horizontal,
                                         int vertical) {
    m->row = wrap(m->row, vertical, TRAINING_ROWS);
    if (m->row == TRAINING_DUMMY && (horizontal || pad.a)) {
        m->practice.dummy =
            wrap(m->practice.dummy, horizontal ? horizontal : 1, KI_DUMMY_BEHAVIORS);
    } else if (m->row == TRAINING_CLOCK && (horizontal || pad.a)) {
        m->practice.match_clock =
            wrap(m->practice.match_clock, horizontal ? horizontal : 1, KI_PRACTICE_CLOCK_MODES);
    } else if (m->row == TRAINING_AUTO_REFRESH && (horizontal || pad.a)) {
        m->practice.auto_refresh = !m->practice.auto_refresh;
    } else if (m->row == TRAINING_BREAKER_POWER && (horizontal || pad.a)) {
        m->practice.breaker_power = !m->practice.breaker_power;
    } else if (pad.a) {
        switch (m->row) {
        case TRAINING_HEALTH:
            show_page(m, KI_PLAYER_P2_HEALTH);
            break;
        case TRAINING_SAVE:
            show_page(m, KI_PLAYER_CLOSED);
            return KI_PLAYER_SAVE_POSITION;
        case TRAINING_RESTORE:
            show_page(m, KI_PLAYER_CLOSED);
            return KI_PLAYER_RESTORE_POSITION;
        case TRAINING_SHORTCUTS:
            show_page(m, KI_PLAYER_SHORTCUTS);
            break;
        }
    }
    return KI_PLAYER_STAY;
}

static KiN64PlayerIntent update_p2_health(KiN64PlayerMenu *m, joypad_buttons_t pad, int horizontal,
                                          int vertical) {
    m->row = wrap(m->row, vertical, KI_P2_HEALTH_STATES);
    if (m->row < KI_P2_LIFE_BARS && horizontal) {
        m->practice_health[m->row] =
            ki_practice_health_step(m->practice_health[m->row], horizontal);
    }
    if (pad.a) {
        const KiN64PlayerIntent intent = KI_PLAYER_FIRST_BAR + m->row;
        show_page(m, KI_PLAYER_CLOSED);
        return intent;
    }
    return KI_PLAYER_STAY;
}

static void update_shortcuts(KiN64PlayerMenu *m, joypad_buttons_t pad, int horizontal,
                             int vertical) {
    m->row = wrap(m->row, vertical, SHORTCUTS + 1);
    if (m->row < SHORTCUTS && (horizontal || pad.a)) {
        const unsigned button = wrap(shortcuts[m->row], horizontal ? horizontal : 1, BINDINGS + 1);
        if (button != BINDINGS) {
            for (unsigned i = 0; i < SHORTCUTS; ++i) {
                if (shortcuts[i] == button) {
                    shortcuts[i] = shortcuts[m->row];
                }
            }
        }
        shortcuts[m->row] = button;
        shortcuts_dirty = true;
    } else if (m->row == SHORTCUTS && pad.a) {
        memcpy(shortcuts, shortcut_defaults, sizeof shortcuts);
        shortcuts_dirty = true;
    }
}

static void update_options(KiN64PlayerMenu *m, joypad_buttons_t pad, int horizontal, int vertical) {
    unsigned rows[OPTIONS_ROWS];
    const unsigned count = option_rows(m, rows);
    m->row = wrap(m->row, vertical, count);
    const unsigned option = rows[m->row];
    const int direction = horizontal ? horizontal : (int)pad.a;
    const bool open = pad.a || pad.start;
    if (option == OPTIONS_LADDER_ALTERNATE_STAGES && direction) {
        ladder_alternate_stages = !ladder_alternate_stages;
        cpu_options_dirty = true;
    } else if (option == OPTIONS_CPU_DIFFICULTY && direction) {
        cpu_difficulty = wrap(cpu_difficulty, direction, KI_ARCADE_DIFFICULTY_COUNT);
        cpu_options_dirty = true;
        debugf("CPU_DIFFICULTY setting=%u\n", cpu_difficulty);
    } else if (option == OPTIONS_CPU_BREAKERS && direction) {
        cpu_breaker_frequency = wrap(cpu_breaker_frequency, direction, KI_CPU_BREAKERS_COUNT);
        cpu_options_dirty = true;
        debugf("CPU_BREAKERS frequency=%u\n", cpu_breaker_frequency);
    } else if (option == OPTIONS_BREAKER_DIFFICULTY && direction) {
        easy_combo_breakers = !easy_combo_breakers;
        breaker_difficulty_dirty = true;
        debugf("COMBO_BREAKERS easy=%u\n", easy_combo_breakers);
    } else if (option == OPTIONS_TV_OVERSCAN && direction) {
        overscan_percent = wrap(overscan_percent, direction, OVERSCAN_MAX_PERCENT + 1);
        overscan_dirty = true;
        debugf("TV_OVERSCAN percent=%u\n", ki_n64_tv_overscan());
    } else if (option == OPTIONS_CRT_HUD_OFFSET && direction) {
        ki_n64_crt_hud_adjust(horizontal ? horizontal : 1);
    } else if (audio_flags[option] && direction) {
        audio_choices ^= audio_flags[option];
        apply_audio_choices();
        audio_dirty = true;
    } else if (open && option == OPTIONS_AUDIO) {
        show_page(m, KI_PLAYER_AUDIO);
    } else if (option == OPTIONS_BLOOD_LEVEL && direction) {
        ki_n64_blood_mode(wrap(ki_n64_blood_mode_get(), direction,
                               sizeof blood_level_labels / sizeof *blood_level_labels));
    } else if (open && option == OPTIONS_CONTROLS) {
        show_page(m, KI_PLAYER_CONTROLS);
    } else if (open && option == OPTIONS_RESET_SCORES) {
        show_page(m, KI_PLAYER_RESET_SCORES);
    } else if (open && option == OPTIONS_GAMEPLAY) {
        show_page(m, KI_PLAYER_GAMEPLAY);
    } else if (open && option == OPTIONS_BUG_FIXES) {
        show_page(m, KI_PLAYER_BUG_FIXES);
    }
}

/* While binding, the next of the eight buttons goes to the selected attack. Start cancels. */
static void bind_button(KiN64PlayerMenu *m, joypad_buttons_t pad) {
    const unsigned pressed = button_mask(pad);
    if (pad.start) {
        m->binding = false;
    } else if (pressed) {
        const unsigned button = (unsigned)__builtin_ctz(pressed);
        const unsigned old = bindings[button];
        bindings[button] = m->row;
        bindings_dirty = true;
        /* Swap: an attack that just lost its only button takes one the new attack had. */
        bool kept = old == ACTIONS - 1 || old == m->row;
        for (unsigned i = 0; i < BINDINGS; ++i) {
            kept |= bindings[i] == old;
        }
        for (unsigned i = 0; !kept && i < BINDINGS; ++i) {
            if (i != button && bindings[i] == m->row) {
                bindings[i] = old;
                kept = true;
            }
        }
        m->binding = false;
        debugf("CONTROL_BIND button=%u action=%u\n", button, m->row);
    }
}

static void update_controls(KiN64PlayerMenu *m, joypad_buttons_t pad, int vertical) {
    m->row = wrap(m->row, vertical, CONTROL_ROWS);
    if (m->row < ACTIONS && pad.a) {
        m->binding = true;
    } else if (m->row == ACTIONS && pad.a) {
        memcpy(bindings, defaults, sizeof bindings);
        bindings_dirty = true;
    }
}

/* The buttons that give an attack, such as "C up, L". */
static const char *bound_buttons(unsigned action, unsigned limit) {
    static char text[40];
    unsigned length = 0;
    text[0] = '\0';
    for (unsigned i = 0; i < BINDINGS; ++i) {
        if (bindings[i] != action) {
            continue;
        }
        const unsigned need = strlen(button_names[i]) + (length ? 2 : 0);
        if (length + need > limit) {
            snprintf(text + length, sizeof text - length, length ? ", .." : "..");
            break;
        }
        length += snprintf(text + length, sizeof text - length, "%s%s", length ? ", " : "",
                           button_names[i]);
    }
    return length ? text : "None";
}

static KiN64PlayerIntent update_reset_scores(KiN64PlayerMenu *m, joypad_buttons_t pad,
                                             int vertical) {
    m->row = wrap(m->row, vertical, 2);
    if (pad.a) {
        const bool clear = m->row == 1;
        show_page(m, KI_PLAYER_OPTIONS);
        if (clear) {
            return KI_PLAYER_CLEAR_SCORES;
        }
    }
    return KI_PLAYER_STAY;
}

static void update_moves(KiN64PlayerMenu *m, joypad_buttons_t pad, int vertical) {
    const int direction = (pad.d_right || pad.r) - (pad.d_left || pad.l);
    const KiPracticeMovePage page = ki_practice_move_page(m->move_fighter, m->move_page);
    if (direction && page.pages > 1) {
        m->move_page = wrap(m->move_page, direction, page.pages);
        m->move_scroll = 0;
    } else if (vertical < 0 && m->move_scroll > 0) {
        --m->move_scroll;
    } else if (vertical > 0 && m->move_scroll + VISIBLE_MOVES < page.count) {
        ++m->move_scroll;
    }
}

KiN64PlayerIntent ki_n64_player_menu_update(KiN64PlayerMenu *m, joypad_buttons_t pad) {
    if (pad.start && !m->home && m->page != KI_PLAYER_CLOSED) {
        show_page(m, KI_PLAYER_CLOSED);
        return KI_PLAYER_STAY;
    }
    const int horizontal = pad.d_right - pad.d_left;
    const int vertical = pad.d_down - pad.d_up;
    if (m->page == KI_PLAYER_PRACTICE_STAGE) {
        return update_practice_stage(m, pad, horizontal, vertical);
    }
    if (m->page == KI_PLAYER_CONTROLS && m->binding) {
        bind_button(m, pad);
        return KI_PLAYER_STAY;
    }
    if (m->page == KI_PLAYER_BUG_FIX_DETAILS) {
        if (pad.a || pad.b) {
            m->page = KI_PLAYER_BUG_FIXES;
        }
        return KI_PLAYER_STAY;
    }
    if (pad.b) {
        back_from_page(m);
        return KI_PLAYER_STAY;
    }
    switch (m->page) {
    case KI_PLAYER_COMBO_CHALLENGES:
        m->row = wrap(m->row, vertical, COMBO_BACK_ROW + 1);
        if (pad.a) {
            if (m->row != COMBO_BACK_ROW) {
                m->combo_fighter_row = m->row;
                show_page(m, KI_PLAYER_FIGHTER_COMBOS);
            } else {
                show_page(m, KI_PLAYER_CLOSED);
            }
        }
        break;
    case KI_PLAYER_FIGHTER_COMBOS:
        m->row = wrap(m->row, vertical, ki_combo_challenge_count(m->combo_fighter_row));
        if (pad.a) {
            return KI_PLAYER_WATCH_COMBO;
        }
        break;
    case KI_PLAYER_PAUSE:
        return update_pause(m, pad, vertical);
    case KI_PLAYER_TRAINING:
        return update_training(m, pad, horizontal, vertical);
    case KI_PLAYER_P2_HEALTH:
        return update_p2_health(m, pad, horizontal, vertical);
    case KI_PLAYER_SHORTCUTS:
        update_shortcuts(m, pad, horizontal, vertical);
        break;
    case KI_PLAYER_OPTIONS:
    case KI_PLAYER_AUDIO:
    case KI_PLAYER_GAMEPLAY:
        update_options(m, pad, horizontal, vertical);
        break;
    case KI_PLAYER_BUG_FIXES:
        m->row = wrap(m->row, vertical, 2 * KI_BUG_FIX_COUNT);
        if (m->row % 2) {
            if (pad.a || pad.start) {
                m->page = KI_PLAYER_BUG_FIX_DETAILS;
            }
        } else if (pad.a || horizontal) {
            bug_fixes ^= ki_bug_fix_entries[m->row / 2].flag;
            bug_fixes_dirty = true;
            debugf("BUG_FIXES enabled=%u\n", bug_fixes);
        }
        break;
    case KI_PLAYER_CONTROLS:
        update_controls(m, pad, vertical);
        break;
    case KI_PLAYER_RESET_SCORES:
        return update_reset_scores(m, pad, vertical);
    case KI_PLAYER_MOVES:
        update_moves(m, pad, vertical);
        break;
    default:
        break;
    }
    return KI_PLAYER_STAY;
}

typedef struct {
    int x, y, width;
} MenuPanel;

typedef enum {
    MENU_HINTS_NONE,
    MENU_HINTS_BACK,
    MENU_HINTS_SELECT_BACK,
    MENU_HINTS_CHANGE_BACK,
} MenuHints;

enum { HINT_ROW = 16 };

static void tint_menu_box(surface_t *fb, int x, int y, int width, int height, uint16_t tint) {
    for (int row = y; row < y + height; ++row) {
        uint16_t *pixels = (uint16_t *)((uint8_t *)fb->buffer + row * fb->stride) + x;
        for (int col = 0; col < width; ++col) {
            const unsigned pixel = pixels[col];
            /* Average the RGBA5551 color channels without mixing adjacent channels. */
            pixels[col] = ((pixel & tint) + (((pixel ^ tint) & 0xf7bc) >> 1)) | 1;
        }
    }
}

static void draw_hints(surface_t *fb, MenuPanel p, int bottom, MenuHints hints) {
    enum { ICON = 12, ICON_GAP = 5, PAIR_GAP = 16 };

    if (hints == MENU_HINTS_NONE) {
        return;
    }
    const char *action = hints == MENU_HINTS_CHANGE_BACK ? "Change" : "Select";
    static const char back[] = "Back";
    const bool show_action = hints != MENU_HINTS_BACK;
    const int a_width = ICON + ICON_GAP + KI_N64_MENU_GLYPH_WIDTH * (int)strlen(action);
    const int b_width = ICON + ICON_GAP + KI_N64_MENU_GLYPH_WIDTH * (sizeof back - 1);
    const int width = b_width + (show_action ? a_width + PAIR_GAP : 0);
    int x = p.x + (p.width - width) / 2;
    const int y = bottom - 13;
    const uint32_t ink = graphics_make_color(173, 188, 209, 255);
    uint16_t *pixels = fb->buffer;
    if (show_action) {
        ki_n64_menu_button(pixels, x, y - 2, 'A', true);
        ki_n64_menu_text(fb, action, x + ICON + ICON_GAP, y, ink);
        x += a_width + PAIR_GAP;
    }
    ki_n64_menu_button(pixels, x, y - 2, 'B', true);
    ki_n64_menu_text(fb, back, x + ICON + ICON_GAP, y, ink);
}

/* A panel with room for its button hints along the bottom. */
static MenuPanel panel(surface_t *fb, int width, int height, const char *title, bool translucent,
                       MenuHints hints) {
    height += HINT_ROW;
    const MenuPanel p = {(fb->width - width) / 2, (fb->height - height) / 2, width};
    const uint32_t edge = graphics_make_color(70, 77, 90, 255);
    const uint32_t fill = graphics_make_color(13, 18, 28, 255);
    if (translucent) {
        tint_menu_box(fb, p.x + 1, p.y + 2, width - 2, height - 3, fill);
    } else {
        graphics_draw_box(fb, p.x + 1, p.y + 2, width - 2, height - 3, fill);
    }

    graphics_draw_box(fb, p.x, p.y, 1, height, edge);
    graphics_draw_box(fb, p.x + width - 1, p.y, 1, height, edge);
    graphics_draw_box(fb, p.x + 1, p.y + height - 1, width - 2, 1, edge);
    graphics_draw_box(fb, p.x + 1, p.y, width - 2, 2, graphics_make_color(210, 157, 74, 255));
    if (title) {
        ki_n64_menu_text(fb, title, p.x + 12, p.y + 12, graphics_make_color(239, 197, 116, 255));
    }
    draw_hints(fb, p, p.y + height, hints);
    return p;
}

static void row(surface_t *fb, MenuPanel p, int offset, bool selected, const char *label,
                const char *value) {
    const int y = p.y + offset;
    if (selected) {
        graphics_draw_box(fb, p.x + 6, y - 3, p.width - 12, 14,
                          graphics_make_color(43, 56, 74, 255));
        ki_n64_menu_arrow(fb, p.x + 8, y, ki_n64_menu_arrow_ink(true));
    }
    const uint32_t ink = graphics_make_color(248, 248, 240, 255);
    ki_n64_menu_text(fb, label, p.x + 8 + KI_N64_MENU_ARROW_GAP, y, ink);
    if (value) {
        const int width = (int)strlen(value) * KI_N64_MENU_GLYPH_WIDTH;
        ki_n64_menu_text(fb, value, p.x + p.width - 12 - width, y, ink);
    }
}

static void move_input(surface_t *fb, int x, int y, const char *text) {
    const uint32_t muted = graphics_make_color(173, 188, 209, 255);
    while (*text) {
        char line[30];
        unsigned length = 0, space = 0;
        for (; length < sizeof line - 1 && text[length]; ++length) {
            if (text[length] == ' ') {
                space = length;
            }
        }
        if (text[length] && text[length] != ' ' && space) {
            length = space;
        }
        memcpy(line, text, length);
        line[length] = 0;
        ki_n64_menu_text(fb, line, x, y, muted);
        y += 9;
        text += length;
        while (*text == ' ') {
            ++text;
        }
    }
}

static void draw_moves(const KiN64PlayerMenu *m, surface_t *fb) {
    enum {
        MOVE_ROW_HEIGHT = 29,
        MOVE_BODY_TOP = 36,
        MOVE_PANEL_HEIGHT = 49 + MOVE_ROW_HEIGHT * VISIBLE_MOVES
    };

    const KiPracticeMovePage page = ki_practice_move_page(m->move_fighter, m->move_page);
    const char *fighter = ki_practice_fighter_name(m->move_fighter);
    const MenuPanel p = panel(fb, 256, MOVE_PANEL_HEIGHT, NULL, !m->home, MENU_HINTS_BACK);
    if (!page.pages) {
        return;
    }

    char counter[16];
    snprintf(counter, sizeof counter, "%u/%u", m->move_page + 1, page.pages);
    const uint32_t ink = graphics_make_color(248, 248, 240, 255);
    const uint32_t muted = graphics_make_color(173, 188, 209, 255);
    const char *category = ki_practice_move_section_name(page.section);
    const int title_x = p.x + 6;
    const int title_y = p.y + 12;
    const int counter_x = p.x + p.width - 6 - 8 * (int)strlen(counter);
    const int category_limit = counter_x - 4 - 8 * (int)strlen(category);
    int category_x = title_x + 8 * (int)strlen(fighter) + 16;
    if (category_x > category_limit) {
        category_x = category_limit;
    }
    ki_n64_menu_text(fb, fighter, title_x, title_y, graphics_make_color(239, 197, 116, 255));
    ki_n64_menu_text(fb, category, category_x, title_y, ink);
    ki_n64_menu_text(fb, counter, counter_x, title_y, muted);
    graphics_draw_box(fb, p.x + 12, p.y + 26, p.width - 24, 1,
                      graphics_make_color(70, 77, 90, 255));
    if (page.count > VISIBLE_MOVES) {
        const int x = p.x + p.width - 7, y = p.y + MOVE_BODY_TOP;
        const int height = MOVE_PANEL_HEIGHT - MOVE_BODY_TOP - 12;
        const int thumb = height * VISIBLE_MOVES / page.count;
        const int offset = m->move_scroll * (height - thumb) / (page.count - VISIBLE_MOVES);
        graphics_draw_box(fb, x, y, 3, height, graphics_make_color(43, 56, 74, 255));
        graphics_draw_box(fb, x, y + offset, 3, thumb, muted);
    }
    for (unsigned i = 0; i < VISIBLE_MOVES && m->move_scroll + i < page.count; ++i) {
        const KiPracticeMove *move =
            ki_practice_move(m->move_fighter, page.first + m->move_scroll + i);
        const int y = p.y + MOVE_BODY_TOP + MOVE_ROW_HEIGHT * i;
        ki_n64_menu_text(fb, move->name, p.x + 12, y, ink);
        move_input(fb, p.x + 12, y + 9, move->input);
    }
}

static const char *const option_labels[] = {
    [OPTIONS_CONTROLS] = "Configure controller",
    [OPTIONS_RESET_SCORES] = "Reset high scores",
    [OPTIONS_GAMEPLAY] = "Gameplay",
    [OPTIONS_LADDER_ALTERNATE_STAGES] = "Ladder alternate stages",
    [OPTIONS_CPU_DIFFICULTY] = "CPU difficulty",
    [OPTIONS_CPU_BREAKERS] = "AI breaker frequency",
    [OPTIONS_BREAKER_DIFFICULTY] = "Combo breakers",
    [OPTIONS_TV_OVERSCAN] = "TV overscan",
    [OPTIONS_CRT_HUD_OFFSET] = "HUD offset",
    [OPTIONS_BUG_FIXES] = "Arcade Bug Fixes",
    [OPTIONS_AUDIO] = "Audio",
    [OPTIONS_ANNOUNCER] = "Announcer",
    [OPTIONS_SELECT_MUSIC] = "Char. select music",
    [OPTIONS_CREDITS_MUSIC] = "Credits music",
    [OPTIONS_BLOOD_LEVEL] = "Blood level",
};
static const char *const reset_labels[] = {"Cancel", "Clear saved high scores"};
static const char restore_defaults_label[] = "Restore defaults";

/* Rows that open another menu page end with this mark. */
static const char submenu_mark[] = ">";

static bool option_opens_submenu(unsigned option) {
    return option == OPTIONS_CONTROLS || option == OPTIONS_RESET_SCORES ||
           option == OPTIONS_GAMEPLAY || option == OPTIONS_AUDIO || option == OPTIONS_BUG_FIXES;
}

static const char *option_value(unsigned row) {
    switch (row) {
    case OPTIONS_LADDER_ALTERNATE_STAGES:
        return ladder_alternate_stages ? "On" : "Off";
    case OPTIONS_CPU_DIFFICULTY:
        return cpu_difficulty_labels[cpu_difficulty];
    case OPTIONS_CPU_BREAKERS:
        return cpu_breaker_labels[cpu_breaker_frequency];
    case OPTIONS_BREAKER_DIFFICULTY:
        return easy_combo_breakers ? "Easy" : "Normal";
    case OPTIONS_TV_OVERSCAN: {
        static char label[16];
        if (!overscan_percent) {
            return "Off";
        }
        snprintf(label, sizeof label, "%u%%", overscan_percent);
        return label;
    }
    case OPTIONS_CRT_HUD_OFFSET: {
        static char label[16];
        snprintf(label, sizeof label, "%u px", ki_n64_crt_hud_rows());
        return label;
    }
    case OPTIONS_SELECT_MUSIC:
    case OPTIONS_CREDITS_MUSIC:
        return audio_choices & audio_flags[row] ? "Alternate" : "Original";
    case OPTIONS_ANNOUNCER:
        return ki_n64_audio_2013_announcer() ? "KI (2013)" : "Original";
    case OPTIONS_BLOOD_LEVEL:
        return blood_level_labels[ki_n64_blood_mode_get()];
    default:
        return NULL;
    }
}

enum { ARCADE_DIGIT_WIDTH = 9 };

/* A percent sign the size of the arcade menu digits, with a dark shadow. */
static void draw_percent_sign(uint16_t *pixels, int x, int y, bool rgba) {
    static const uint8_t rows[] = {0x62, 0x94, 0x94, 0x68, 0x08, 0x10, 0x16, 0x29, 0x29, 0x46};
    const uint16_t ink = rgba ? 0xffff : 0x7fff, shadow = rgba ? 0x0001 : 0;
    for (int pass = 1; pass >= 0; --pass) {
        for (unsigned row = 0; row < sizeof rows; ++row) {
            uint16_t *line = pixels + (y + (int)row + pass) * 320 + x + pass;
            for (unsigned col = 0; col < 8; ++col) {
                if (rows[row] & (0x80u >> col)) {
                    line[col] = pass ? shadow : ink;
                }
            }
        }
    }
}

static void draw_bug_fix_details(KiSelection *selection, uint16_t *pixels, unsigned row,
                                 bool rgba) {
    enum { LEFT = 13, RIGHT = 307, TOP = 75, BOTTOM = 193 };

    const uint16_t edge = rgba ? ki_fx_bgr_to_rgba(0x22fa) : 0x22fa;
    const uint16_t fill = rgba ? ki_fx_bgr_to_rgba(0x1041) : 0x1041;
    for (unsigned y = TOP; y < BOTTOM; ++y) {
        for (unsigned x = LEFT; x < RIGHT; ++x) {
            pixels[y * 320 + x] =
                y == TOP || y == BOTTOM - 1 || x == LEFT || x == RIGHT - 1 ? edge : fill;
        }
    }
    ki_n64_arcade_menu_text(selection, pixels, ki_bug_fix_entries[row].label, 160, 82, 2, true,
                            rgba);
    for (unsigned i = 0; i < KI_BUG_FIX_DETAIL_LINES && ki_bug_fix_entries[row].details[i]; ++i) {
        ki_n64_arcade_menu_text(selection, pixels, ki_bug_fix_entries[row].details[i], 160,
                                101 + 13 * i, 2, true, rgba);
    }
    ki_n64_menu_button(pixels, 126, 173, 'B', rgba);
    ki_n64_arcade_menu_text(selection, pixels, "Close", 143, 175, 2, false, rgba);
}

void ki_n64_player_menu_draw_home(const KiN64PlayerMenu *m, KiSelection *selection,
                                  uint16_t *pixels, bool rgba) {
    static const char *const titles[] = {
        [KI_PLAYER_OPTIONS] = "Options",
        [KI_PLAYER_GAMEPLAY] = "Gameplay",
        [KI_PLAYER_AUDIO] = "Audio",
        [KI_PLAYER_CONTROLS] = "Configure controller",
        [KI_PLAYER_RESET_SCORES] = "Reset high scores",
        [KI_PLAYER_BUG_FIXES] = "Arcade Bug Fixes",
    };
    const bool controls = m->page == KI_PLAYER_CONTROLS;
    const bool reset = m->page == KI_PLAYER_RESET_SCORES;
    const bool details = m->page == KI_PLAYER_BUG_FIX_DETAILS;
    const bool fixes = details || m->page == KI_PLAYER_BUG_FIXES;
    unsigned rows[OPTIONS_ROWS];
    const unsigned count = controls ? CONTROL_ROWS
                           : reset  ? 2
                           : fixes  ? 2 * KI_BUG_FIX_COUNT
                                    : option_rows(m, rows);
    const unsigned option_spacing = count > 9 ? 15 : count > 8 ? 17 : 20;
    if (!rgba) {
        ki_selection_art_background(&selection->art, pixels);
    }
    surface_t fb = ki_n64_menu_pixels(pixels);
    ki_n64_arcade_menu_text(selection, pixels, titles[fixes ? KI_PLAYER_BUG_FIXES : m->page], 160,
                            32, 1, true, rgba);
    for (unsigned i = 0; i < count; ++i) {
        const bool details_row = fixes && i % 2;
        const unsigned y = controls ? 55 + i * 17
                           : reset  ? 102 + i * 19
                           : fixes  ? 54 + (i / 2) * 30 + (i % 2) * 14
                                    : 58 + i * option_spacing;
        const char *label;
        const char *value = NULL;
        bool submenu = false;
        if (controls) {
            label = i < ACTIONS ? action_names[i] : restore_defaults_label;
            if (i < ACTIONS) {
                value = m->binding && i == m->row ? "?" : bound_buttons(i, 14);
            }
        } else if (reset) {
            label = reset_labels[i];
        } else if (details_row) {
            label = "Details";
        } else if (fixes) {
            label = ki_bug_fix_entries[i / 2].label;
            value = bug_fixes & ki_bug_fix_entries[i / 2].flag ? "On" : "Off";
        } else {
            const unsigned option = rows[i];
            label = option == OPTIONS_LADDER_ALTERNATE_STAGES ? "Ladder alt. stages"
                                                              : option_labels[option];
            value = option == OPTIONS_ANNOUNCER && ki_n64_audio_2013_announcer()
                        ? "KI 2013"
                        : option_value(option);
            submenu = option_opens_submenu(option);
        }

        enum {
            ARROW_X = 26,
            LABEL_X = ARROW_X + KI_N64_MENU_ARROW_GAP,
            VALUE_CENTER = 269,
            BUTTONS_X = 178
        };

        const unsigned indent = details_row ? 16 : 0;
        if (i == m->row) {
            ki_n64_menu_arrow(&fb, ARROW_X + indent, y, ki_n64_menu_arrow_ink(rgba));
        }
        ki_n64_arcade_menu_text(selection, pixels, label, LABEL_X + indent, y, 2, false, rgba);
        const size_t length = value ? strlen(value) : 0;
        if (submenu) {
            ki_selection_submenu_mark(pixels, VALUE_CENTER - 2, y + 2, rgba ? 0xffff : 0x7fff);
        } else if (value && controls) {
            ki_n64_arcade_menu_text(selection, pixels, value, BUTTONS_X, y, 2, false, rgba);
        } else if (length && value[length - 1] == '%') {
            /* The arcade font has no percent sign: draw the digits, then the sign. */
            char digits[8];
            snprintf(digits, sizeof digits, "%.*s", (int)length - 1, value);
            const int width = (int)(length - 1) * ARCADE_DIGIT_WIDTH;
            ki_n64_arcade_menu_text(selection, pixels, digits, VALUE_CENTER - 4, y, 2, true, rgba);
            draw_percent_sign(pixels, VALUE_CENTER - 4 + width / 2 + 1, y, rgba);
        } else if (value) {
            ki_n64_arcade_menu_text(selection, pixels, value, VALUE_CENTER, y, 2, true, rgba);
        }
    }
    if (details) {
        draw_bug_fix_details(selection, pixels, m->row / 2, rgba);
        return;
    }
    if (m->notice || (controls && m->binding)) {
        const char *text = m->notice ? m->notice : "Press a button. Start cancels";
        ki_n64_arcade_menu_text(selection, pixels, text, 160, 213, 2, true, rgba);
        return;
    }
    if (ki_n64_settings_notice()) {
        ki_n64_arcade_menu_text(selection, pixels, "Settings save failed", 160, 213, 2, true, rgba);
        return;
    }

    /* The same buttons and places as the Extras menu. */
    enum { TEXT_Y = 213, BUTTON_Y = TEXT_Y - 2, SELECT_X = 89, BACK_X = 180, LABEL_OFFSET = 17 };

    const char *action = controls ? "Change" : fixes && !(m->row % 2) ? "Toggle" : "Select";
    ki_n64_menu_button(pixels, SELECT_X, BUTTON_Y, 'A', rgba);
    ki_n64_arcade_menu_text(selection, pixels, action, SELECT_X + LABEL_OFFSET, TEXT_Y, 2, false,
                            rgba);
    ki_n64_menu_button(pixels, BACK_X, BUTTON_Y, 'B', rgba);
    ki_n64_arcade_menu_text(selection, pixels, "Back", BACK_X + LABEL_OFFSET, TEXT_Y, 2, false,
                            rgba);
}

void ki_n64_player_menu_draw(const KiN64PlayerMenu *m, surface_t *fb) {
    switch (m->page) {
    case KI_PLAYER_PAUSE: {
        static const char *const labels[] = {
            [PAUSE_RESUME] = "Resume",
            [PAUSE_MOVES] = "Move list",
            [PAUSE_RESTART] = "Reset Practice",
            [PAUSE_TRAINING] = "Training settings",
            [PAUSE_CHARACTERS] = "Character select",
            [PAUSE_STAGE] = "Stage select",
            [PAUSE_OPTIONS] = "Options",
            [PAUSE_COMBOS] = "Combo Challenges",
            [PAUSE_QUIT] = "Quit",
        };
        const unsigned count = pause_rows(m);
        const MenuPanel p = panel(fb, 224, 39 + 17 * count, "Paused", true, MENU_HINTS_SELECT_BACK);
        for (unsigned i = 0; i < count; ++i) {
            const unsigned action = pause_action(m, i);
            const int offset = 32 + 17 * i;
            row(fb, p, offset, m->row == i, labels[action],
                pause_opens_submenu(action) ? submenu_mark : NULL);
            if (action == PAUSE_RESTART) {
                const int x = p.x + p.width - 12 - KI_N64_MENU_Z_BUTTON_WIDTH;
                ki_n64_menu_button(fb->buffer, x, p.y + offset - 2, 'Z', true);
            }
        }
        break;
    }
    case KI_PLAYER_COMBO_CHALLENGES: {
        const int spacing = 15;
        const MenuPanel p = panel(fb, 264, 39 + spacing * (COMBO_BACK_ROW + 1), "Combo Challenges",
                                  true, MENU_HINTS_SELECT_BACK);
        for (unsigned i = 0; i < KI_COMBO_FIGHTER_COUNT; ++i) {
            const unsigned fighter = ki_combo_fighter(i);
            row(fb, p, 32 + spacing * i, m->row == i, ki_practice_fighter_name(fighter),
                submenu_mark);
        }
        row(fb, p, 32 + spacing * COMBO_BACK_ROW, m->row == COMBO_BACK_ROW, "Back to Practice",
            NULL);
        break;
    }
    case KI_PLAYER_FIGHTER_COMBOS: {
        const unsigned fighter = ki_combo_fighter(m->combo_fighter_row);
        const unsigned count = ki_combo_challenge_count(m->combo_fighter_row);
        const MenuPanel p = panel(fb, 264, 39 + 17 * count, ki_practice_fighter_name(fighter), true,
                                  MENU_HINTS_SELECT_BACK);
        for (unsigned i = 0; i < count; ++i) {
            const unsigned index = ki_combo_challenge_index(m->combo_fighter_row, i);
            const KiComboChallenge *challenge = &ki_combo_challenges[index];
            char value[24];
            snprintf(value, sizeof value, "%u hits%s", challenge->hits,
                     (combo_completed & combo_progress_flag(index, fighter)) ? "  Done" : "");
            row(fb, p, 32 + 17 * i, m->row == i, ki_combo_kind_name(challenge->kind), value);
        }
        break;
    }
    case KI_PLAYER_OPTIONS:
    case KI_PLAYER_AUDIO:
    case KI_PLAYER_GAMEPLAY: {
        unsigned rows[OPTIONS_ROWS];
        const unsigned count = option_rows(m, rows);
        const char *notice = m->notice                  ? m->notice
                             : ki_n64_settings_notice() ? "Settings save failed"
                                                        : NULL;
        const int height = 39 + 17 * count + (notice ? 17 : 0);
        const char *title = m->page == KI_PLAYER_GAMEPLAY ? "Gameplay"
                            : m->page == KI_PLAYER_AUDIO  ? "Audio"
                                                          : "Options";
        const MenuPanel p = panel(fb, 264, height, title, true, MENU_HINTS_SELECT_BACK);
        for (unsigned i = 0; i < count; ++i) {
            const unsigned option = rows[i];
            row(fb, p, 32 + 17 * i, m->row == i, option_labels[option],
                option_opens_submenu(option) ? submenu_mark : option_value(option));
        }
        if (notice) {
            ki_n64_menu_text(fb, notice, p.x + 12, p.y + 32 + 17 * count,
                             graphics_make_color(173, 188, 209, 255));
        }
        break;
    }
    case KI_PLAYER_CONTROLS: {
        const MenuHints hints = m->binding ? MENU_HINTS_NONE : MENU_HINTS_CHANGE_BACK;
        const int height = 39 + 17 * CONTROL_ROWS;
        const MenuPanel p = panel(fb, 264, height, "Configure controller", true, hints);
        for (unsigned i = 0; i < ACTIONS; ++i) {
            row(fb, p, 32 + 17 * i, m->row == i, action_names[i],
                m->binding && m->row == i ? "?" : bound_buttons(i, 15));
        }
        row(fb, p, 32 + 17 * ACTIONS, m->row == ACTIONS, restore_defaults_label, NULL);
        if (m->binding) {
            static const char prompt[] = "Press a button. Start resumes";
            const int width = (int)sizeof prompt - 1;
            ki_n64_menu_text(fb, prompt, p.x + (p.width - width * KI_N64_MENU_GLYPH_WIDTH) / 2,
                             p.y + height + HINT_ROW - 13, graphics_make_color(239, 197, 116, 255));
        }
        break;
    }
    case KI_PLAYER_RESET_SCORES: {
        const MenuPanel p = panel(fb, 264, 73, "Reset high scores", true, MENU_HINTS_SELECT_BACK);
        for (unsigned i = 0; i < sizeof reset_labels / sizeof *reset_labels; ++i) {
            row(fb, p, 32 + 17 * i, m->row == i, reset_labels[i], NULL);
        }
        break;
    }
    case KI_PLAYER_PRACTICE_STAGE: {
        const MenuPanel p =
            panel(fb, 272, 39 + 17 * VISIBLE_STAGES, "Stage select", true, MENU_HINTS_SELECT_BACK);
        unsigned stage = m->practice_stage;
        for (unsigned i = 0; i < m->row; ++i) {
            stage = step_practice_stage(stage, -1);
        }
        for (unsigned i = 0; i < VISIBLE_STAGES; ++i) {
            row(fb, p, 32 + 17 * i, i == m->row, ki_practice_stage_label(stage), NULL);
            stage = step_practice_stage(stage, 1);
        }
        break;
    }
    case KI_PLAYER_TRAINING: {
        const MenuPanel p = panel(fb, 240, 39 + 17 * TRAINING_ROWS, "Training settings", true,
                                  MENU_HINTS_SELECT_BACK);
        row(fb, p, 32, m->row == TRAINING_HEALTH, "P2 health", submenu_mark);
        row(fb, p, 49, m->row == TRAINING_DUMMY, "Dummy behavior", dummy_names[m->practice.dummy]);
        row(fb, p, 66, m->row == TRAINING_SAVE, "Save position", NULL);
        row(fb, p, 83, m->row == TRAINING_RESTORE, "Restore position",
            m->practice_saved ? NULL : "Empty");
        row(fb, p, 100, m->row == TRAINING_SHORTCUTS, "Shortcuts", submenu_mark);
        row(fb, p, 117, m->row == TRAINING_CLOCK, "Match clock",
            ki_practice_clock_name(m->practice.match_clock));
        row(fb, p, 134, m->row == TRAINING_AUTO_REFRESH, "Auto refresh health",
            m->practice.auto_refresh ? "On" : "Off");
        row(fb, p, 151, m->row == TRAINING_BREAKER_POWER, "Breaker power",
            m->practice.breaker_power ? "On" : "Off");
        break;
    }
    case KI_PLAYER_P2_HEALTH: {
        const MenuPanel p = panel(fb, 224, 107, "P2 health", true, MENU_HINTS_SELECT_BACK);
        for (unsigned i = 0; i < KI_P2_HEALTH_STATES; ++i) {
            char percent[8];
            if (i < KI_P2_LIFE_BARS) {
                snprintf(percent, sizeof percent, "%u%%", m->practice_health[i]);
            }
            row(fb, p, 32 + 17 * i, m->row == i, ki_practice_health_name(i),
                i < KI_P2_LIFE_BARS ? percent : NULL);
        }
        break;
    }
    case KI_PLAYER_SHORTCUTS: {
        const MenuPanel p = panel(fb, 248, 153, "Shortcuts", true, MENU_HINTS_SELECT_BACK);
        for (unsigned i = 0; i < SHORTCUTS; ++i) {
            char chord[16];
            if (shortcuts[i] != BINDINGS) {
                snprintf(chord, sizeof chord, "Z + %s", button_names[shortcuts[i]]);
            }
            row(fb, p, 32 + 17 * i, m->row == i, shortcut_name(i),
                shortcuts[i] == BINDINGS ? "Off" : chord);
        }
        row(fb, p, 32 + 17 * SHORTCUTS, m->row == SHORTCUTS, "Restore defaults", NULL);
        break;
    }
    case KI_PLAYER_MOVES:
        draw_moves(m, fb);
        break;
    default:
        break;
    }
}
