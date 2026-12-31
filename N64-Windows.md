# Build an N64 ROM on Windows

For a graphical app, see [KI Builder](tools/ki-builder/README.md).
The Beta 6 download requires Docker. The steps below use Native.

## First build

1. Use 64-bit PowerShell on Windows x64. You can build directly without WSL.
2. Put your Killer Instinct v1.5d `kinst.zip` and `kinst.chd` (or `kinst.raw`) in `C:\kinst`.
3. [Clone the repository](docs/native-builder.md#build-from-a-checkout) into a short path without spaces. From that folder, run

```powershell
.\ki-build.cmd --assets "C:\kinst"
```

The first run downloads Python, the N64 compiler and other tools. Allow
several GB of free space. Keep the [tool cache](docs/native-builder.md#setup-and-reuse)
in a path without spaces. Your arcade files folder can contain spaces.

Find your ROM in `build/native/`. The default is SummerCart64 or Ares.
For EverDrive 64 v2.5, add `--target everdrive` to the command.

[Build options](docs/native-builder.md#options) · [Install the ROM](platform/n64/README.md#build-and-play)

<details>
<summary>Optional developer build with Make in WSL 2</summary>

This separate Ubuntu workflow has not been tested end to end.

In an Administrator PowerShell (skip if Ubuntu 26.04 is already installed):

```powershell
wsl --install -d Ubuntu-26.04
```

Restart if prompted, then open **Ubuntu 26.04** and create a Linux user. See [Ubuntu WSL docs](https://ubuntu.com/wsl/docs/stable/howto/install-ubuntu-wsl2/) if that version isn't found.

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

Wait for **All assets are ready**, then build in Ubuntu.

```bash
source build/asset-python/bin/activate
make -j4 n64
explorer.exe "$(wslpath -w "$PWD/build/n64-game")"
```

For EverDrive 64 v2.5, add `N64_EVERDRIVE_V25=1` to the Make command.

</details>
