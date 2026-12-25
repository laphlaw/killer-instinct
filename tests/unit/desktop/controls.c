/* Desktop control assignments, swaps and their saved text form. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "platform/desktop/shared/controls.h"

enum { KEYS = 200, LP = 4, HK = 9 };

static const unsigned defaultKeys[2][10] = {
    {0, 2, 13, 1, 3, 5, 4, 9, 11, 45},
    {123, 124, 126, 125, 32, 34, 31, 38, 40, 37},
};

static unsigned pad(unsigned input) {
    return 1u << input;
}

static void defaults_follow_host_keys_and_the_old_pad_layout(void) {
    KiControls c;
    ki_controls_default(&c, defaultKeys);
    bool keys[KEYS] = {0};
    keys[0] = keys[45] = true;
    assert(ki_controls_keyboard(&c, 0, keys, KEYS) == (1u | 512u));
    assert(ki_controls_keyboard(&c, 1, keys, KEYS) == 0);
    assert(ki_controls_pad(&c, 0, pad(KI_PAD_X)) == 16);
    assert(ki_controls_pad(&c, 0, pad(KI_PAD_Y)) == 32);
    assert(ki_controls_pad(&c, 0, pad(KI_PAD_RB)) == 64);
    assert(ki_controls_pad(&c, 0, pad(KI_PAD_A)) == 128);
    assert(ki_controls_pad(&c, 0, pad(KI_PAD_B)) == 256);
    assert(ki_controls_pad(&c, 0, pad(KI_PAD_RT)) == 512);
    assert(ki_controls_pad(&c, 1, pad(KI_PAD_LEFT) | pad(KI_PAD_UP)) == (1u | 4u));
    assert(ki_controls_pad(&c, 0, pad(KI_PAD_LT) | pad(KI_PAD_LS) | pad(KI_PAD_RS)) == 0);
}

static void a_used_input_swaps(void) {
    KiControls c;
    ki_controls_default(&c, defaultKeys);
    /* P1 LP takes P1 HK's key; HK gets LP's old key. */
    ki_controls_assign_key(&c, 0, LP, 45);
    assert(c.keys[0][LP] == 45 && c.keys[0][HK] == 3);
    /* The keyboard is shared, so P2's key swaps across players. */
    ki_controls_assign_key(&c, 0, LP, 123);
    assert(c.keys[0][LP] == 123 && c.keys[1][0] == 45);
    /* A free key leaves the others alone. */
    ki_controls_assign_key(&c, 0, LP, 150);
    assert(c.keys[0][LP] == 150 && c.keys[1][0] == 45);
    /* Each player's controller is separate. */
    ki_controls_assign_pad(&c, 0, LP, KI_PAD_RT);
    assert(c.pad[0][LP] == KI_PAD_RT && c.pad[0][HK] == KI_PAD_X && c.pad[1][HK] == KI_PAD_RT);
    ki_controls_assign_pad(&c, 1, 0, KI_PAD_LT);
    assert(c.pad[1][0] == KI_PAD_LT && c.pad[0][0] == KI_PAD_LEFT);
    assert(ki_controls_pad(&c, 1, pad(KI_PAD_LT)) == 1);
    ki_controls_default_player(&c, 0, defaultKeys);
    assert(c.keys[0][LP] == 3 && c.pad[0][LP] == KI_PAD_X && c.pad[1][0] == KI_PAD_LT);
    /* P2 Left held P1's default HK key; restoring P1 gives P2 its own back. */
    assert(c.keys[0][HK] == 45 && c.keys[1][0] == 123);
}

static void restoring_a_player_leaves_no_shared_key(void) {
    KiControls c;
    ki_controls_default(&c, defaultKeys);
    /* P1 LP takes P2 Left's key, so P2 Left gets P1's F. */
    ki_controls_assign_key(&c, 0, LP, 123);
    assert(c.keys[1][0] == 3);
    ki_controls_default_player(&c, 0, defaultKeys);
    assert(c.keys[0][LP] == 3 && c.keys[1][0] == 123);
    /* When P2's own default is taken by another P2 action, the clash is cleared. */
    ki_controls_assign_key(&c, 0, LP, 123);
    ki_controls_assign_key(&c, 1, 1, 123);
    assert(c.keys[1][0] == 3 && c.keys[1][1] == 123 && c.keys[0][LP] == 124);
    ki_controls_default_player(&c, 0, defaultKeys);
    assert(c.keys[0][LP] == 3 && c.keys[1][0] == KI_KEY_NONE && c.keys[1][1] == 123);
}

static void names(void) {
    assert(!strcmp(ki_control_action_name(LP), "LP"));
    assert(!strcmp(ki_pad_input_name(KI_PAD_STYLE_XBOX, KI_PAD_A), "A"));
    assert(!strcmp(ki_pad_input_name(KI_PAD_STYLE_PLAYSTATION, KI_PAD_A), "Cross"));
    assert(!strcmp(ki_pad_input_name(KI_PAD_STYLE_PLAYSTATION, KI_PAD_Y), "Triangle"));
    assert(!strcmp(ki_pad_input_name(KI_PAD_STYLE_NINTENDO, KI_PAD_RT), "ZR"));
    assert(!strcmp(ki_pad_input_name(KI_PAD_STYLE_XBOX, KI_PAD_NONE), "None"));
}

static void text_round_trips(void) {
    KiControls c, read;
    ki_controls_default(&c, defaultKeys);
    ki_controls_assign_key(&c, 1, HK, 150);
    ki_controls_assign_pad(&c, 0, 0, KI_PAD_LS);
    c.keys[0][1] = KI_KEY_NONE;
    c.pad[1][2] = KI_PAD_NONE;
    char text[KI_CONTROLS_FILE_BYTES];
    size_t n = ki_controls_format(&c, text, sizeof text);
    assert(n && n < sizeof text);
    assert(strstr(text, "1 key left 0\n1 pad left ls\n1 key right none\n"));
    assert(strstr(text, "2 key hk 150\n2 pad hk rt\n"));
    ki_controls_default(&read, defaultKeys);
    assert(ki_controls_parse(&read, text, n, KEYS));
    assert(!memcmp(&read, &c, sizeof c));
    char small[16];
    assert(ki_controls_format(&c, small, sizeof small) == 0);
}

static void bad_text_keeps_controls(void) {
    KiControls c, before;
    ki_controls_default(&c, defaultKeys);
    char good[KI_CONTROLS_FILE_BYTES];
    size_t n = ki_controls_format(&c, good, sizeof good);
    before = c;
    char text[KI_CONTROLS_FILE_BYTES + 64];

    static const struct {
        const char *find, *replace;
    } edits[] = {
        {"1 key lp 3\n", ""},                         /* missing */
        {"1 key lp 3\n", "1 key lp 3\n1 key lp 4\n"}, /* repeated */
        {"1 key lp 3\n", "1 key lp 999\n"},           /* past the host's keys */
        {"1 key lp 3\n", "1 key lp -1\n"},
        {"1 key lp 3\n", "1 key lp 3x\n"},
        {"1 pad lp x\n", "1 pad lp lb\n"}, /* the menu button */
        {"1 pad lp x\n", "3 pad lp x\n"},
        {"1 pad lp x\n", "1 pad jab x\n"},
        {"1 pad lp x\n", "1 pad lp x extra\n"},
    };

    for (unsigned i = 0; i < sizeof edits / sizeof *edits; ++i) {
        const char *at = strstr(good, edits[i].find);
        assert(at);
        size_t head = (size_t)(at - good), find = strlen(edits[i].find);
        int length =
            snprintf(text, sizeof text, "%.*s%s%s", (int)head, good, edits[i].replace, at + find);
        assert(length > 0);
        assert(!ki_controls_parse(&c, text, (size_t)length, KEYS));
        assert(!memcmp(&c, &before, sizeof c));
    }
    assert(!ki_controls_parse(&c, "", 0, KEYS));
    /* Windows line endings and a missing final newline still read. */
    size_t crlf = 0;
    for (size_t i = 0; i < n; ++i) {
        if (good[i] == '\n') {
            text[crlf++] = '\r';
        }
        text[crlf++] = good[i];
    }
    assert(ki_controls_parse(&c, text, crlf - 2, KEYS));
    assert(!memcmp(&c, &before, sizeof c));
}

int main(void) {
    defaults_follow_host_keys_and_the_old_pad_layout();
    a_used_input_swaps();
    restoring_a_player_leaves_no_shared_key();
    names();
    text_round_trips();
    bad_text_keeps_controls();
    puts("controls ok");
    return 0;
}
