# KI Builder

## Download

**KI Builder 1.0.1 Beta 9** includes `KI-Builder-UI` for the graphical app and `KI-Builder-CLI` for the terminal.

- [macOS](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.9/KI-Builder-macOS.zip)
- [Windows x64](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.9/KI-Builder-Windows-x64.zip)
- [Linux x64](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.9/KI-Builder-Linux-x64.tar.gz)

[Release notes](https://github.com/laphlaw/killer-instinct/releases/tag/ki-builder-v1.0.1-beta.9) · [Checksums](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.9/SHA256SUMS) · [N64 build guide](../../N64.md)

[Builder development](../../docs/builder-development.md) · [Releasing](../../RELEASING.md#publishing-a-builder-update)

## Joey N64 on Windows (source build)

Use this with the tested **rewritable Conker reproduction board** only. It needs a
BennVenn Joey in Z64 mode, 64 MiB S29GL flash (ID 017E), CIC-6105 and 2 KiB
EEPROM. The controls are in Windows builds from this checkout. The Beta 9
downloads above predate this feature.

### Flash an existing ROM

1. Connect one Joey with the cart inserted. Back up any game or save you
   want to keep. Use a local copy of the ROM on your PC.
2. Click **Joey N64…**. Saves are preserved by default. For a fresh start,
   select **Erase all EEPROM saves after verification**.
3. Click **Flash existing ROM…** and select the standard SummerCart64
   `Killer-Instinct.z64` or an already prepared `Killer-Instinct-Joey.z64`.
   Builder converts a standard image in memory using the cartridge boot code.
   It validates a prepared 64 MiB image directly. The input stays unchanged.
4. Check the filename, drive, final SHA-256 and save choice. Confirm to
   replace the entire game without a backup. Keep Joey connected through
   verification. If verification fails, do not boot the cart. Builder leaves
   Joey mounted. Eject it in Windows when you are ready to disconnect.

**Cancel Flash** stops after the current ROM block and leaves Joey mounted.
Wait for the cancellation message before disconnecting. The ROM may be
incomplete. Flash it again from the beginning before booting it. Cancelling
skips EEPROM erase. Once EEPROM clearing starts it cannot be interrupted.

In PowerShell, run the following command and type `FLASH` when prompted.
Add `--erase-eeprom` to clear all 2 KiB of saves after ROM verification.
From a checkout, use `.\ki-build.cmd` instead of the packaged CLI.

```powershell
.\KI-Builder-CLI.exe --flash-joey "$HOME\KI-Builder\output\Killer-Instinct.z64"
```

### Prepare a local copy for Ares

Use the CLI flag `--prepare-joey` to save a copy in the output
folder without changing the cartridge. Test the copy in Ares with the Expansion
Pak enabled. Check that it boots and starts a fight. The prepared image uses
all 64 MiB and cannot be used with the SummerCart menu.

```powershell
$out = "$HOME\KI-Builder\output"
.\KI-Builder-CLI.exe --prepare-joey "$out\Killer-Instinct.z64" --output "$out"
```

Neither interface runs Ares automatically. For unattended flashing, add
`--ares-tested SHA256` to the flash command, substituting the full digest of
the **final Joey image** you tested. A matching digest skips the prompt.
