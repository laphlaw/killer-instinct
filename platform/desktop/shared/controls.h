#pragma once
/* Desktop control assignments: each player's ten actions on a keyboard key and
 * a controller input, chosen by pressing them in Options > Configure Controls.
 * Menu keys, Start and Back keep their fixed jobs, and the left stick always
 * moves. In menus the bumpers turn the move list's pages; in a fight the left
 * bumper is unused. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Left, Right, Up, Down, LP, MP, HP, LK, MK, HK: action i is input bit (1 << i). */
enum { KI_CONTROL_ACTIONS = 10, KI_CONTROL_PLAYERS = 2 };

/* The controller inputs a player can assign, named for the Xbox layout that SDL
 * and the Game Controller framework both use for button positions. */
typedef enum {
    KI_PAD_A,
    KI_PAD_B,
    KI_PAD_X,
    KI_PAD_Y,
    KI_PAD_RB,
    KI_PAD_LT,
    KI_PAD_RT,
    KI_PAD_LS,
    KI_PAD_RS,
    KI_PAD_UP,
    KI_PAD_DOWN,
    KI_PAD_LEFT,
    KI_PAD_RIGHT,
    KI_PAD_INPUTS,
    KI_PAD_NONE = 255
} KiPadInput;

typedef enum { KI_PAD_STYLE_XBOX, KI_PAD_STYLE_PLAYSTATION, KI_PAD_STYLE_NINTENDO } KiPadStyle;

enum { KI_KEY_NONE = 0xffff };

typedef struct {
    uint16_t keys[KI_CONTROL_PLAYERS][KI_CONTROL_ACTIONS];
    uint8_t pad[KI_CONTROL_PLAYERS][KI_CONTROL_ACTIONS];
} KiControls;

/* Keys are the host's key codes, in action order per player. Restoring one
 * player moves any clashing key off the other player. */
void ki_controls_default_player(KiControls *, unsigned player,
                                const unsigned keys[KI_CONTROL_PLAYERS][KI_CONTROL_ACTIONS]);
void ki_controls_default(KiControls *, const unsigned keys[KI_CONTROL_PLAYERS][KI_CONTROL_ACTIONS]);

/* An input already in use moves to the action being changed, and that action's
 * old input goes to the other one. Both players share the keyboard, so a key
 * swaps across players; each player has their own controller. */
void ki_controls_assign_key(KiControls *, unsigned player, unsigned action, unsigned key);
void ki_controls_assign_pad(KiControls *, unsigned player, unsigned action, unsigned input);

/* Input bits from held keys (indexed by key code, key_count long) and held
 * controller inputs (bit (1 << KiPadInput)). */
unsigned ki_controls_keyboard(const KiControls *, unsigned player, const bool *keys,
                              unsigned key_count);
unsigned ki_controls_pad(const KiControls *, unsigned player, unsigned held);

const char *ki_control_action_name(unsigned action);
const char *ki_pad_input_name(KiPadStyle, unsigned input);

/* One line per assignment, such as "1 key lp 3" or "2 pad hk rt". Format returns
 * the length written, or 0 when it does not fit. Parse leaves the controls
 * unchanged unless every assignment is present once and every key is below
 * key_count. */
enum { KI_CONTROLS_FILE_BYTES = 1024 };

size_t ki_controls_format(const KiControls *, char *out, size_t capacity);
bool ki_controls_parse(KiControls *, const char *text, size_t size, unsigned key_count);

/* The window host provides these. */
void ki_desktop_host_default_keys(unsigned keys[KI_CONTROL_PLAYERS][KI_CONTROL_ACTIONS]);
const char *ki_desktop_host_key_name(unsigned key);
const char *ki_desktop_host_pad_name(unsigned player, unsigned input);
bool ki_desktop_host_read_controls(char *text, size_t capacity, size_t *size);
bool ki_desktop_host_write_controls(const char *text, size_t size);
