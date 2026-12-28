# N64 game settings and saves

[N64 overview](README.md)

Press **Z** on either controller at the title menu to show the port version
in the lower-right corner. Press **Z** again to hide it.

## Arcade CPU options

**Options → Gameplay → CPU Difficulty** offers Extra Easy, Easy, Medium, Hard and Extra
Hard. Medium is the default. Changes are saved and take effect at the start of
the next Arcade bout. **AI Combo Breaker Freq** offers Arcade, Reduced and Off.
Reduced delays the first breaker attempt in a combo and narrows the range of
random draws that trigger a CPU breaker to one quarter of the Arcade range.
Changes to breaker frequency are saved and apply to the current bout when
changed from the pause menu. **Combo Breakers** controls the input strength
required during a breaker window.

## Arcade bug fixes

From the title menu, open **Options → Gameplay → Arcade Bug Fixes**.
All fixes start on unless you have saved settings. Press **A** to toggle a fix, or select **Details**
to see what changes. **Eyedol vs Fulgore** lets Eyedol's Headbutt
(Back, Forward + Light Punch) connect with a standing Fulgore.
**Demo Fight Sounds** plays fighter voices and impacts during
the CPU matches in attract mode. The arcade game mutes these sounds.

## HUD position

**Pause → Options → CRT HUD Offset** moves the fight HUD vertically in
both Arcade and Practice and saves the setting when you resume.

## Debug Settings

During a fight, hold **Z** and press **Start**. Use the D-pad to change pages
(left/right) or highlight a setting (up/down). Press **A** to change it and
**Start** to resume. Practice has **Stage Select** in the regular Start menu.
During a Practice fight, press and release **Z** by itself on controller 1
to reset the scene while the music keeps playing. On 3D stages the camera
starts framed on the fighters. Hold **Z** and press another button to use
a chord. Saving and restoring Practice positions also keeps the music playing.

**General** controls sound, blood, combo text and the FPS counter. The FPS
counter starts off.
Press **L + R** while Debug Settings is open to reveal two shortcuts on
**General**. **Jump to Eyedol** starts the final Arcade bout. **Unlock All
Movies** toggles access to the fighter movies in **Extras** until the game
restarts. The shortcut rows are hidden again the next time you open Debug Settings.
**Fighter Effects** controls Glacius's body frost, Sabrewulf's orbiting bats,
Cinder's embers and fighter shadows. Glacius starts with Original frost, which
draws the full shading. Filtered keeps the wisps with less shading detail.
Sabrewulf's orbiting bats start on.

A third page shows the current arena's layer switches on Canyon, Lava Bridge,
Sky Platform, Desert Rooftop, Castle Rooftop and Chicago Rooftop. For example,
Canyon has separate switches for moving scenery, flying birds and front ropes.
General, Fighter Effects and arena layer settings are saved to the cartridge's
16K EEPROM and restored when the game restarts.

## Split leaderboard saves

All N64 builds use the split leaderboard format (`S4`) with 16K EEPROM.
Existing split saves continue to work. Older `KIR1` records and settings
do not carry over. KI starts with fresh records and writes the new format
when a player earns a record. The two formats overlap, so switching back
to an older ROM can lose progress.

Each fighter keeps five combos. The ten Speed Demon times share one page,
and the ten scores use two pages. KI writes changed tables into free pages,
checks the data, then writes the new directory header last. A combo and
Speed Demon update needs at most 13 eight-byte writes. Records use blocks
4 through 99 and settings use 100 through 119. The two directories share
unchanged pages, so damage to those pages can affect both saves.

See [cartridge setup](cartridges.md) for EverDrive save settings and
[save verification](diagnostics.md#verify-leaderboard-saves) for the EEPROM test ROM.
