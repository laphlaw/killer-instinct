#include "controls.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const actionTokens[KI_CONTROL_ACTIONS] = {"left", "right", "up", "down", "lp",
                                                             "mp",   "hp",    "lk", "mk",   "hk"};
static const char *const actionNames[KI_CONTROL_ACTIONS] = {"Left", "Right", "Up", "Down", "LP",
                                                            "MP",   "HP",    "LK", "MK",   "HK"};
static const char *const padTokens[KI_PAD_INPUTS] = {
    [KI_PAD_A] = "a",         [KI_PAD_B] = "b",   [KI_PAD_X] = "x",       [KI_PAD_Y] = "y",
    [KI_PAD_RB] = "rb",       [KI_PAD_LT] = "lt", [KI_PAD_RT] = "rt",     [KI_PAD_LS] = "ls",
    [KI_PAD_RS] = "rs",       [KI_PAD_UP] = "up", [KI_PAD_DOWN] = "down", [KI_PAD_LEFT] = "left",
    [KI_PAD_RIGHT] = "right",
};
static const char *const padNames[3][KI_PAD_INPUTS] = {
    [KI_PAD_STYLE_XBOX] = {"A", "B", "X", "Y", "RB", "LT", "RT", "LS", "RS", "Dpad Up", "Dpad Down",
                           "Dpad Left", "Dpad Right"},
    [KI_PAD_STYLE_PLAYSTATION] = {"Cross", "Circle", "Square", "Triangle", "R1", "L2", "R2", "L3",
                                  "R3", "Dpad Up", "Dpad Down", "Dpad Left", "Dpad Right"},
    /* SDL and the Game Controller framework name Nintendo face buttons by label. */
    [KI_PAD_STYLE_NINTENDO] = {"A", "B", "X", "Y", "R", "ZL", "ZR", "LS", "RS", "Dpad Up",
                               "Dpad Down", "Dpad Left", "Dpad Right"},
};

/* Directions on the D-pad; punches on X, Y and RB; kicks on A, B and RT. */
static const uint8_t defaultPad[KI_CONTROL_ACTIONS] = {
    KI_PAD_LEFT, KI_PAD_RIGHT, KI_PAD_UP, KI_PAD_DOWN, KI_PAD_X,
    KI_PAD_Y,    KI_PAD_RB,    KI_PAD_A,  KI_PAD_B,    KI_PAD_RT,
};

static bool playerUsesKey(const KiControls *c, unsigned player, unsigned key) {
    for (unsigned a = 0; a < KI_CONTROL_ACTIONS; ++a) {
        if (c->keys[player][a] == key) {
            return true;
        }
    }
    return false;
}

void ki_controls_default_player(KiControls *c, unsigned player,
                                const unsigned keys[KI_CONTROL_PLAYERS][KI_CONTROL_ACTIONS]) {
    for (unsigned a = 0; a < KI_CONTROL_ACTIONS; ++a) {
        c->keys[player][a] = (uint16_t)keys[player][a];
        c->pad[player][a] = defaultPad[a];
    }
    /* The keyboard is shared: another player holding one of these keys after
     * a swap gets its own default back, or no key if that is taken too. */
    for (unsigned p = 0; p < KI_CONTROL_PLAYERS; ++p) {
        for (unsigned a = 0; p != player && a < KI_CONTROL_ACTIONS; ++a) {
            if (c->keys[p][a] == KI_KEY_NONE || !playerUsesKey(c, player, c->keys[p][a])) {
                continue;
            }
            const unsigned own = keys[p][a];
            c->keys[p][a] = KI_KEY_NONE;
            const bool free = !playerUsesKey(c, player, own) && !playerUsesKey(c, p, own);
            c->keys[p][a] = free ? (uint16_t)own : KI_KEY_NONE;
        }
    }
}

void ki_controls_default(KiControls *c,
                         const unsigned keys[KI_CONTROL_PLAYERS][KI_CONTROL_ACTIONS]) {
    for (unsigned p = 0; p < KI_CONTROL_PLAYERS; ++p) {
        ki_controls_default_player(c, p, keys);
    }
}

void ki_controls_assign_key(KiControls *c, unsigned player, unsigned action, unsigned key) {
    uint16_t old = c->keys[player][action];
    for (unsigned p = 0; p < KI_CONTROL_PLAYERS; ++p) {
        for (unsigned a = 0; a < KI_CONTROL_ACTIONS; ++a) {
            if (c->keys[p][a] == key && (p != player || a != action)) {
                c->keys[p][a] = old;
            }
        }
    }
    c->keys[player][action] = (uint16_t)key;
}

void ki_controls_assign_pad(KiControls *c, unsigned player, unsigned action, unsigned input) {
    uint8_t old = c->pad[player][action];
    for (unsigned a = 0; a < KI_CONTROL_ACTIONS; ++a) {
        if (c->pad[player][a] == input && a != action) {
            c->pad[player][a] = old;
        }
    }
    c->pad[player][action] = (uint8_t)input;
}

unsigned ki_controls_keyboard(const KiControls *c, unsigned player, const bool *keys,
                              unsigned key_count) {
    unsigned bits = 0;
    for (unsigned a = 0; a < KI_CONTROL_ACTIONS; ++a) {
        unsigned key = c->keys[player][a];
        if (key < key_count && keys[key]) {
            bits |= 1u << a;
        }
    }
    return bits;
}

unsigned ki_controls_pad(const KiControls *c, unsigned player, unsigned held) {
    unsigned bits = 0;
    for (unsigned a = 0; a < KI_CONTROL_ACTIONS; ++a) {
        unsigned input = c->pad[player][a];
        if (input < KI_PAD_INPUTS && (held & (1u << input))) {
            bits |= 1u << a;
        }
    }
    return bits;
}

const char *ki_control_action_name(unsigned action) {
    return action < KI_CONTROL_ACTIONS ? actionNames[action] : "";
}

const char *ki_pad_input_name(KiPadStyle style, unsigned input) {
    if (input >= KI_PAD_INPUTS) {
        return "None";
    }
    return padNames[style <= KI_PAD_STYLE_NINTENDO ? style : KI_PAD_STYLE_XBOX][input];
}

size_t ki_controls_format(const KiControls *c, char *out, size_t capacity) {
    size_t used = 0;
    for (unsigned p = 0; p < KI_CONTROL_PLAYERS; ++p) {
        for (unsigned a = 0; a < KI_CONTROL_ACTIONS; ++a) {
            char key[8];
            if (c->keys[p][a] == KI_KEY_NONE) {
                snprintf(key, sizeof key, "none");
            } else {
                snprintf(key, sizeof key, "%u", c->keys[p][a]);
            }
            unsigned input = c->pad[p][a];
            int n = snprintf(out + used, capacity - used, "%u key %s %s\n%u pad %s %s\n", p + 1,
                             actionTokens[a], key, p + 1, actionTokens[a],
                             input < KI_PAD_INPUTS ? padTokens[input] : "none");
            if (n < 0 || (size_t)n >= capacity - used) {
                return 0;
            }
            used += (size_t)n;
        }
    }
    return used;
}

static int lookup(const char *const *names, unsigned count, const char *word) {
    for (unsigned i = 0; i < count; ++i) {
        if (!strcmp(names[i], word)) {
            return (int)i;
        }
    }
    return -1;
}

/* One "player kind action value" line; returns false for anything else. */
static bool parseLine(KiControls *c, uint32_t seen[KI_CONTROL_PLAYERS], const char *line,
                      unsigned key_count) {
    char player[4], kind[4], action[8], value[8], extra[2];
    if (sscanf(line, "%3s %3s %7s %7s %1s", player, kind, action, value, extra) != 4) {
        return false;
    }
    int p = !strcmp(player, "1") ? 0 : !strcmp(player, "2") ? 1 : -1;
    int a = lookup(actionTokens, KI_CONTROL_ACTIONS, action);
    bool pad = !strcmp(kind, "pad");
    if (p < 0 || a < 0 || (!pad && strcmp(kind, "key"))) {
        return false;
    }
    uint32_t bit = 1u << (a + (pad ? KI_CONTROL_ACTIONS : 0));
    if (seen[p] & bit) {
        return false;
    }
    seen[p] |= bit;
    if (pad) {
        int input = lookup(padTokens, KI_PAD_INPUTS, value);
        if (input < 0 && strcmp(value, "none")) {
            return false;
        }
        c->pad[p][a] = input < 0 ? KI_PAD_NONE : (uint8_t)input;
    } else if (!strcmp(value, "none")) {
        c->keys[p][a] = KI_KEY_NONE;
    } else {
        char *end;
        unsigned long key = strtoul(value, &end, 10);
        if (*end || value[0] < '0' || value[0] > '9' || key >= key_count) {
            return false;
        }
        c->keys[p][a] = (uint16_t)key;
    }
    return true;
}

bool ki_controls_parse(KiControls *controls, const char *text, size_t size, unsigned key_count) {
    KiControls parsed = *controls;
    uint32_t seen[KI_CONTROL_PLAYERS] = {0};
    const char *p = text, *end = text + size;
    while (p < end) {
        const char *line = p;
        while (p < end && *p != '\n') {
            ++p;
        }
        size_t length = (size_t)(p - line);
        if (p < end) {
            ++p;
        }
        if (length && line[length - 1] == '\r') {
            --length;
        }
        if (!length) {
            continue;
        }
        char copy[40];
        if (length >= sizeof copy) {
            return false;
        }
        memcpy(copy, line, length);
        copy[length] = '\0';
        if (!parseLine(&parsed, seen, copy, key_count)) {
            return false;
        }
    }
    const uint32_t all = (1u << (2 * KI_CONTROL_ACTIONS)) - 1;
    if (seen[0] != all || seen[1] != all) {
        return false;
    }
    *controls = parsed;
    return true;
}
