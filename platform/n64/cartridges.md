# N64 flash cartridges

[N64 overview](README.md)

## Save on an EverDrive 64 v2.5

**Always reset to the EverDrive menu before powering off** — EverDrive flushes EEPROM saves to SD on menu return, not on power loss. (Verified on firmware 2.54 / OS 2.13.)

### One-time EEPROM 16K setup

1. Select **EverDrive 64 v2.5** in [KI Builder](../../N64.md#ui) or use `--target everdrive` in the [CLI](../../N64.md#options). Copy `Killer-Instinct-ED-v2.5.z64` to the SD card.
2. Add `Q7=2` on its own line in `ED64/save_db.txt` (maps ROM ID `Q7` to EEPROM 16K).
3. In the EverDrive menu, confirm **ROM Info** shows `Q7` and `EEP16K` (`ED` means the SummerCart build — renaming does not change the internal ID).

For a [manual Make build](setup.md#build-the-game), use `gmake -j8 n64 N64_EVERDRIVE_V25=1`. The ROM goes in `build/n64-game/`.

### Ending a session

1. Wait 10 seconds after entering initials or changing settings.
2. Hold **Reset** for 2–3 seconds, then release.
3. Wait for the EverDrive menu before powering off.

## Install on a SummerCart64

Set up `sc64menu.n64` per the [SummerCart startup guide](https://github.com/Polprzewodnikowy/SummerCart64/blob/main/docs/00_quick_startup_guide.md). Power off the N64 before removing/inserting the SD card. Copy the verified `Killer-Instinct.z64` (FMVs embedded) to the SD root.

If the menu hangs after selection, see [tested menu versions and the optional patch](#tested-summercart64-compatibility).

### Copy a selectable ROM to the SD card

Start from a ROM and matching Ares receipt ([developer build](setup.md#build-the-game)).

- **SD reader:** Power off N64, mount card, copy ROM to a staging file, verify with `cmp` or SHA-256, rename to `/Killer-Instinct.z64`, eject, and reinsert.
- **SummerCart USB cable (console powered off):** Find port with `sc64deployer list` if needed, then hold the console lock:

```sh
python3 platform/n64/tools/hardware/console.py hold -- /bin/sh
```

Inside that shell:

```sh
rom="$PWD/build/n64-game/Killer-Instinct.z64"
deployer="${SC64_DEPLOYER:-$HOME/.local/bin/sc64deployer}"
port="${SC64_PORT:?Set the SummerCart deployer port}"
cart() { "$deployer" -p "$port" "$@"; }
name=Killer-Instinct.z64
dest="/$name"
staged="/${name%.z64}.upload"
previous="/${name%.z64}.previous"
verify_dir=$(mktemp -d)

cart sd ls /
cart sd download /menu/config.ini "$verify_dir/config.ini"
grep -E '^(autoload_rom_enabled|reboot_rom_enabled)' "$verify_dir/config.ini"
```

Both settings must be `false` for manual selection (if not, disable in N64FlashcartMenu and power off). Stage and verify:

```sh
cart sd upload "$rom" "$staged" &&
cart sd download "$staged" "$verify_dir/readback.z64" &&
cmp "$rom" "$verify_dir/readback.z64"
```

If `$dest` exists, back it up with `cart sd mv "$dest" "$previous"`, then publish and verify:

```sh
cart sd mv "$staged" "$dest" &&
cart sd download "$dest" "$verify_dir/published.z64" &&
cmp "$rom" "$verify_dir/published.z64"
```

Remove `$previous` after verification (or restore it on failure). Leave saves and comparison ROMs untouched.

### Guarded USB reload for development

Live reload on a running game with SummerCart reload support (needs matching Ares receipt and a fresh `--output` dir):

```sh
rom="$PWD/build/n64-game/Killer-Instinct.z64"
receipt=/absolute/path/to/ares-verification.json
sha=$(shasum -a 256 "$rom" | awk '{print $1}')
python3 platform/n64/tools/hardware/upload_summercart.py \
  --rom "$rom" --ares-acceptance "$receipt" --expected-sha256 "$sha" \
  --output /absolute/path/to/fresh-upload-receipt
```

- Connection settings come from [local.toml](../../BUILD.md#local-machine-settings) or `--deployer`/`--port`/`--aux-port`.
- `--dry-run` verifies files and SHA-256 without touching USB.
- Requires N64 ping + halt ack before writing, then checks up to 3 boot pings. On failure, inspect the receipt; if unresponsive, restart into a known-good ROM.
- Uploader/console unit tests (no hardware):

```sh
python3 -m unittest discover -s platform/n64/tests/hardware -p test_upload_summercart.py
python3 platform/n64/tests/hardware/test_consoles.py
```

## Keep your high scores when upgrading

v1.0.1 reads v1.0.0 saves. Back up your save before replacing the ROM:

- **SummerCart64:** Wait 10 s after saving, power off N64, copy `Killer-Instinct.sav` (beside the ROM or in `saves/`, matching your ROM filename) to your computer. Replace only `Killer-Instinct.z64` with the same filename/folder.
- **EverDrive 64 v2.5:** Wait 10 s after saving, **hold Reset 2–3 s and wait for the EverDrive menu**, power off, and back up `ED64/SAVE/`. Replace only `Killer-Instinct-ED-v2.5.z64` with the same filename/folder, keep `Q7=2` in `ED64/save_db.txt`, and verify **ROM Info** shows `Q7` and `EEP16K`.
- **Verify/restore:** Boot the new ROM and check **High Scores**. If missing, confirm ROM filename/path and restore your backed-up save file to its original folder.

## SD card folders

- `/menu/`, `/saves/`: SummerCart menu and saves.
- `/Killer-Instinct-64-assets/diagnostics/`: KI performance logs.

## Tested SummerCart64 compatibility

On a physical N64 with SummerCart64 firmware **v2.20.2**, we saw these results.

- Stock **N64FlashcartMenu v0.4.0** hung after selecting the ROM.
- **v0.4.0 with [PR #526](https://github.com/n64brew/N64FlashcartMenu/pull/526)** launched normally.

If your game already launches, keep your current menu. If it hangs, try the patched menu.

1. Select **SummerCart64**, expand **Optional Features**, and check **Include patched SummerCart64 menu (v0.4.0)**. The CLI equivalent is `--target summercart --include-menu`. On Beta 8 and earlier, choose Docker for this option.
2. Click **Build**. Builder downloads the [official v0.4.0 menu](https://github.com/n64brew/N64FlashcartMenu/releases/tag/V0.4.0), verifies size and SHA-256, and compiles the [patched `sc64menu.n64`](https://github.com/n64brew/N64FlashcartMenu/commit/1933f3efe74a3169b1cf3f5859ea22a97b84046c) beside `Killer-Instinct.z64`.
3. Power off the N64, back up the SD card's existing `sc64menu.n64`, and copy both output files to the SD root. (KI Builder never writes to your SD card or modifies cartridge firmware.)
