# Glossary

This page explains the words, tick order, number formats and actor fields
used in [`core/`](../core). Each entry names the code that shows it.

## Arcade addresses

The code keeps the arcade game's memory layout where it matters. Comments
use the following forms.

| Form | Meaning | Example |
| --- | --- | --- |
| `/* a814–a83c */` | The low digits of addresses in the KI arcade v1.5d MIPS disassembly. | `0x8800A814–0x8800A83C` in [the projectile clash check](../core/game/game.c) |
| `/* arcade +0xNN */` | Byte offset in an arcade actor record. Fighter records start at `0x8808BC00 + slot * 0x100`. | `queued_action /* arcade +0xBF */` in `core/combat/combat.h` |
| `/* arcade 0xNNNN */` | Low 16 bits of a shared RAM address. Most are `0x8808NNNN`; check the full address in the code that reads it. | `stage_word /* arcade 0x6238 */` is read at `0x88086238` |
| `/* meaning unknown */` | A field still named by its offset because its meaning is not known. | `group_34` in `core/ai/cpu_ai_interrupt.h` |

`0x4F3A` is an exception to the `0x8808` rule. `palette_commands.c` writes it
at `0x88034F3A`. `vm_finisher_target` in `core/combat/script_vm.inc` builds
the fighter record address.

When adding or editing a reference, describe the behavior first. Use the
full address and label it as **arcade MIPS**, **arcade script**, or **arcade
data** as appropriate. For example, the bat's return cursor `0x8806D53C`
points to the arcade orbit script. Check ambiguous shorthand against the
disassembly or extraction code before expanding it. [Arcade program and RAM](../BUILD.md#arcade-program-and-ram)

Slot 0 is player 1 and slot 1 is player 2. Arcade character IDs differ from
the native `KI_CHARACTER_*` values; `ki_character_original` and
`ki_character_native` convert them.

## Terms

**Action.** A move run by the fighter script VM in
`core/combat/script_vm.inc`. `KiActorCommands.action` (+0x1E) holds the
current action index. `KiCombatState.active` is set while one runs.

**Reaction.** An action forced on a fighter, such as a hit or knockdown.
`begin_reaction` in `core/combat/actions.inc` starts one.
`KiCombatState.reaction` is the reaction index plus one, or zero.

**Bar and round.** Each fighter has two life bars. Full life is `0x7800` in
`KiVitalState.life_q8`. When the first bar empties, script opcode 22 in
`core/combat/script_vm.inc` sets `round_loser`, sets `second_bar` (+0x8F) to
1 and refills life to `0x7800`. A fighter with `second_bar` set and no life
left either enters danger or starts reaction 36 (`prepare_actor` in
`core/combat/actions.inc`).

**Danger.** The dizzy state a fighter enters when its last bar is empty.
`enter_danger` in `core/combat/actions.inc` sets `KiVitalState.danger`
(+0xE4) from the fighters' distance and `danger_ticks` (+0x92) to 500. On
each tick with a button press, `danger` rises by one. At 86 the fighter
recovers with life 256 (1.0). When the countdown runs out, a nonzero
`danger` is copied to `finish_committed` (0x8520). The HUD shows its danger
tip while `danger` is 20 or more (`tick_choices` in `core/game/game.c`).

**Global danger (0x623C).** A separate CPU AI byte. `entry_begin` in
`core/ai/cpu_ai_entry.c` clears it, then sets it to 1 when the opponent is
on its last bar with life below `0x2000`.

**Danger lock (0x8521) and finish committed (0x8520).** When a hit larger
than the remaining life lands on a fighter in danger, `hit_knockdown` in
`core/combat/collision.inc` copies `danger` to both. While
`finish_committed` is set and the finishing type is not 90,
`ki_combat_simulate_state_raw_actors` feeds both fighters empty input.

**Finisher and finishing type (0x9F10).** Script opcode 73 in
`core/combat/script_vm.inc` starts a finishing move. It stores its operand
in `KiFinishingState.type` and in the shared byte at 0x9F10. Zero means no
finishing move. `finishing_input_locked` in `core/combat/combat.c` locks
player input during most types; type 90 does not lock it.

**Result owner (0x8522).** Eight plus the losing player's slot, written
when the round result starts. Zero before that. Bit 0 gives the loser
(`core/combat/actions.inc`). `entry_begin` returns early while it is set, and
hint actions are skipped (`hint_action_to` in `core/ai/cpu_ai.c`).

**Ultra (0x9F12).** `KiAnnouncerState.ultra_mode` in `core/audio/sound.h`.
Script opcode 74 sets it to 1 when an Ultra starts and to 2 when it
completes. Starting one gives the fighter running it 200 ticks of
`ultra_score_ticks`; each actor update then adds 500 points
(`core/combat/actions.inc`). A fighter does not enter danger while
`ultra_mode` is set.

**Combo, hits and links.** `KiActorCommands.hits` (+0x8D) is the attacker's
current combo hit count, written in `core/combat/collision.inc`. The combo
bonus table and `best_combo` (+0xE7) are in `core/combat/presentation.inc`.
`links` (+0xB9) drops by one when a combo hit lands on its owner.

**Combo breaker.** Script opcode 66 records a breaker: it awards 50000
points and sets announcer count 99, the breaker entry in
`ki_combat_announcer_tick`. Opcode 82 sets `breaker_force`. While it is set,
`attack_contacts_victim` in `core/combat/collision.inc` skips the attack
class and eligibility checks. With `easy_combo_breakers` set, opcode 57 gives
the opponent a command gate that accepts any strength.

**Morph.** Script opcode 53 turns a fighter into its opponent's character.
It saves the fighter's own ID and palette in `morph_character` (+0xBC) and
`morph_palette` (+0xBD). It queues one of the opponent's enders from
`morph_enders` in `queued_action` (+0xBF). `restore_morph` in
`core/combat/actions.inc` changes the fighter back.

**Queued action (+0xBF).** An action to start on the fighter's next actor
update. `actor_queued_action` in `core/combat/actors.inc` starts it. Morphs
and the CPU AI both write it.

**Boss death (0x9F2C, 0x9F2E, 0x9F2F).** The defeat sequence of a CPU-run
Eyedol. `boss_death_ticks` counts actor updates since it began,
`boss_death_player` is Eyedol's slot, and `boss_death_kind` is 1 when Eyedol
sinks into the floor. `boss_death_tick` in `core/combat/actors.inc` drives
it; blood effects read the same three bytes.

**Hit freeze.** A short pause after a hit. `hit_knockdown` sets
`pending_freeze`; `ki_combat_tick_state` turns it into `freeze_ticks`. While
`freeze_ticks` is nonzero, `KiSimulation.freeze_actors` skips both actors.

**Stage fall.** A fighter knocked off one of the projected stages, Castle
Rooftop to Sky Platform. `world_projected_tick` in
`core/simulation/world.inc` starts it by setting `stage_fall_ticks` to 1.
`ki_projected_fall_life_allowed` in `core/render/projected_fall.h` decides
who may fall.

**Threat and guard.** When an attack is published, the script VM or a
projectile writes a threat record to the opponent's `KiGuardState`:
`source` (+0x5C, attacker slot plus one), `kind` (+0x5D), `ticks` (+0x5F)
and `source_air` (+0x27). Guard selection in `core/combat/actors.inc` reads
it.

**CPU AI.** The arcade's computer opponent, rebuilt in
[`core/ai/`](../core/ai). Its per-fighter hint is `category`, `delay` and
`cooldown` at +0xD6 to +0xD8 (`KiCpuAiHint` in `core/ai/cpu_ai.h`).

**Projected stages.** Stages 6 to 9 (Castle Rooftop, Chicago Rooftop, Desert
Rooftop, Sky Platform) use 3D projection. See `core/stages.h`.

## Tick order

One call of `tick_choices` in `core/game/game.c` advances one arcade tick.
`ki_game_tick` and the `ki_game_step*` functions all go through it. The
order is:

1. `ki_combat_prepare_state` (or `ki_combat_prepare_state_raw`) in
   `core/combat/combat.c`. It saves `prior_fighters`, records input history,
   fades the glow phase, applies the finishing input lock and sets
   `freeze_actors`. Unless the caller prepared it, it refreshes the world
   axis with `ki_simulation_axis`.
2. `ki_effects_begin_tick` records each fighter's screen X.
3. `ki_combat_simulate_state_raw_actors` runs
   `tick_interleaved_phase` in `core/simulation/simulation.c`. During hit
   freeze it skips the actors. Otherwise, for player 1, then player 2:
   1. `actor_before` (`core/combat/actors.inc`): input, counters, cancels,
      queued action, jumps, guard and new controls.
   2. Floor sample with `ki_simulation_ground`, then
      `advance_vertical_motion`.
   3. `actor_post_vertical`: floor refresh and a jump queued before a
      direct action.
   4. Landing, jump, crouch and walking motion.
   5. `actor_after`: the action phase (script VM), idle entry, boss death,
      the ambient hook and status effects.
   6. `finalize_actor`.
4. `ki_combat_tick_state`. It calls `ki_simulation_finalize` (tick count,
   screen shake, camera, facing), `finishing_scene_tick`, then the motion
   hook. In `game.c` that hook (`on_motion`) ticks the effect actors and
   projectiles. Then it counts down hit freeze. If not frozen, it tests every
   live attack for contact and applies hits.
5. `ki_effects_project` projects effects to the screen.
6. `ki_combat_announcer_tick`.
7. HUD and animation updates for both players.
8. Stage scenes: Canyon, Coliseum and the projected stages.
9. `ki_combat_stage_fall_tick`.
10. `ki_combat_round_tick_state` counts down `round_ticks`.
11. `ki_game_arcade_clock_branch` advances the match clock.

Keep this order when moving code. `docs/code-layout.md` says the same for
combat and simulation.

## Fixed-point formats

| Format | Meaning | Where |
| --- | --- | --- |
| `_q8` suffix | Signed integer with 8 fraction bits; 256 is 1.0. | World position and speed in `KiFighter` (`x_q8`, `depth_q8`, `elevation_q8`, `velocity_y_q8`), `KiSimulation.separation_distance_q8` |
| `life_q8` | Life with 8 fraction bits. `0x7800` (120.0) is a full bar. | `KiVitalState` in `core/combat/combat.h`; refill in `core/combat/script_vm.inc` |
| `timer_q8` | Frame timer with 8 fraction bits, set from the frame duration and the rate. | `KiCombatState.timer_q8` in `core/combat/script_vm.inc`; `KiFighter.motion_timer_q8` in `core/simulation/motion.inc` |
| Rate | Speed factor with 8 fraction bits; 256 is normal speed. Zero means the default, 208. | `KiFighter.motion_rate` and `script_rate` (+0x40, +0x42); see `advance_vertical_motion` |
| Axis | Unit direction with 8 fraction bits; 256 is 1.0. | `KiSimulation.axis_x/axis_z`, `KiFighter.motion_axis_*` and `impact_axis_*`, `world_axis_*` (0x7B4C, 0x7B50) |
| `_q16` suffix | Screen position with 16 fraction bits. | `KiFighter.screen_x_q16`, effect `sx`/`sy`; `ki_simulation_project_point` in `core/simulation/simulation.h` |
| Q12 | Scale with 12 fraction bits; 4096 is 1.0. | `projection_scale`, `sprite_scale_x/y` in `core/simulation/simulation.h` |
| Q21 | Raw projection scale. | Third result of `ki_simulation_project_point` |

## Actor fields

Fields with an `arcade +0xNN` comment, grouped by offset. All are fighter
record bytes except those in `KiEffect`, which is an effect actor.
"Names" lists each struct that holds a copy. The meanings come from the
code named in each row.

| Offset | Names | Meaning |
| --- | --- | --- |
| +0x00 | `KiCpuAiVmActor.character` | Arcade character ID. |
| +0x04 | `KiEffectEmitterVictimRaw.x` | World X. |
| +0x08 | `KiEffectEmitterVictimRaw.z` | World Z. |
| +0x0C | `KiEffectEmitterVictimRaw.y` | World Y. |
| +0x10 | `KiCpuAiVmActor.velocity_y` | Vertical speed (`KiFighter.velocity_y_q8`). |
| +0x14 | `KiCpuAiCrouchPoseOwners.frame` | Animation frame. |
| +0x18 | `KiCpuAiCrouchPoseOwners.timer` | Animation frame timer. |
| +0x1C | `KiCombatRuntime.base_group` | Retained base group byte, separate from +0x34. |
| +0x1D | `KiActorCommands.hit_action`, `KiCommandActor.hit_action` | The action this fighter was running at its last contact (`collision.inc`). |
| +0x1E | `KiActorCommands.action`, `KiCommandActor.action` | Current action index. |
| +0x20 | `KiCpuAiInterruptContext.self_script` | Current script address. |
| +0x24 | `KiCpuAiVmActor.facing`, `KiEffectEmitterVictimRaw.facing`, `KiWorkingInputGates.facing` | Facing: `0x02` or `0xFE` for +1 or -1 (`core/game/game.h`). |
| +0x27 | `KiGuardState.source_air`, `KiCpuAiEntryHistoryView.source_air`, `KiCpuAiInterruptActor.source_air` | The threat's source was in the air when the threat was published. |
| +0x2C | `KiCpuAiVmActor.flags`, `KiCpuAiHintActor.flags` | Action state flags (`KiCombatState.flags`). Bit 0x10 marks a reaction. |
| +0x2E | `KiFighter.guard_interrupt`, `KiCpuAiInterruptActor.guard_interrupt` | Guard interrupt flag. The AI view holds it as the value 2. |
| +0x34 | `group_34` (several AI structs) | Meaning unknown. |
| +0x40 | `KiEffect.rate` | Effect actor: packed current rate pair. |
| +0x46 | `KiCombatRuntime.jump_gate` | Countdown that blocks Up while nonzero. |
| +0x47 | `KiCpuAiVmActor.received_metadata` | Metadata sent by the opponent's command selection; counts down. |
| +0x48 | `KiCpuAiCrouchPoseOwners.phase` | Crouch phase. |
| +0x4C | `KiCombatRuntime.base_rate` | Retained rate pair, separate from the current +0x40/+0x42. |
| +0x50 | `KiCpuAiVmActor.action_mask` | Allowed action bits (`KiFighter.action_mask`). |
| +0x54 | `KiCpuAiVmActor.life`, `KiWorkingInputGates.life` | Life (`KiVitalState.life_q8`). |
| +0x5C | `KiCpuAiEntryHistoryView.source` | Threat source: attacker slot plus one, or zero. |
| +0x5C | `KiEffect.word_5c` | Effect actor: meaning unknown. |
| +0x5D | `KiCpuAiEntryHistoryView.kind` | Threat kind. |
| +0x5F | `KiCpuAiEntryHistoryView.ticks`, `KiCpuAiInterruptActor.threat_ticks`, `KiCpuAiTimedContext.self_threat_ticks` | Threat ticks. |
| +0x60 | `self_field_60`, `read_field_60`, `write_field_60` (AI contexts) | Meaning unknown in the AI. `KiCancelState` says +0x60 to +0x64 hold the cancel window. |
| +0x68 | `KiCpuAiVmActor.screen_x` | Screen X (`KiFighter.screen_x_q16`). |
| +0x74 | `KiCpuAiVmActor.motion_axis_x` | Motion axis X (`KiFighter.motion_axis_x`). |
| +0x78 | `KiCpuAiVmActor.motion_axis_z` | Motion axis Z (`KiFighter.motion_axis_z`). |
| +0x86 | `KiEffect.decay` | Effect actor: decay. |
| +0x8A | `KiActorCommands.attack_class` | Attack class. Zero means the attack cannot contact (`attack_contacts_victim`). |
| +0x8C | `KiActorCommands.body_palette`, `KiPaletteBodyResult.body_palette` | Body palette. |
| +0x8D | `KiActorCommands.hits`, `KiCommandActor.hits`, `KiCpuAiVmActor.hits` | Combo hit count. |
| +0x8F | `KiCpuAiVmActor.second_bar` | On the last life bar. |
| +0x90 | `KiActorCommands.stun` | Stun, capped at 250. At 101 or more a hit knocks down (`collision.inc`). |
| +0x91 | `KiActorCommands.finish`, `KiCommandActor.finish`, `KiCpuAiHintActor.finish`, `KiCpuAiInterruptActor.finish`, `KiCpuAiTimedContext.opponent_finish` | Set by `enter_danger`. While set, the danger countdown ends at 70. |
| +0x92 | `opponent_danger_ticks` (AI contexts) | Danger countdown (`KiVitalState.danger_ticks`). |
| +0x94 | `KiCpuAiCrouchPoseOwners.glow` | Glow frame. |
| +0x95 | `KiActorCommands.render_flags` | Render flags. Script opcode 58 also reads it. |
| +0x96 | `KiActorCommands.resource_hidden` | Hides the charge resource effects (`on_motion` in `game.c`). |
| +0x97 | `KiActorCommands.glow_phase` | Glow fade direction and gradient table step. |
| +0x98 | `KiCpuAiVmActor.height` | Height above the floor (`KiFighter.shadow_height_q8`). |
| +0x9E | `KiCombatRuntime.floor_refresh` | Countdown set to 20 when grounded (`actor_post_vertical`). |
| +0xA4 | `KiActorCommands.invulnerability` | Countdown; attacks skip a fighter while it is nonzero. |
| +0xA8 | `KiCpuAiVmActor.command_gate` | Command gate (`KiCombatState.command_gate`). Bit 0x40 survives reactions. |
| +0xAA | `KiActorCommands.priority` | Attack priority, compared between attacker and defender in `collision.inc`. |
| +0xB8 | `KiActorCommands.combo` | Script-set value that one opcode copies to `attack_class`. |
| +0xB9 | `KiActorCommands.links`, `KiCommandActor.links` | Drops by one when a combo hit lands on this fighter. |
| +0xBA | `KiActorCommands.absorb_enabled` | Shield absorb is enabled. |
| +0xBB | `KiActorCommands.charge_count`, `KiCommandActor.charge_count` | Charges, up to 5 (script opcode 52). |
| +0xBC | `KiActorCommands.morph_character` | Own character ID saved during a morph. |
| +0xBD | `KiActorCommands.morph_palette` | Own palette saved during a morph. |
| +0xBF | `KiActorCommands.queued_action`, `KiCpuAiVmActor.queued_action`, `KiCpuAiNativeDecisionResult.queued_action` | Action to start on the next actor update. |
| +0xC0 | `KiActorCommands.attack` | Attack type; with the attacker's class it indexes `hit_eligibility`. |
| +0xCC | `KiActorCommands.defense` | Reflects projectiles; new speed is `speed * defense >> 6` (`ki_combat_tick_state`). |
| +0xD4 | `KiActorAiState.history_cursor`, `KiCpuAiEntryHistoryView.history_cursor`, `KiCpuAiInterruptActor.history_cursor` | CPU AI history ring cursor, 0 to 127. |
| +0xD5 | `KiActorAiState.reserved_d5` | Meaning unknown. |
| +0xD6 | `KiCpuAiHint.category` | AI hint category. |
| +0xD7 | `KiCpuAiHint.delay`, `KiCpuAiPolicyContext.hint_delay` | AI hint delay. |
| +0xD8 | `KiCpuAiHint.cooldown`, `KiCpuAiVmActor.cooldown` | AI hint cooldown. |
| +0xDC | `state_dc` (`KiActorCommands`, `KiCommandActor`) | Meaning unknown. |
| +0xDD | `KiActorCommands.stun_cooldown`, `KiCpuAiHintActor.stun_cooldown` | Countdown; `enter_danger` sets it to 180. |
| +0xDE | `self_boundary_hold` (AI contexts) | Recoil suppression after boundary clipping (`KiFighter.boundary_hold`). |
| +0xDF | `KiCpuAiHintActor.reaction` | Reaction byte read by the hint code. |
| +0xE4 | `KiCommandActor.danger`, `KiCpuAiHintActor.danger`, `KiCpuAiVmActor.danger`, `KiWorkingInputGates.danger` | Danger (see Terms). |
| +0xE7 | `KiActorCommands.best_combo` | Best combo hit count. |
| +0xF4 | `KiCombatRuntime.reaction_ticks` | Byte countdown; `enter_danger` sets it to 10. |
| +0xF5 | `KiActorCommands.absorb_overflow` | Shield overflow response. |
| +0xF9 | `KiActorCommands.afterimage` | Afterimage countdown; one afterimage every other tick. |
| +0xFF | `selection_ff` (`KiActorCommands`, `KiCommandContext`) | Meaning unknown. |

Other fields give an offset only in a plain comment, without the `arcade`
marker. Examples: `walk_phase_q8` (+0x38), `push_notice` (+0x3A),
`action_mask` and `command_mask` (+0x50, +0x52) and `ground_q8` (+0xA0) in
`KiFighter`, and `ultra_score_ticks` (+0x26),
`attack_slot` (+0xAC), `orbit_count` (+0xE0), `action_tick` (+0xF6) and
`combo_score_base` (+0xFC) in `KiActorCommands`.

## Shared RAM fields

Fields with an `arcade 0xNNNN` comment.

| Address | Names | Meaning |
| --- | --- | --- |
| 0x4F3A | `KiPaletteSceneInitState.variant` | Coliseum variant of the Canyon stage (1 on Coliseum). |
| 0x61F4 | `distance` (`KiCpuAiVmGlobals`, `KiWorkingInputGates`) | Fighter distance (`KiSimulation.separation_distance_q8`). |
| 0x6224 | `KiGame.clock_counter` | Companion counter of the match clock. |
| 0x6228 | `round_ticks` | Round countdown (`ki_combat_round_tick_state`). |
| 0x6229 | `round_6229`, `counter_6229` | Meaning unknown. |
| 0x622A | `KiWorkingInputGates.round_loser` | Slot that lost the round. |
| 0x6238 | `stage`, `stage_word`, `incoming_stage` (palette scene) | Arcade stage ID. Coliseum (20) is stored as Canyon (5). |
| 0x623C | `global_danger` | See Terms. |
| 0x7B20 | `KiGame.delta_x` | Shared movement delta X. |
| 0x7B24 | `KiGame.delta_z` | Shared movement delta Z. |
| 0x7B28 to 0x7B30 | `KiPalettePendingSceneLoad` | Pending scene load: next sector, destination, sectors left. |
| 0x7B4C | `world_axis_x` | World axis X, player 1 toward player 2 (`KiSimulation.axis_x`). |
| 0x7B50 | `world_axis_z` | World axis Z (`KiSimulation.axis_z`). |
| 0x7B78 | `selection_latch` | CPU AI selection latch in byte 0. The word is also a collision actor word. |
| 0x84E4 | `KiPaletteSceneInitState.metadata_byte` | Scene metadata byte. |
| 0x84F8 | `match_clock` | Match clock word. |
| 0x84FC | `KiGame.clock_half` | Companion halfword of the match clock. |
| 0x8518 | `opponent_size` | Opponent size used by AI spacing. |
| 0x8520 | `finish_committed` | See Terms. |
| 0x8521 | `danger_lock` | See Terms. |
| 0x8522 | `result_owner` | See Terms. |
| 0x8523 | `result_ticks` | Result countdown. |
| 0x8578 | `special_actor` | Actor address the difficulty code picks at level 60 or more. |
| 0x9F10 | `finishing_type` | See Terms. |
| 0x9F12 | `ultra_mode` | See Terms. |
| 0x9F2C | `boss_death_ticks` | See Terms. |
| 0x9F2E | `KiCombatRuntime.boss_death_player` | See Terms. |
| 0x9F2F | `KiCombatRuntime.boss_death_kind` | See Terms. |
| 0xDC2C | `KiCpuAiDifficultyState.effective_level` | CPU difficulty level. |
| 0xDC2E | `adjustment` | CPU difficulty adjustment. |
| 0xF5F3, 0xF5F7 | `cpu_p1`, `cpu_p2` | Per-player bytes read by `core/ai/cpu_ai_difficulty.c`. |
