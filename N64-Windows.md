# Build Killer Instinct for Nintendo 64 on Windows

On **Windows 11**, use Ubuntu through the Windows Subsystem for Linux
(WSL 2) to build the game. You'll get **one `.z64` file** with the FMVs
inside. Copy it to your cartridge's SD card using Windows File Explorer.

> This guide hasn't been tested end to end on Windows yet.

You'll need an N64 with an **Expansion Pak** (8 MiB total RAM), a working
SummerCart64 or EverDrive 64 v2.5, and an SD card reader.

## 1. Put your arcade files in one folder

In File Explorer, create **`C:\kinst`**. Put both of these in it from
your own Killer Instinct **v1.5d** arcade set.

- `kinst.zip` containing `ki-l15d.u98` and the eight sound ROMs. You can
  leave it zipped or use the loose files.
- `kinst.chd` or `kinst.raw` (the arcade hard disk).

## 2. Install Ubuntu once

Right-click **Start**, choose **Terminal (Admin)** and run this in
**PowerShell**. Skip this step if you already have Ubuntu 26.04 in WSL 2.

```powershell
wsl --install -d Ubuntu-26.04
```

Restart Windows if prompted. Open **Ubuntu 26.04** from Start and choose
a Linux username and password. The password stays invisible as you type.
If Windows can't find that version, check the
[Ubuntu installation guide](https://ubuntu.com/wsl/docs/stable/howto/install-ubuntu-wsl2/).

## 3. Prepare the game

Run everything below in the **Ubuntu** window, one command at a time.
Use your Linux password when asked. If a command fails, stop and read
the error before continuing.

```bash
sudo apt update
sudo apt install -y build-essential bzip2 ca-certificates curl file git libmpc-dev libmpfr-dev patch perl python3 python3-venv texinfo zlib1g-dev ffmpeg mame-tools liblz4-1 libzstd1
```

Download the source and build the tools. The first build can take a while.

```bash
cd ~
git clone https://github.com/laphlaw/killer-instinct.git
cd killer-instinct
python3 tools/setup_n64.py -j4
python3 tools/assets/setup.py --rom-dir /mnt/c/kinst --target n64
```

Ubuntu sees `C:\kinst` as `/mnt/c/kinst`. Wait for **All assets are ready**.
Keep the Ubuntu window open.

If an earlier build stopped at `AssertionError: selection-04`, run
`git pull --ff-only` in the `killer-instinct` folder and repeat the
`python3 tools/assets/setup.py` command above. It replaces incomplete
or outdated FMVs automatically.

## 4. Build for your cartridge

Choose **one** section. The last command opens the output folder in
File Explorer. Before copying the ROM, open it in [Ares](https://ares-emu.net/)
on Windows and check that you can start a fight. Turn off the N64 before
removing or inserting the SD card.

### SummerCart64

**Tested on a physical N64 with SummerCart64 firmware v2.20.2.** The game
hung after selection in stock N64FlashcartMenu v0.4.0. The same ROM launched
with [the boot fix from PR #526](https://github.com/n64brew/N64FlashcartMenu/pull/526)
applied to v0.4.0. The commands below build only the game ROM. If you need
the fix, follow the [KI Builder menu instructions](README.md#tested-summercart64-compatibility)
to build a patched `sc64menu.n64` from the original v0.4.0 file. Back up
the existing menu before replacing it on the SD card.

```bash
source build/asset-python/bin/activate
make -j4 n64
explorer.exe "$(wslpath -w "$PWD/build/n64-game")"
```

1. Copy **`Killer-Instinct.z64`** to the top level of the SD card, alongside
   `sc64menu.n64`. For a blank card, [install the SummerCart menu first](https://github.com/Polprzewodnikowy/SummerCart64/blob/main/docs/00_quick_startup_guide.md).
2. Eject the card, put it back in the cartridge and turn on the N64.
3. Select **Killer-Instinct.z64** in the SummerCart menu.

### EverDrive 64 v2.5

```bash
source build/asset-python/bin/activate
make -j4 n64 N64_EVERDRIVE_V25=1
explorer.exe "$(wslpath -w "$PWD/build/n64-game")"
```

1. Copy **`Killer-Instinct-ED-v2.5.z64`** to the SD card.
2. Open `ED64\save_db.txt` on the card in Notepad. Add `Q7=2` on its own
   line once. Keep the other entries and save the file.
3. Eject the card, put it back in the cartridge and turn on the N64.
4. Select the game and check **ROM Info** for **Q7** and **EEP16K** before
   starting. If you see **ED**, rebuild with the EverDrive command above.
   Renaming the SummerCart file won't change its ID.

**To keep your saves**, wait 10 seconds after entering initials or changing
settings. Hold **Reset** for 2–3 seconds, release it and wait for the
EverDrive menu to return before switching off the N64.
