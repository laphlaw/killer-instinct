/* Fighter combat: the per-actor state the arcade keeps for scripts, guards,
 * commands, life and finishing moves; the tick phases that run motion,
 * scripts and contacts; and the raw entry points that run the recovered
 * arcade actor code step by step on arcade-format input. */

#ifndef KI_COMBAT_H
#define KI_COMBAT_H
#include "core/simulation/simulation.h"
#include "core/effects/effects.h"
#include "core/audio/sound.h"
#include "core/audio/character_sound_call.h"
#include "core/ai/cpu_ai.h"
#include "core/ai/cpu_ai_difficulty.h"
#include "core/simulation/animation.h"
#include "commands.h"

enum { KI_DEBUG_HURT, KI_DEBUG_ATTACK, KI_DEBUG_PUSH };

typedef struct {
    int x[4], y[4];
    unsigned count, player, kind, active;
} KiDebugPolygon;

typedef struct {
    uint32_t script;
    int timer_q8;
    unsigned action, group, frame, glow, flags, hurt;
    unsigned pending_attacks;
    unsigned command_gate; /* Original actor +0xa8; bit 0x40 survives reactions. */
    unsigned active, air, hit_life, hit_type, hit_connected, confirm_ticks, hits, age, error;
    int16_t hit_xy[8];
    unsigned reaction; /* 0 = normal action, otherwise arcade reaction index + 1 */
} KiCombatState;

typedef struct {
    unsigned life_q8, second_bar, received_hits, chain_hits, half_damage, danger;
    int16_t quarter_threshold;
    uint32_t rng;
    unsigned score, defeated, danger_ticks, last_input_mask;
} KiVitalState;

typedef struct {
    unsigned serial, attacker, victim, hit_type, damage_q8;
    int32_t x_q8, y_q8;
} KiHitEvent;

/* The arcade's integer polygon edge test, exposed for tests that compare it
 * with arcade RAM. */
int ki_combat_polygons_intersect(const int16_t a[8], const int16_t b[8]);

/* Each match owns its combat data. Callbacks are passed in per call and never
 * saved. The globals at the end of this header exist only for older test
 * tools. */
typedef struct {
    unsigned source, kind, ticks, held_source, selection, guard_class, active;
    uint32_t block_script;
    unsigned block_group;
    /* The defender's +0x27: whether the attacker's +0x98 was nonzero when
     * the threat was posted. It survives the word clear at +0x5C, so it is
     * not the attacker's current height. */
    uint8_t source_air; /* arcade +0x27 */
} KiGuardState;

/* Original actor +0x60/+0x62/+0x64. Edges accumulate during an action;
 * registering a branch does not discard presses received before its window. */
typedef struct {
    unsigned mask, pressed;
    uint32_t script;
} KiCancelState;

/* The arcade's input sampler and its 256-tick rings of absolute directions.
 * cursor is the next word slot; the arcade keeps the same offset in bytes at
 * 0x88087ae8. */
typedef struct {
    uint32_t samples[2][256];
    unsigned cursor, count;
    uint16_t held[2], pressed[2], released[2];
} KiCommandHistory;

typedef struct {
    uint8_t hit_action; /* arcade +0x1D */
    uint8_t action;     /* arcade +0x1E */
    uint8_t pending, pending_metadata;
    uint8_t selection_ff; /* meaning unknown */
    uint8_t received_metadata;
    uint8_t hits;         /* arcade +0x8D */
    uint8_t links;        /* arcade +0xB9 */
    uint8_t charge_count; /* arcade +0xBB */
    uint8_t state_dc;     /* meaning unknown */
    uint8_t attack;       /* arcade +0xC0 */
    uint8_t defense;      /* arcade +0xCC */
    /* Shield (absorb) eligibility and overflow response. */
    uint8_t absorb_enabled;  /* arcade +0xBA */
    uint8_t absorb_overflow; /* arcade +0xF5 */
    uint8_t resource_hidden; /* arcade +0x96 */
    uint8_t render_flags;    /* arcade +0x95: also read by script opcode 58. */
    uint8_t glow_phase; /* arcade +0x97: signed fade direction and gradient-table displacement. */
    uint8_t glow_override; /* arcade +0x8E write, stored as palette index + 1. */
    uint8_t previous_reaction;
    uint8_t combo;             /* arcade +0xB8 */
    uint8_t finish;            /* arcade +0x91 */
    uint8_t attack_class;      /* arcade +0x8A */
    uint8_t invulnerability;   /* arcade +0xA4: original collision protection countdown. */
    uint8_t ultra_score_ticks; /* arcade +0x26: 500 points per actor update. */
    uint8_t stun;              /* arcade +0x90 */
    uint8_t stun_cooldown;     /* arcade +0xDD */
    uint8_t best_combo;        /* arcade +0xE7 */
    uint32_t combo_score_base; /* arcade +0xFC, low 24 bits; +0xFF is selection_ff. */
    uint8_t priority;          /* arcade +0xAA */
    uint8_t attack_slot;       /* arcade +0xAC: one-based pool index, 0 = none. */
    uint8_t afterimage;        /* arcade +0xF9 */
    uint8_t body_clip_mode;    /* arcade +0xCE: positive picks a boundary, negative clears. */
    uint32_t body_clip;        /* arcade +0xC8/CA: left/right screen limits; right 0 = 320. */
    uint8_t orbit_count;       /* arcade +0xE0: Sabrewulf bats created. */
    uint16_t action_tick;      /* arcade +0xF6: when the action was chosen; wraps at 16 bits. */
    uint8_t body_palette;      /* arcade +0x8C */
    uint8_t morph_character;   /* arcade +0xBC */
    uint8_t morph_palette;     /* arcade +0xBD */
    uint8_t queued_action;     /* arcade +0xBF */
    /* +BC/BD save the arcade character ID and palette; +BF runs on the next
     * actor tick. */
} KiActorCommands;

typedef struct {
    uint8_t owner, credit, life, type, points[8];
} KiAttack;

/* Each fighter's own AI bytes, apart from the shared AI history and tables.
 * +0xD5's meaning is unknown, but the arcade clears it with +0xD4 as one
 * word. +0xD4 is the AI's history cursor, not the command-history cursor;
 * do not derive one from the other. */
typedef struct {
    uint8_t history_cursor; /* arcade +0xD4 */
    uint8_t reserved_d5;    /* meaning unknown */
    KiCpuAiHint hint;       /* +0xD6/D7/D8; D8 survives the contact code at 0x880094b0. */
} KiActorAiState;

typedef struct {
    uint32_t sector;
    uint16_t remaining;
    uint8_t first, rate, index;
} KiCinematicState;

typedef struct {
    uint8_t phase, player;
    int32_t x, dx, y, dy, z, dz, base, step;
} KiFinishingScene;

enum { KI_RESULT_ORDINARY, KI_RESULT_TIMEOUT, KI_RESULT_TIMEOUT_DRAW };

typedef struct {
    uint8_t type, owner, display, display_ticks, hold, hold2;
    uint8_t tint, tint_target, flash, flash_draw;
    uint16_t tint_mask, delay;
    uint8_t result_owner, result_ticks;
    KiCinematicState cinematic[2];
    KiFinishingScene scene;
    /* Shared per-character lookup slots; zero keeps the base bank. */
    uint8_t groups[KI_CHARACTER_COUNT][200];
} KiFinishingState;

enum {
    KI_BUG_FIX_TJ_ULTRA_RIPTOR = 1u << 0,
    KI_BUG_FIX_THUNDER_JUGGLE_JAGO = 1u << 1,
    KI_BUG_FIX_FULGORE_EYE_LASER = 1u << 2,
    KI_BUG_FIX_EYEDOL_HEADBUTT = 1u << 3,
    KI_BUG_FIX_DEMO_SOUNDS = 1u << 4,
    KI_BUG_FIX_MASK = KI_BUG_FIX_TJ_ULTRA_RIPTOR | KI_BUG_FIX_THUNDER_JUGGLE_JAGO |
                      KI_BUG_FIX_FULGORE_EYE_LASER | KI_BUG_FIX_EYEDOL_HEADBUTT |
                      KI_BUG_FIX_DEMO_SOUNDS
};

typedef struct {
    KiAttack attacks[32];      /* arcade 0x88089a48; allocated first-free. */
    unsigned last_attack_slot; /* arcade 0x88089f28, one-based. */
    KiCommandHistory input;
    KiActorCommands commands[2];
    KiGuardState guards[2];
    KiCancelState cancels[2];
    KiCombatState players[2];
    KiVitalState vitals[2];
    KiHitEvent hit_event;
    KiAnnouncerState announcer;
    KiFinishingState finishing;
    unsigned round_ticks, round_loser, pending_freeze, freeze_ticks;
    uint8_t breaker_force, breaker_notice; /* Original88574/8577. */
    unsigned finish_committed;             /* Raw original8520 byte in existing U wire:0..255. */
    /* A CPU Eyedol's defeat: ticks since it began, its slot, and 1 when it sinks into the floor. */
    uint16_t boss_death_ticks; /* arcade 0x9F2C */
    uint8_t boss_death_player; /* arcade 0x9F2E */
    uint8_t boss_death_kind;   /* arcade 0x9F2F */
    uint8_t cpu_mask; /* Player bits for original actor+3 != 0; host ownership, not AI policy. */
    bool easy_combo_breakers; /* Original 0x8808625c. */
    uint8_t bug_fixes;
    uint8_t cpu_breaker_frequency;
    uint8_t cpu_breaker_delay[2]; /* 0 before first eligible check, 1 when ready. */
    KiActorAiState ai_actors[2];
    /* arcade 0x8521: a snapshot of the victim's +0xE4, stored by the contact
     * code at 0x88009df4 and by expiry at 0x88003258. */
    uint8_t danger_lock; /* arcade 0x8521 */
    /* arcade 0x6229: set to 111 at 0x88006e54, next to the round store at
     * 0x88006e50 that 0x84F8 guards. Cleared by round setup at 0x8800e700
     * (done here when the match is built) and at 0x8800225c. It does not
     * count down. The input selector at 0x88002944 reads it before 0x622A. */
    uint8_t round_6229; /* meaning unknown */
    /* Actor +0x9E, separate from the game's animation and recovery timers.
     * When not frozen, 0x88002bf0 counts it down; landing at 0x88003308 sets
     * it to 20. */
    uint16_t floor_refresh[2]; /* arcade +0x9E */
    /* Actor +0x46: when not frozen, 0x88002ca4 counts it down. A blocked or
     * absorbed hit sets it to 12 (0x8800967c). While nonzero, 0x88003338
     * ignores Up. */
    uint8_t jump_gate[2]; /* arcade +0x46 */
    /* Actor +0xF4: counted down at 0x88002cb8, set to 10 for danger at
     * 0x88003150, cleared by finishing opcodes 73/74 on the opponent, and
     * written by generic byte stores. Collision code that reads it is not
     * modelled. It is not +0xA4, +0xA5 or +0x91. */
    uint8_t reaction_ticks[2]; /* arcade +0xF4 */
    uint8_t downed_priority; /* 84F6, zero or 0x80 | slot, between reaction and opcode 22. */
    /* The fighter's base rate (+0x4C/4E) and base group (+0x1C), separate
     * from the current rate (+0x40/42) and the drawn group (+0x34). Zero
     * means not set, not a default rate. */
    uint32_t base_rate[2];  /* arcade +0x4C */
    uint8_t base_group[2];  /* arcade +0x1C */
    uint8_t result_mode;    /* arcade 0x89F20; fits in what was padding. */
    uint8_t defeat_retries; /* arcade 0x88088501, shared. */
} KiCombatRuntime;

/* Inputs to the working-input selector, 0x88002880..02990. Each field has its
 * arcade width; its bit in present says the caller supplied it, and nothing
 * is defaulted (ki_game_working_input_gates fills them from KiGame). The
 * selector reads them in arcade branch order. The arcade also loads 0x8524
 * at 0x88002928 but never uses it, so it has no field. */
typedef enum {
    KI_WORKING_GATE_FINISHING_TYPE,   /* LBU889f10. */
    KI_WORKING_GATE_MATCH_CLOCK,      /* LW8884f8. */
    KI_WORKING_GATE_LIFE,             /* LHU actor+54. */
    KI_WORKING_GATE_DANGER,           /* LBU actor+E4. */
    KI_WORKING_GATE_BOSS_DEATH_TICKS, /* LHU889f2c. */
    KI_WORKING_GATE_DISTANCE,         /* LW8808061f4, signed compares. */
    KI_WORKING_GATE_FINISH_COMMITTED, /* LBU888520. */
    KI_WORKING_GATE_RESULT_TICKS,     /* LBU888523. */
    KI_WORKING_GATE_ROUND_TICKS,      /* LBU880806228. */
    KI_WORKING_GATE_COUNTER_6229,     /* LBU880806229. */
    KI_WORKING_GATE_ROUND_LOSER,      /* LBU88080622a, compared with slot gp. */
    KI_WORKING_GATE_FACING,           /* LB actor+24. */
    KI_WORKING_GATE_COUNT
} KiWorkingGateField;

typedef struct {
    uint32_t present;          /* 1u << KiWorkingGateField. */
    uint8_t finishing_type;    /* arcade 0x9F10 */
    uint8_t danger;            /* arcade +0xE4 */
    uint8_t finish_committed;  /* arcade 0x8520 */
    uint8_t result_ticks;      /* arcade 0x8523 */
    uint8_t round_ticks;       /* arcade 0x6228 */
    uint8_t counter_6229;      /* meaning unknown */
    uint8_t round_loser;       /* arcade 0x622A */
    int8_t facing;             /* arcade +0x24 */
    uint16_t life;             /* arcade +0x54 */
    uint16_t boss_death_ticks; /* arcade 0x9F2C */
    uint32_t match_clock;      /* arcade 0x84F8 */
    int32_t distance;          /* arcade 0x61F4 */
} KiWorkingInputGates;

typedef struct {
    KiCpuAiHints *shared;
    KiCpuAiRandom random;
    void *random_context;
    /* arcade 0x8522: 8 + the defeated player's slot once the round result starts, else 0.
     * Hint actions are skipped while it is nonzero. */
    uint8_t result_owner;
    /* The hint routines and data reader, passed in so that combat does not
     * link against the AI engine or its data banks. */
    bool (*action)(KiCpuAiHints *, KiCpuAiHint *, uint8_t, uint8_t, uint8_t, KiCpuAiRandom, void *);
    KiCpuAiHintOpcode60Result (*opcode60)(KiCpuAiHints *, KiCpuAiHint *, uint32_t,
                                          KiCpuAiHintReadByte, void *, KiCpuAiRandom, void *);
    KiCpuAiHintReadByte read_byte;
    void *read_context;
    /* Setting any checked member selects the checked set, which must then be
     * complete; there is no fallback to the unchecked members. Never saved. */
    KiCpuAiRandomChecked random_checked;
    KiCpuAiHintResult (*action_checked)(KiCpuAiHints *, KiCpuAiHint *, uint8_t, uint8_t, uint8_t,
                                        KiCpuAiRandomChecked, void *);
    KiCpuAiHintOpcode60Result (*opcode60_checked)(KiCpuAiHints *, KiCpuAiHint *, uint32_t,
                                                  KiCpuAiHintReadByte, void *, KiCpuAiRandomChecked,
                                                  void *);
    /* Live Arcade shares the unchecked draw stream with the actor tail.
     * Two +E1 bytes, owned and saved by the driver. */
    uint8_t *trail_ticks;
    void (*reaction)(KiCpuAiHintActor[2], unsigned, uint8_t, uint8_t, KiCpuAiRandom, void *);
    uint8_t effective_level, mode_625e;
} KiCombatAiHintHooks;

static inline bool ki_combat_ai_hints_checked(const KiCombatAiHintHooks *ai) {
    return ai && (ai->random_checked || ai->action_checked || ai->opcode60_checked);
}

/* True when the hooks are usable. Unchecked hooks need only random and action
 * unless the script interpreter runs (need_vm). Checked hooks always need the
 * checked RNG, both checked routines and the reader. */
static inline bool ki_combat_ai_hints_ready(const KiCombatAiHintHooks *ai, bool need_vm) {
    if (!ai || !ai->shared) {
        return false;
    }
    if (ki_combat_ai_hints_checked(ai)) {
        return ai->random_checked && ai->action_checked && ai->opcode60_checked && ai->read_byte;
    }
    return ai->random && ai->action && (!need_vm || (ai->opcode60 && ai->read_byte));
}

/* Result of a raw script run, for diagnostics; never saved. RETURNED does not
 * mean every read matched the arcade: reads_qualified is false once a read
 * went through the older generic reader. LATCHED keeps the error PC but not
 * an earlier failed data address. HANDOFF names where control goes next;
 * local_cursor is the local cursor, not the stored +0x20 script. */
typedef enum {
    KI_COMBAT_VM_UNRUN,
    KI_COMBAT_VM_RETURNED,
    KI_COMBAT_VM_STOPPED,
    KI_COMBAT_VM_LATCHED,
    KI_COMBAT_VM_HANDOFF
} KiCombatVmStatus;

typedef struct {
    KiCombatVmStatus status;
    uint32_t source_address, read_address, local_cursor, stored_script;
    bool reads_qualified;
} KiCombatVmResult;

typedef struct KiCombatRawActorHooks KiCombatRawActorHooks;

typedef struct {
    void *context;
    void (*hit)(void *, const KiSimulation *, unsigned, unsigned, const uint8_t *, bool,
                const KiFighter *);
    void (*motion)(void *, KiSimulation *);
    void (*order)(void *, unsigned, unsigned);
    unsigned (*idle_entry)(void *, unsigned, const KiFighter *);
    /* Per-tick slot bits for a script clear that also invalidates idle animation. */
    unsigned *clear_idle;
    KiEffectsState *effects;
    const uint8_t *effect_bank;
    KiSoundSink sound;
    void *sound_context;
    void (*ambient)(void *, KiSimulation *, unsigned);
    void (*afterimage)(void *, const KiSimulation *, unsigned);
    /* Optional: the four bytes at arcade 0x9F10..13, for this call only
     * (KiGame.cpu_ai_state.reserved[8..11]). Opcode 73 writes byte 0 and 75 reads it.
     * Opcode 74 and actor expiry read the little-endian halfword at byte 2. NULL
     * keeps combat's own copies. */
    uint8_t *finishing_locks;
    /* Opcode 73 also stores the victim ID at 0x9F18, the first byte
     * of the strategy selector. Borrow this byte only for this step. */
    uint8_t *finishing_victim;
    /* Four bytes at 7B78. The low byte doubles as the AI selection latch. */
    uint8_t *contact_attacker;
    /* Four borrowed selector bytes at 9F30, written on every hit. */
    uint8_t *fall_victim;
    /* Two bytes at 9F24. Contact reuses the AI's delayed input byte. */
    uint8_t *contact_response;
    /* Optional match clock at arcade 0x84F8. The helper shared by opcodes 73
     * and 74 turns zero into one; actor timers read the whole word. NULL skips
     * that timer check. */
    uint32_t *match_clock; /* arcade 0x84F8 */
    /* Optional, for ki_game_step_raw only: the working-input selector at
     * 0x88002880. working_gates gives the selector inputs for a player at its
     * actor entry; working_input14 is the 14-byte output at 0x88087280 that
     * the selector may change. With both NULL, the older history handling is
     * used. */
    KiWorkingInputGates (*working_gates)(void *, unsigned player);
    uint8_t *working_input14;
    /* Optional hint producers, for this call only; they need the shared
     * tables and the shared RNG. NULL skips the producers. Only the arcade AI
     * mode supplies them. */
    const KiCombatAiHintHooks *ai_hints;
    /* Optional: run the recovered arcade actor code for selected slots after
     * vertical motion. NULL keeps the game's own order. For this call only. */
    KiCombatRawActorHooks *raw_actors;
    /* Reads arcade byte 0x625C. The raw script interpreter reads it at
     * 0x880075a8, only for opcode 57 with a nonzero operand. NULL or false
     * stops before the mask, gate and PC stores. The older interpreter never
     * reads it. The game does not keep this byte. */
    bool (*read_625c)(void *, uint8_t *); /* meaning unknown */
    void *read_625c_context;
    /* Reads logical byte 0x49 for script opcode 0 at 0x8800669c. This is a
     * logical (TLB-mapped) address, not a main RAM offset or a fixed value.
     * NULL or false stops before the result and metadata holds and the +0xA5
     * cleanup. */
    bool (*read_logical49)(void *, uint8_t *);
    void *read_logical49_context;
    /* Reads the low byte of +0x34 for slot 0 or 1 when the script reaches
     * 0x880075d4. This is a different moment from the AI's read at EFC4, and
     * the game has no field known to match it, so the caller supplies it.
     * It must not change anything and is never saved. NULL or false stops
     * after local+8, before the alignment, target and guard stores. */
    bool (*read_vm_group34)(void *, unsigned, uint8_t *);
    void *vm_group34_context;
    const KiCombatSoundCalls *sound_calls; /* Optional; raw interpreter only. */
    void (*projectile_trail)(void *, const KiEffect *, int dx, int dz);
    void (*projectile_ground_burst)(void *, const KiEffect *, int dx, int dz);
} KiCombatHooks;

/* Runs a projectile's deferred setup and the round check at 0x8800464c, before
 * impacts are drawn. Calling it twice in one actor update is harmless; tick
 * calls it too, for callers that skip it. */
void ki_combat_projectile_prepare(KiCombatRuntime *, KiEffectsState *, const KiSimulation *,
                                  unsigned);
void ki_combat_projectile_tick(KiCombatRuntime *, const KiCombatHooks *, KiEffectsState *,
                               KiSimulation *, unsigned);
unsigned ki_combat_action_count(unsigned character);
/* BF may retain a strategy operand across a copy. saved_id is the original
 * ID in BC, zero outside a copy. Only the raw queued path permits this. */
bool ki_combat_queued_action_valid(unsigned character, unsigned action, unsigned saved_id);
unsigned ki_combat_default_palette(unsigned character);
void ki_combat_orbit_bootstrap(KiCombatRuntime *, KiEffectsState *, KiSimulation *);
void ki_combat_orbit_reset_for_ready(KiCombatRuntime *, KiEffectsState *);
void ki_combat_reset_state(KiCombatRuntime *);
bool ki_combat_threat_crouch(const KiCombatRuntime *, const KiSimulation *, const KiEffectsState *,
                             unsigned defender);
/* 0x8800e568..e590: sets both fighters' animation rates for a bout. Reads the
 * byte at 0x625D once, before any rate is stored. Facing (0x8800e560) and
 * health (0x8800e594 on) are left to the caller. */
typedef bool (*KiCombatRead625D)(void *, uint8_t *);

typedef enum {
    KI_COMBAT_PAIR_RATES_COMPLETE,
    KI_COMBAT_PAIR_RATES_MISSING_625D,
    KI_COMBAT_PAIR_RATES_BAD_CONTEXT
} KiCombatPairRatesStatus;

typedef struct {
    KiCombatPairRatesStatus status;
    uint32_t source_address, next_source_pc, rate_word;
} KiCombatPairRatesResult;

KiCombatPairRatesResult ki_combat_pair_rates_initialize_checked(KiCombatRuntime *, KiSimulation *,
                                                                KiCombatRead625D, void *);

/* Inputs for ki_combat_idle_enter_raw_state at 0x880066f8.
 * base_rate_4c_available says whether +0x4C is known; zero is a valid rate.
 * Other fields must already fit their arcade byte or halfword widths. The
 * reader and RNG may change only their own state. */
typedef struct {
    bool base_rate_4c_available;
    KiCpuAiRandomChecked random;
    void *random_context;
    KiAnimationIdleRead read;
    void *read_context;
} KiCombatIdleContext;

typedef enum {
    KI_COMBAT_IDLE_SELECTED,
    KI_COMBAT_IDLE_BAD_CONTEXT,
    KI_COMBAT_IDLE_STOPPED,
    KI_COMBAT_IDLE_UNSUPPORTED_OWNER,
    KI_COMBAT_IDLE_MISSING_BASE_RATE,
    KI_COMBAT_IDLE_UNSUPPORTED_RANDOM,
    KI_COMBAT_IDLE_UNSUPPORTED_DATA
} KiCombatIdleStatus;

typedef struct {
    KiCombatIdleStatus status;
    uint32_t source_address;
    KiAnimationIdleSelection selection; /* Local cursor and index, not the stored +0x20. */
} KiCombatIdleResult;

/* 0x880066f8..067a8: the cleanup on returning to idle, then one idle pose
 * selection. +0x20, frame +0x14, timer +0x18 and other fields are kept.
 * The SB at 0x880066fc updates the signed 16-bit gravity; a gravity or
 * velocity the game cannot hold stops at that store. An unknown +0x4C stops
 * at 0x8800670c, after gravity and masks. A later failure keeps the cleanup
 * and rate writes and records its arcade PC; the actor then stays stopped
 * until a new action or reset. On success it clears +0x1C and +0x34 and
 * returns 0x880067a8, without reading the chosen frame or storing +0x20.
 * The caller handles the +0xA5 and entry holds, the script, pose and physics.
 * Not yet called by the game. */
KiCombatIdleResult ki_combat_idle_enter_raw_state(KiCombatRuntime *, KiSimulation *, unsigned,
                                                  const KiCombatIdleContext *);

/* 0x88000918: store one tick of raw input in the history rings. input14 is
 * the arcade's 14-byte little-endian input block (not KiInput), separate
 * from the history. Both 32-bit words and the release halfwords at bytes 8
 * and 12 are kept raw. Both slots are stored at the current cursor, which
 * then advances once; count, capped at 256, is the port's own bookkeeping.
 * Nothing is derived, gated or run. cursor must be below 256. */
void ki_combat_history_publish_raw(KiCommandHistory *history, const uint8_t input14[14]);

/* The working input around a player's actor update, after history storage.
 * input14 must not overlap history; player is 0 or 1. Begin always saves
 * the player's 32-bit word and returns it (the arcade keeps it at 0x851C).
 * The caller decides whether to replace it and whether the normal exit runs.
 * Replacing with zero also clears what the arcade's SW at +8 covers: bytes
 * 8..11 for player 0, 12..13 for player 1; bytes 14/15 are not touched. A
 * nonzero replacement keeps the release bytes. Restore puts back the word
 * and the working held and pressed values; the caller skips it when the
 * actor exits frozen, as the arcade does. The rings, cursor, motion and
 * gates are not changed. Use begin and restore as a pair, one actor at a
 * time. */
uint32_t ki_combat_input_begin_raw(KiCommandHistory *history, uint8_t input14[14], unsigned player,
                                   bool replace, uint32_t replacement_word);
void ki_combat_input_restore_raw(KiCommandHistory *history, uint8_t input14[14], unsigned player,
                                 uint32_t saved_word);

typedef enum {
    KI_WORKING_KEEP,    /* Branch to 02994 without the SW at +0. */
    KI_WORKING_REPLACE, /* 0298c stores the word; 02990 also clears +8 if zero. */
    KI_WORKING_MISSING  /* A reached read had no supplied value; no decision. */
} KiWorkingDisposition;

typedef struct {
    KiWorkingDisposition disposition;
    uint32_t replacement_word;  /* 0, 0x100 or 0x200 when replacing. */
    uint32_t decision_address;  /* Arcade branch or store that decided it. */
    KiWorkingGateField missing; /* Valid only for KI_WORKING_MISSING. */
    unsigned read_count;        /* Reads before the decision, in arcade order. */
    KiWorkingGateField reads[12];
} KiWorkingInputSelection;

/* 0x88002880..02990: decide the working input for slot 0 or 1. Writes
 * nothing. */
KiWorkingInputSelection ki_combat_input_select_raw(const KiWorkingInputGates *gates,
                                                   unsigned player);

/* The same begin and restore as a token that tracks the steps in order.
 * Admit runs 0x88002870..02990: save, select, replace; on MISSING it writes
 * nothing. The caller then runs 0x88002994..029f8 (low-life sound, actor
 * +0xDB) and 0x88002a24..02a68 (the +0x97 fade). freeze_gate is the LBU of
 * 0x7AEC at 0x88002a70: nonzero ends at 0x880021c8 without restoring; zero
 * lets the actor body run. exit_normal is the restore at 0x88002088 (slot
 * below 2). The arcade has other exits, which are not modelled; drop the
 * token without restoring only where the arcade would. */
typedef enum {
    KI_WORKING_PHASE_NONE,
    KI_WORKING_PHASE_ADMITTED, /* Before 02994, 02a24 and the 02a70 check. */
    KI_WORKING_PHASE_BODY,     /* Freeze byte was zero; actor body may run. */
    KI_WORKING_PHASE_FROZEN,   /* 02a74 to021c8; restore skipped. */
    KI_WORKING_PHASE_RESTORED  /* 02098..0209c restored. */
} KiWorkingPhase;

typedef struct {
    KiWorkingPhase phase;
    unsigned player;
    uint32_t saved_word; /* The saved word (arcade 0x851C). */
    KiWorkingInputSelection selection;
} KiWorkingInputToken;

KiWorkingInputToken ki_combat_input_admit_raw(KiCommandHistory *history, uint8_t input14[14],
                                              unsigned player, const KiWorkingInputGates *gates);
KiWorkingPhase ki_combat_input_freeze_gate_raw(KiWorkingInputToken *token,
                                               uint8_t freeze /* arcade 0x7AEC */);
void ki_combat_input_exit_normal_raw(KiCommandHistory *history, uint8_t input14[14],
                                     KiWorkingInputToken *token);
/* Command matching (0x88003814) and dispatch (0x88003838) for a player in
 * stance 0, 1 or 2. Jump, guard, cancel, landing and the working input must
 * already have run, and the history and working input must be as they are
 * at this point; nothing is sampled, advanced or restored here. Actor +0x2C
 * is used even when the fighter is inactive. ultra_mode and finish_625e are
 * the arcade values at this point; KiGame callers pass reserved[10..11] for
 * 0x9F12. frame_clock is the arcade frame clock, constant during the call;
 * it is not simulation.tick. hooks->effects is needed for the projectile
 * check at +0xEC. Both character IDs and the facing (+1/-1) must be valid.
 * A match updates the permission, pending and +0xFF fields and starts the
 * action, including the opponent's metadata. The result says what was
 * recognized, queued or failed. Hint and RNG effects of the dispatcher are
 * not all modelled. */
KiCommandResult ki_combat_select_command_raw_state(KiCombatRuntime *, const KiCombatHooks *,
                                                   KiSimulation *, unsigned player, unsigned stance,
                                                   uint16_t ultra_mode /* arcade 0x9F12 */,
                                                   uint8_t finish_625e /* meaning unknown */,
                                                   uint16_t frame_clock /* arcade 0x726C */);

typedef enum {
    KI_RAW_DIRECT_BAD_CONTEXT,
    KI_RAW_DIRECT_EMPTY,
    KI_RAW_DIRECT_DISPATCHED,
    KI_RAW_DIRECT_UNSUPPORTED_ACTION,
    KI_RAW_DIRECT_UNSUPPORTED_RANDOM,
    KI_RAW_DIRECT_STOPPED
} KiRawDirectStatus;

typedef struct {
    KiRawDirectStatus status;
    uint8_t action;          /* The +0xBF action this call consumed, or 0. */
    uint32_t source_address; /* Where it continues, or the first read it could not do. */
} KiRawDirectResult;

/* 0x88003554: start the action queued in +0xBF (by the AI, for example).
 * The caller has already run the earlier branches, landing, the working
 * input and the freeze check. With +0xBF zero it reaches 0x88003568 and
 * writes nothing. Otherwise it clears +0xBF once, then inserts the actor in
 * draw order (0x88003838/063ec) and sets up the action; +0xF6 receives
 * frame_clock after setup. It returns before the fighter script runs at
 * 0x8800384c, leaving movement, the +0x3A byte and the opponent's +0x47
 * as they are (a queued action skips the matcher). The arcade does not
 * recheck 0x9F12, 0x625E, 0x6228, the CPU flag or permissions here; those
 * were checked when the action was queued.
 * Needs a valid slot, character and facing, the draw-order callback and
 * the hint and RNG hooks (0x8522 is in ai_hints); without them it returns
 * before any write. An action with no descriptor stops at 0x88006430, after
 * the +0xBF, draw-order, +0x1E and +0x88 writes; this is the port's limit,
 * not an arcade check. The stop is recorded as the actor's error. */
KiRawDirectResult ki_combat_consume_direct_raw_state(KiCombatRuntime *, const KiCombatHooks *,
                                                     KiSimulation *, unsigned player,
                                                     uint16_t frame_clock /* arcade 0x726C */);

typedef enum {
    KI_RAW_ACTOR_UNRUN,
    KI_RAW_ACTOR_COMPLETE,
    KI_RAW_ACTOR_UNSUPPORTED
} KiRawActorPhaseStatus;

typedef struct {
    KiRawActorPhaseStatus status;
    uint32_t source_address, vm_error;
    unsigned vm_calls;
    bool landed;
    KiRawDirectResult direct;
    KiCombatVmResult vm; /* Last script run in this call; UNRUN when vm_calls is 0. */
} KiRawActorPhaseResult;

typedef enum { KI_RAW_GEOMETRY_LEGACY, KI_RAW_GEOMETRY_PREPARED } KiRawActorGeometry;

struct KiCombatRawActorHooks {
    unsigned slots; /* Bits 0/1 pick the actors to run; others use the game's path. */
    /* Optional shared draws for idle selection, ambient effects and contact. */
    KiCpuAiRandom actor_random;
    void *actor_random_context;
    /* 09744 samples Count separately from the shared RNG. */
    const KiCpuAiDifficultyState *damage_difficulty;
    uint32_t (*damage_count)(void *, unsigned victim, unsigned range);
    void *damage_context;
    unsigned ready_walk_slots; /* Hold the opening walk while recording the raw input. */
    /* arcade 0x726C: the frame clock, supplied by the caller and constant for
     * the call. Do not compute it from simulation.tick (such as tick + 222). */
    uint16_t frame_clock;
    /* Retained 61F4 from the pre-decision 0854 calculation, when available. */
    const int32_t *working_distance;
    bool stamp_actions; /* Also supply 3844 to ordinary actors in an Arcade bout. */
    KiProjectedOpening opening;
    bool original_cancels;            /* 033E0 has no timeout for a sustained approach. */
    KiRawActorPhaseResult results[2]; /* Diagnostics for this call; not game state. */
    /* Reads 0x625C for the script at 0x880075a8; KiGame passes it on. NULL
     * or false stops the script there. */
    bool (*read_625c)(void *, uint8_t *); /* meaning unknown */
    void *read_625c_context;
    /* Reads logical byte 0x49 for script opcode 0 at 0x8800669c. This is a
     * logical (TLB-mapped) address, not a main RAM offset or a fixed value.
     * NULL or false stops before the result and metadata holds and the +0xA5
     * cleanup. */
    bool (*read_logical49)(void *, uint8_t *);
    void *read_logical49_context;
    /* Reads the low byte of +0x34 for slot 0 or 1 when the script reaches
     * 0x880075d4. This is a different moment from the AI's read at EFC4, and
     * the game has no field known to match it, so the caller supplies it.
     * It must not change anything and is never saved. NULL or false stops
     * after local+8, before the alignment, target and guard stores. */
    bool (*read_vm_group34)(void *, unsigned, uint8_t *);
    void *vm_group34_context;
    /* For the whole call; each member is checked when a sound opcode needs it.
     * NULL keeps the interpreter's older sound handling. */
    const KiCombatSoundCalls *sound_calls;
    /* PREPARED means the distance (0x61F4) and axes (0x7B4C/7B50) were
     * already stored before the actors ran, and stay the same for both
     * actors. Set per call. */
    KiRawActorGeometry geometry;
    const KiActorWorkHooks *work;
    const struct KiCombatWorkHooks *combat_work;
};

/* The arcade actor code after physics, 0x880032e8..03850, for one fighter.
 * On the ground on stage 0 or 3 it sets +0x9E to 20 before the round, held
 * Up and +0x50 checks; with Up held, the read of +0x46 stops at 0x88003338
 * when the game does not know it. A nonzero (signed) +0x98 skips the floor
 * refresh. The branches taken on a negative +0x60, a registered +0x64, or
 * on +0xB0 or group 16 are not modelled; they stop with their arcade
 * address instead of falling back to the game's own input or guard code.
 * Otherwise 0x880034f0 decides landing from +0x2E bit 0 and the signed
 * +0x98 and +0x10. The SH of 2 comes before the attack clear, the landing
 * setup (+0x60, +0x18, +0xB0) and the script at 0x8800354c. Then the
 * queued +0xBF action is started through the shared dispatcher; a nonzero
 * +0xBF runs the script at 0x8800384c even if the landing script already
 * ran. With +0xBF zero, an expired round or quiet input continues through
 * the +0x5F and +0x5C writes. Threat, finishing, pending, matcher and crouch
 * paths stop when reached. Earlier motion and the tail from 0x88003904 on
 * are up to the caller. A script error keeps earlier writes.
 * The caller supplies shadow_height_q8 after physics, a constant frame
 * clock, a valid slot, character and facing, and the hint and draw-order
 * hooks. */
KiRawActorPhaseResult ki_combat_actor_phase_raw_state(KiCombatRuntime *, const KiCombatHooks *,
                                                      KiSimulation *, unsigned player,
                                                      const KiInput *,
                                                      uint16_t frame_clock /* arcade 0x726C */);
/* ki_combat_simulate_state, running the selected actors through the raw actor
 * code from the simulation hook. False stops before the after-hook,
 * finalization and the next actor; work already done remains. With
 * hooks->raw_actors NULL this is the ordinary path. */
bool ki_combat_simulate_state_raw_actors(KiCombatRuntime *, const KiCombatHooks *, KiSimulation *,
                                         const KiInput[2]);

typedef enum {
    KI_RAW_MOTION_BAD_CONTEXT,
    KI_RAW_MOTION_NO_JUMP,
    KI_RAW_MOTION_JUMP_STARTED,
    KI_RAW_MOTION_WALK_DONE,
    KI_RAW_MOTION_MISSING_FRAME,
    KI_RAW_MOTION_CROUCH_CONTINUE,
    KI_RAW_MOTION_UNSUPPORTED_RANDOM,
    KI_RAW_MOTION_STOPPED
} KiRawMotionStatus;

typedef struct {
    KiRawMotionStatus status;
    uint32_t missing_frame; /* Frame address that failed, or the failed draw's PC; else 0. */
} KiRawMotionResult;

/* Sabrewulf's raw jump and walk. Jump needs stage 0; walk takes stage 0 or 3.
 * Both read the working held input, not KiInput, and neither touches the
 * history nor runs a script.
 * Jump starts at 0x8800330c, after the ground, floor and +0x9E checks;
 * round_ticks (0x6228) and jump_gate (+0x46) are the arcade's values at
 * that point. It uses the raw life (+0x54), +0x50 and the wrapped +0x68
 * order, starts action 12 directly at 0x880063fc (no draw-order insertion,
 * no +0xF6), then sets the +0x3F masks and the +0x74/78 axes, stopping at
 * 0x880033e0.
 * Walk starts at 0x880039b4, after the flag and draw-order branches; flags 2
 * and 4 are not valid here. It refreshes the axes and updates the signed
 * phase, rate, world position and walking pose, without clipping, animation,
 * script or the RNG at the end. Crouch 1 returns the 0x88003d74 continuation
 * without running it. A frame read outside the bank stops at 0x88003ba4
 * after the stores before it; missing_frame is the arcade address.
 * push_notice holds only byte +0x3A and walking frame only byte +0x14; their
 * upper bits are the game's own, and +0x3B and +0x15 are not modelled.
 * On stage 3, walk uses Mountain Temple's flat coordinates, which match
 * the arcade; the axis code and callers on that stage are not checked.
 * Other characters or stages, bad facing and NULL pointers fail before any
 * write. */
KiRawMotionResult ki_combat_jump_raw_state(KiCombatRuntime *, KiSimulation *, unsigned player,
                                           uint8_t round_ticks /* arcade 0x6228 */,
                                           uint8_t jump_gate /* arcade +0x46 */);
/* Sabrewulf's jump on stage 0 or 3 with the action hint hooks (shared,
 * random, action); the direct start at 0x880063fc runs before the +0x3F
 * masks and axes are stored. A jump can complete only for player 0: for
 * player 1 the arcade reads 0x8808be68 at 0x8800335c, which the game does not
 * hold. Player 1's earlier checks can still return NO_JUMP before that read.
 * No draw-order insertion, script or +0xF6 store. Without hooks use
 * ki_combat_jump_raw_state, stage 0 only. */
KiRawMotionResult ki_combat_jump_raw_hooks_state(KiCombatRuntime *, const KiCombatHooks *,
                                                 KiSimulation *, unsigned player,
                                                 uint8_t round_ticks /* arcade 0x6228 */,
                                                 uint8_t jump_gate /* arcade +0x46 */);
KiRawMotionResult ki_combat_walk_raw_state(KiCombatRuntime *, KiSimulation *, unsigned player);
void ki_combat_prepare_state(KiCombatRuntime *, const KiCombatHooks *, KiSimulation *,
                             const KiInput[2]);
/* ki_combat_prepare_state with raw arcade input: stores the 14 bytes at
 * 0x88087280 (two held | pressed<<16 words, release halfwords at 8 and 12)
 * as they are, through ki_combat_history_publish_raw, then does the rest
 * the same way. input14 must not overlap the history. */
void ki_combat_prepare_state_raw(KiCombatRuntime *, const KiCombatHooks *, KiSimulation *,
                                 const uint8_t input14[14]);
void ki_combat_simulate_state(KiCombatRuntime *, const KiCombatHooks *, KiSimulation *,
                              const KiInput[2]);
/* Three phases: prepare, simulate (ordered motion/scripts), then tick (resolve).
 * Preserve actor ordering and resolve contacts after motion is finalized. */
void ki_combat_tick_state(KiCombatRuntime *, const KiCombatHooks *, KiSimulation *,
                          const KiInput[2]);
/* Counts down the HUD byte at 0x6228, once per tick after the actors and
 * before the match clock, during freeze too. Only that byte; the rest of
 * the READY and HUD logic is elsewhere. */
void ki_combat_round_tick_state(KiCombatRuntime *);
/* winner 0/1 is the winning player; 2 selects the timeout draw. */
bool ki_combat_begin_timeout(KiCombatRuntime *, const KiSimulation *, unsigned winner, KiSoundSink,
                             void *);
/* Stage-fall presentation on stages with a fall, advanced once per tick after
 * the HUD clocks. */
void ki_combat_stage_fall_tick(KiCombatRuntime *, const KiCombatHooks *, KiSimulation *);
unsigned ki_combat_debug_state(const KiCombatRuntime *, const KiSimulation *, KiDebugPolygon *,
                               unsigned);
/* HUD phase: runs each frame, including combat hit-freeze, after actor/contact work. */
/* match_clock_nonzero is whether arcade 0x84F8, the match clock, is nonzero;
 * it is unrelated to whether the HUD is shown. */
void ki_combat_announcer_tick(KiCombatRuntime *, const KiCombatHooks *, const KiSimulation *,
                              bool match_clock_nonzero);

/* Global combat state, kept only for older test tools; the game itself owns a
 * KiCombatRuntime per match. advance_captured uses recorded positions in
 * place of the game's movement. */
extern KiCombatState ki_combat[2];
extern KiVitalState ki_vitals[2];
extern KiHitEvent ki_hit_event;
void ki_combat_set_hit_callback(void (*callback)(const KiSimulation *, unsigned, unsigned,
                                                 const uint8_t *, bool));

void ki_combat_set_motion_callback(void (*callback)(KiSimulation *));
void ki_combat_set_order_callback(void (*callback)(unsigned, unsigned));
void ki_combat_reset(void);
void ki_combat_prepare(KiSimulation *, const KiInput[2]);
void ki_combat_tick(KiSimulation *, const KiInput[2]);
unsigned ki_combat_debug_polygons(const KiSimulation *, KiDebugPolygon *, unsigned);
void ki_combat_simulate(KiSimulation *, const KiInput[2]);
void ki_combat_advance_captured(KiSimulation *, const KiInput[2]);

/* A byte reader for ki_cpu_ai_crouch_pose_checked: the root bytes for arcade
 * characters 1..11 and the compiled script banks. context is ignored. NULL
 * value returns false; an unknown address returns false and leaves value
 * unchanged. Zero is valid data. Not used by the game yet. */
bool ki_combat_crouch_pose_read_byte(void *context, uint32_t source_address, uint8_t *value);

#endif
