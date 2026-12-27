# N64 flash cartridges

[N64 overview](README.md)

## Save on an EverDrive 64 v2.5

**Reset before powering off.** The EverDrive copies saves to the SD card
when you return to its menu. Switching the power off directly can lose
records and settings even if KI showed no warning. A combo high score
survived a power cycle on firmware 2.54 and OS 2.13 with the steps below.

### Set up EEPROM 16K once

1. Run `gmake -j8 n64 N64_EVERDRIVE_V25=1` from the repository root.
   Copy `build/n64-game/Killer-Instinct-ED-v2.5.z64` to the SD card.
2. Add `Q7=2` on its own line in `ED64/save_db.txt` on the SD card.
   Keep the other entries. This selects EEPROM 16K for ROM ID `Q7`.
3. Check **ROM Info** for `Q7` and **EEP16K** before launching the game.
   If the ID is `ED`, you have the default build. Renaming a file leaves
   its internal ID unchanged.

### Finish each session

1. After entering your initials or changing settings, wait 10 seconds
   for KI to finish writing.
2. Hold the N64 **Reset** button for 2–3 seconds, then release it.
3. Wait for the EverDrive menu to return before turning off the console.
4. To confirm the save, relaunch the same Q7 ROM and check your record.

## Install on a SummerCart64

Install N64FlashcartMenu on the SD card and power off the N64 before removing
or reinserting the card. The
[SummerCart startup guide](https://github.com/Polprzewodnikowy/SummerCart64/blob/main/docs/00_quick_startup_guide.md)
covers card formatting and installing `sc64menu.n64`. Copy the verified
`Killer-Instinct.z64` to the root of the card. Its movies are inside the ROM.

### Copy a selectable ROM to the SD card

Start with the game ROM and matching Ares receipt from the
[build and verification steps](../../BUILD.md#n64).

**With an SD reader:** Power off the N64 and mount the card on your computer.
Copy the ROM to a staging file on the card and compare it with the build using `cmp` or SHA-256.
Replace the root `Killer-Instinct.z64` with the verified copy. Eject the volume
before reinserting the card and powering on.

**With the SummerCart USB cable:** Leave the card in the cartridge and the
cartridge connected by USB. Power off the console before copying.
Use `sc64deployer list` to identify the cartridge if the port has changed.
From the repository root, start a shell that holds the cartridge and
has your local connection settings.

```sh
python3 platform/n64/tools/hardware/console.py hold -- /bin/sh
```

In that shell, set `rom` to the exact build artifact that passed preflight.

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

For manual selection, both settings should be `false`. If a setting is on,
disable it in N64FlashcartMenu and power off again before copying. Confirm
the staging and backup names are free in the directory listing, then verify
the upload.

```sh
cart sd upload "$rom" "$staged" &&
cart sd download "$staged" "$verify_dir/readback.z64" &&
cmp "$rom" "$verify_dir/readback.z64"
```

If the verification passes and `dest` exists, move it aside with
`cart sd mv "$dest" "$previous"`. Then publish and verify the new file.

```sh
cart sd mv "$staged" "$dest" &&
cart sd download "$dest" "$verify_dir/published.z64" &&
cmp "$rom" "$verify_dir/published.z64"
```

After verification, remove the backup from this copy if one was made. If
publishing or verification fails, inspect the directory and restore the
backup before retrying. After a successful copy, power on and select
`Killer-Instinct.z64` in N64FlashcartMenu. Leave existing saves and comparison
ROMs in place.

### Guarded USB reload for development

Use the guarded uploader for a live reload on a responsive game with
SummerCart reload support. Pass the exact game ROM and its matching Ares
receipt. Use a fresh output directory.

```sh
rom="$PWD/build/n64-game/Killer-Instinct.z64"
receipt=/absolute/path/to/ares-verification.json
sha=$(shasum -a 256 "$rom" | awk '{print $1}')
python3 platform/n64/tools/hardware/upload_summercart.py \
  --rom "$rom" --ares-acceptance "$receipt" --expected-sha256 "$sha" \
  --output /absolute/path/to/fresh-upload-receipt
```

Set the connection in the [local machine config](../../BUILD.md#local-machine-settings)
or pass `--deployer`, `--port`, and `--aux-port` as needed. Use `--dry-run`
to check the files and matching hash without touching USB. The uploader
requires N64 ping and halt acknowledgements before writing. It writes once
and checks up to three fresh boot pings. If an acknowledgement fails, inspect
the saved receipt. If the console is unresponsive, restart it and select
a known-good ROM before retrying. Keep the original receipt if a later ping
succeeds after a reported failure.

Use the [SD copy procedure](#copy-a-selectable-rom-to-the-sd-card) to add
a persistent menu entry.

Run the uploader and console regression tests without hardware.

```sh
python3 -m unittest discover -s platform/n64/tests/hardware -p test_upload_summercart.py
python3 platform/n64/tests/hardware/test_consoles.py
```

## SD card folders

SummerCart keeps menu files and saves in `/menu/` and `/saves/`. KI's
performance logging stores captures under
`/Killer-Instinct-64-assets/diagnostics/`.
