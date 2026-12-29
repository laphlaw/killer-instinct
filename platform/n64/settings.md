# N64 game settings and saves

[N64 overview](README.md)

Press **Z** at the title menu to toggle the port version in the lower-right corner.

## Audio

From the title or pause menu, open **Options → Audio → Announcer** to switch between **Original** and **KI (2013)**. Your choice is saved automatically. Audio appears only when the ROM includes at least one [optional announcer recording](media.md). Missing calls use the original arcade voice.

## Gameplay and HUD options

- **Options → Gameplay → CPU Difficulty:** Extra Easy, Easy, Medium (default), Hard, Extra Hard (takes effect next Arcade bout).
- **AI Combo Breaker Freq:** Arcade, Reduced (delays first breaker and quarters random breaker chance), Off (applies immediately from pause menu).
- **Combo Breakers:** input strength required during a breaker window.
- **Options → Gameplay → Arcade Bug Fixes** (title menu; all on by default unless saved; **A** toggles, **Details** describes):
  - **Eyedol vs Fulgore:** lets Eyedol's Headbutt (`Back, Forward + LP`) hit a standing Fulgore.
  - **Demo Fight Sounds:** plays fighter voices and impacts during attract-mode CPU matches (muted in arcade).
- **Pause → Options → CRT HUD Offset:** vertical HUD offset for Arcade and Practice (saved on resume).

## Debug Settings

In a fight, hold **Z** and press **Start** (D-pad left/right = pages, up/down = item, **A** = change, **Start** = resume).

- **Practice shortcuts:** **Stage Select** is in the normal Start menu. Tap **Z** on P1 to reset the scene (music continues; 3D camera reframes). Hold **Z** + another button for chords; saving/restoring checkpoints keeps music playing.
- **General:** sound, blood, combo text, FPS counter (off by default). Press **L + R** in Debug Settings to temporarily reveal **Jump to Eyedol** and **Unlock All Movies** (hidden again on reopen).
- **Fighter Effects:** Glacius body frost (`Original` default, or `Filtered`), Sabrewulf orbiting bats (on by default), Cinder embers, fighter shadows.
- **Arena layers (page 3):** per-layer toggles on Canyon, Lava Bridge, Sky Platform, Desert Rooftop, Castle Rooftop, and Chicago Rooftop.

All Debug Settings save to 16K EEPROM.

## Split leaderboard saves

Uses the `S4` split format on 16K EEPROM (incompatible with older `KIR1` saves — don't mix old and new ROMs on the same EEPROM).

- Stores 5 combos per fighter, 10 Speed Demon times (1 page), and 10 scores (2 pages) across blocks 4–99; settings use blocks 100–119.
- Writes changed tables to free pages, verifies, then updates the directory header (≤ 13 eight-byte writes for a combo + Speed Demon update).

See [cartridges.md](cartridges.md) for EverDrive save rules and [diagnostics.md](diagnostics.md#verify-leaderboard-saves) for the EEPROM test ROM.
