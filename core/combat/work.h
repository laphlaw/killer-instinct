/* Transient, read-only observations for estimating the arcade cycle
 * count during an actor pass. Callbacks run inline and must not retain
 * pointers to the working input, commands, polygons or script state. */
#pragma once
#include "core/combat/combat.h"

typedef struct {
    unsigned player, action, category, prior_chance;
    bool published, free_crouch;
} KiActionWork;

typedef struct {
    unsigned victim, attacker, hit_count, reaction, damage, previous_life;
    const KiFighter *physical;
    const uint8_t *response, *visual, *descriptor;
    bool projectile, knockdown, blocked, high, absorbed, exhausted, fall;
} KiImpactWork;

typedef struct KiCombatWorkHooks {
    void *context;
    void (*before)(void *, const KiSimulation *, unsigned player);
    void (*entry)(void *, const KiSimulation *, const KiCombatRuntime *, unsigned player,
                  const KiWorkingInputSelection *, unsigned clock);
    void (*controls)(void *, const KiCombatRuntime *, const KiSimulation *, unsigned player);
    void (*command)(void *, unsigned player, unsigned cycles, const KiCommandResult *);
    void (*action)(void *, const KiActionWork *);
    void (*landing)(void *, unsigned player, unsigned air_flags);
    void (*script)(void *, unsigned player, const KiCombatState *, const KiInput *,
                   bool returning);
    void (*opcode)(void *, unsigned player, uint32_t address, unsigned frame, unsigned code);
    void (*idle)(void *, unsigned player, unsigned choice);
    void (*tail)(void *, unsigned player, int direction, unsigned order_notice,
                 unsigned front_order, bool velocity_clipped);
    void (*trail)(void *, const KiSimulation *, unsigned player, const KiEffectsState *,
                  unsigned group, unsigned flags, unsigned held, unsigned ticks, unsigned charges,
                  uint32_t choice);
    void (*world)(void *, const KiSimulation *, const KiCombatRuntime *, unsigned clock,
                  bool shaking);
    void (*attack)(void *, unsigned slot, const KiAttack *);
    void (*polygons)(void *, int orient, int facing, bool allowed, bool box,
                     const KiActorCommands *, const KiActorCommands *,
                     const int16_t attack[8], const int16_t victim[16]);
    void (*before_hit)(void *, unsigned attacker, unsigned victim);
    void (*impact)(void *, const KiImpactWork *);
    /* Raw RNG return before the caller applies its mask. */
    void (*actor_draw)(void *, uint32_t draw);
} KiCombatWorkHooks;

/* Read without advancing the script cursor or consuming a VM operand. */
bool ki_combat_resident_script_byte(uint32_t address, uint8_t *value);
