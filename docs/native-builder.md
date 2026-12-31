# Build an N64 ROM with `ki-build`

Start with your own Killer Instinct v1.5d files. Put `kinst.zip` and
`kinst.chd` (or `kinst.raw`) in one folder outside the repository.
You can leave the ZIP intact. Prefer a window? See [KI Builder](../tools/ki-builder/README.md).

## Requirements

Native builds need internet on first use and several GB of free space.
You can skip the manual SDK installation and asset conversion steps.

| System | Before your first native build |
| --- | --- |
| [macOS](../N64.md) | Install Apple's Command Line Tools (`xcode-select --install`) and [Homebrew](https://brew.sh/). Builder offers to install missing Homebrew packages. Intel Macs are experimental. |
| [Windows x64](../N64-Windows.md) | Use 64-bit PowerShell with the Windows copies of `curl.exe` and `tar.exe`. No WSL, administrator access, compiler or Python installation required for the CLI. |
| Linux x86-64 | Use Bash, GNU coreutils, `xargs`, `curl`, `bsdtar` with Zstandard and Bubblewrap (`bwrap`) with unprivileged namespaces. On Steam Deck, use Desktop Mode. |
| Linux ARM64 (untested) | Install the [developer prerequisites](../platform/n64/setup.md#local-prerequisites), Python 3.12+ with pip and venv, LZ4, Zstandard and FFmpeg with libx264 and mpeg1video. |

## Build from a checkout

If you already cloned the repository, open a terminal in its root folder.
Otherwise install Git and run these commands from a short path without spaces.
Use a Git clone for Native builds. The GitHub source ZIP works with
[direct Docker Compose](../DOCKER.md#direct-docker-compose-build).

```sh
git clone https://github.com/laphlaw/killer-instinct.git
cd killer-instinct
```

Replace the example path with your arcade files folder. This folder can contain spaces.

**macOS or Linux**

```sh
./ki-build --assets "/path/to/KI Assets"
```

**Windows PowerShell**

```powershell
.\ki-build.cmd --assets "C:\KI Assets"
```

The first run takes longer. Windows x64 and Linux x86-64 download the N64
compiler. Apple Silicon builds it locally. Builder reuses tools on later runs.
When the build finishes, it prints the ROM path, SHA-256 and elapsed time.

| Cartridge | Option | File in `build/native/` |
| --- | --- | --- |
| [SummerCart64](../platform/n64/cartridges.md#install-on-a-summercart64) or Ares | Default | `Killer-Instinct.z64` |
| [EverDrive 64 v2.5](../platform/n64/cartridges.md#save-on-an-everdrive-64-v25) | `--target everdrive` | `Killer-Instinct-ED-v2.5.z64` |

## Options

Add options to the same command. For example, this builds for EverDrive with the original intro.

```sh
./ki-build --assets "/path/to/KI Assets" --target everdrive --year original
```

| Option | Effect |
| --- | --- |
| `--output DIR` | Save the finished ROM in another folder. A build replaces a file with the same name. |
| `--year original` | Use the 1995 intro. The default is `2025`. |
| `--voices none` | Omit both optional announcer calls. The default `auto` includes each recognized [KI (2013) recording](../tools/ki-builder/README.md#using-ki-builder). |
| `--voices ultra-combo`, `--voices combo-breaker` or `--voices both` | Require the chosen recordings. Missing or unrecognized selections stop the build. |
| `--method docker` | Use [Docker Compose](../DOCKER.md) with Linux containers. The checkout CLI needs Python 3.12+ on macOS and Linux for Docker. Windows prepares Python automatically. |
| `--include-menu` | Add the [patched SummerCart64 menu](../tools/ki-builder/README.md#tested-summercart64-compatibility) with `--method docker`. The menu download requires Python's `certifi` package. On Windows, use the app if the private CLI Python lacks it. |

Native uses the last committed game source. Docker uses the working files.
Both methods use only the arcade files and recordings in your selected folder.

## Packaged CLI

Beta 6 ships only the graphical app. If you have a [locally packaged CLI](builder-development.md#packaging),
run the same command from its directory. On Windows use `.\ki-build.exe`
instead of `.\ki-build.cmd`. Like the packaged app, it downloads the latest
stable game and saves ROMs in `~/KI-Builder/output/` by default. On Windows,
`~` means your user profile folder.

## Setup and reuse

These commands are optional. A normal build prepares the tools automatically.

- `./ki-build --check` checks the local prerequisites. A packaged native check also retrieves and verifies the game source.
- `./ki-build --setup` prepares native tools online without building a ROM.
- `./ki-build --offline --assets "/path/to/KI Assets"` reuses native tools without downloading. Use the same source and cache you prepared online. The packaged CLI also needs a cached game release.

All native builds share the tool cache at
`~/KI-Builder/build/ki-build-cache/`. The packaged app and CLI store verified
game downloads separately in `~/KI-Builder/cache/`. To isolate tools, add
`--cache DIR` to each CLI command. Keep the checkout and tool cache paths
free of spaces. On Windows, use `.\ki-build.cmd` for these commands in a clone.

## Troubleshooting

- **Can't find the game files?** Check that your folder contains the v1.5d set and the disk image. See [required arcade files](../BUILD.md#make-the-assets).
- **Setup interrupted?** Retry the same command online. Completed setup steps can be reused. For a damaged cache, try a fresh directory with `--cache DIR`.
- **Compiler download failed?** Windows x64 and Linux x86-64 stop if the prebuilt compiler is unavailable or fails verification. Retry later or choose Docker explicitly.
- **Need to build uncommitted changes?** Use Docker or the [manual N64 development build](../BUILD.md#n64).

Keep your arcade files, ROMs and build logs private.
