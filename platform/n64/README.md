# Killer Instinct on N64

Self-contained 64 MiB ROM with embedded FMVs and arcade audio. Console play requires an 8 MiB Expansion Pak.

## Build and play

[Build the N64 ROM](../../N64.md) with the CLI or UI.

Test the ROM in [Ares](https://ares-emu.net/) first. Power off the N64 before
inserting or removing an SD card.

| Target | ROM | Setup |
| --- | --- | --- |
| Ares | `Killer-Instinct.z64` | Open directly in Ares |
| SummerCart64 | `Killer-Instinct.z64` | [SD card install](cartridges.md#install-on-a-summercart64) |
| EverDrive 64 v2.5 | `Killer-Instinct-ED-v2.5.z64` | [EEPROM 16K setup](cartridges.md#save-on-an-everdrive-64-v25) (**reset to menu before powering off**) |

See [settings.md](settings.md) for Practice controls, CPU difficulty, debug menu, and saves.

## Architecture and assets

- [renderer.md](renderer.md) — 17 stages, fighter sprites, effects, Tiny3D
- [optimizations.md](optimizations.md) — Speed, memory, and quality tradeoffs
- [media.md](media.md) — Asset bundles, movies, 3D logos, announcer clips

## Development and testing

Start with [N64 development setup](setup.md). Verify in Ares before testing on hardware.

| Guide | Covers |
| --- | --- |
| [testing.md](testing.md) | Ares QA setup, E2E, perf, ROM size, frame hashes |
| [hardware.md](hardware.md) | Physical N64 checks, cold-boot capture, CPU sampling |
| [replays.md](replays.md) | Scripted matchups, finishers, full fights |
| [diagnostics.md](diagnostics.md) | Build profiles, session hooks, EEPROM tests |
