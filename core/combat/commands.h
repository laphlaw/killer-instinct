/* Command recognition: matches the input history against a character's
 * arcade command tables and applies the command gate, without running the
 * action. Also read access to the permission tables. */

#ifndef KI_COMMANDS_H
#define KI_COMMANDS_H
#include <stdbool.h>
#include <stdint.h>

/* Inputs to the command selector, copied from the fighter. Combo bytes whose
 * meaning is unknown keep their arcade offsets as names. */
typedef struct {
    uint8_t character, flags;
    uint8_t hit_action;   /* arcade +0x1D */
    uint8_t action;       /* arcade +0x1E */
    uint8_t hits;         /* arcade +0x8D */
    uint8_t links;        /* arcade +0xB9 */
    uint8_t charge_count; /* arcade +0xBB */
    uint8_t state_dc;     /* meaning unknown */
    uint8_t second_bar;
    uint8_t danger; /* arcade +0xE4 */
    uint8_t finish; /* arcade +0x91 */
    uint16_t life_q8, danger_ticks;
    int32_t shadow_height_q8;
} KiCommandActor;

typedef struct {
    const uint32_t *history;         /* 256 held/rising words, absolute directions. */
    unsigned cursor, player, stance; /* next word; player0/1; stance0/1/2 */
    int facing;
    int32_t distance_q8;
    KiCommandActor self, opponent;
    uint16_t permission_mask, command_mask;
    uint16_t ultra_mode; /* arcade 0x9F12 */
    uint8_t gate, pending, pending_metadata;
    uint8_t selection_ff;       /* meaning unknown */
    uint8_t global_finish_625e; /* meaning unknown */
    unsigned pressed, released;
    unsigned fulgore_eye_laser_buffer; /* Previous samples to consider after the HK auto. */
    bool owned_projectile;
} KiCommandContext;

typedef struct {
    uint32_t candidate;
    int action; /* -1 for no dispatch; a candidate test keeps the final action. */
    unsigned metadata, release, error;
    bool matched; /* recognition can succeed while the gate queues/rejects it. */
} KiCommandResult;

enum {
    KI_COMMAND_OK,
    KI_COMMAND_BAD_CONTEXT,
    KI_COMMAND_BAD_PROGRAM,
    KI_COMMAND_BAD_TOKEN,
    KI_COMMAND_BAD_GATE
};

/* Port-only candidate ID outside the arcade command tables. Uses the Golf Swing
 * ender's permissions and action setup, with its own continuation. */
#define KI_COMMAND_EYEDOL_ULTRA UINT32_C(0x89000000)

/* Recognition against the arcade command tables. Selection also applies the
 * gate, pending, mask and +0xFF updates to the supplied view. It does not
 * start the action or advance history, physics, RNG, scripts or clocks. */
KiCommandResult ki_commands_select(KiCommandContext *);
/* Original 5C08 through return for a recognized press or empty table, without changing
 * the command state. Excludes the caller and action startup. Returns false
 * for unsupported paths, including projectile scans and port-only moves. */
bool ki_commands_press_cycles(const KiCommandContext *, unsigned *cycles);
/* 37C4 sends Eyedol through the table even with no attack edges. */
unsigned ki_commands_eyedol_idle_cycles(unsigned stance);
KiCommandResult ki_commands_test(const KiCommandContext *, uint32_t candidate);
/* Reads a byte of the arcade permission tables: the roots, pointer tables and
 * terminated lists. It decides nothing itself, and covers only the tables
 * the port knows, not every +0xA8 value. Unknown addresses and a NULL value
 * return false without writing. */
bool ki_commands_read_permission_byte(uint32_t address, uint8_t *value);
#endif
