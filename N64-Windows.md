# Build N64 ROM on Windows (WSL 2)

> Not yet tested end-to-end on Windows. Prefer Docker? See [DOCKER.md](DOCKER.md).

Builds a single `.z64` with embedded FMVs using Ubuntu in WSL 2. Console play requires an 8 MiB Expansion Pak and a flash cartridge.

## 1. Arcade files

Create `C:\kinst` with your Killer Instinct v1.5d set:
- `kinst.zip` (`ki-l15d.u98` + 8 sound ROMs, zipped or loose)
- `kinst.chd` or `kinst.raw`

## 2. Install Ubuntu in WSL 2

In an Administrator PowerShell (skip if Ubuntu 26.04 is already installed):

```powershell
wsl --install -d Ubuntu-26.04
```

Restart if prompted, then open **Ubuntu 26.04** and create a Linux user. See [Ubuntu WSL docs](https://ubuntu.com/wsl/docs/stable/howto/install-ubuntu-wsl2/) if that version isn't found.

## 3. Install tools and prepare assets

In Ubuntu (`/mnt/c/kinst` maps to `C:\kinst`):

```bash
sudo apt update
sudo apt install -y build-essential bzip2 ca-certificates curl file git libmpc-dev libmpfr-dev patch perl python3 python3-venv texinfo zlib1g-dev ffmpeg mame-tools liblz4-1 libzstd1

cd ~
git clone https://github.com/laphlaw/killer-instinct.git
cd killer-instinct
python3 tools/setup_n64.py -j4
python3 tools/assets/setup.py --rom-dir /mnt/c/kinst --target n64
```

Wait for **All assets are ready**. If an older build failed with `AssertionError: selection-04`, run `git pull --ff-only` and re-run `setup.py`.

## 4. Build and install

Test the ROM in [Ares](https://ares-emu.net/) first. Power off the N64 before removing/inserting the SD card.

### SummerCart64

> Tested on SummerCart64 firmware v2.20.2. Stock N64FlashcartMenu v0.4.0 hung after selection; v0.4.0 with [PR #526](https://github.com/n64brew/N64FlashcartMenu/pull/526) launched normally. If you need a patched `sc64menu.n64`, see [Tested SummerCart64 compatibility](tools/ki-builder/README.md#tested-summercart64-compatibility) and back up your existing menu first.

```bash
source build/asset-python/bin/activate
make -j4 n64
explorer.exe "$(wslpath -w "$PWD/build/n64-game")"
```

1. Copy `Killer-Instinct.z64` to the SD card root next to `sc64menu.n64` ([SummerCart menu setup](https://github.com/Polprzewodnikowy/SummerCart64/blob/main/docs/00_quick_startup_guide.md)).
2. Launch `Killer-Instinct.z64` from the SummerCart menu.

### EverDrive 64 v2.5

```bash
source build/asset-python/bin/activate
make -j4 n64 N64_EVERDRIVE_V25=1
explorer.exe "$(wslpath -w "$PWD/build/n64-game")"
```

1. Copy `Killer-Instinct-ED-v2.5.z64` to the SD card.
2. Add `Q7=2` on its own line in `ED64\save_db.txt` once.
3. In the EverDrive menu, verify **ROM Info** shows **Q7** and **EEP16K** (if it shows **ED**, you built the SummerCart variant — renaming does not change the header).
4. **To keep saves:** wait 10 seconds after saving, hold **Reset** for 2–3 seconds, and wait for the EverDrive menu before powering off.
