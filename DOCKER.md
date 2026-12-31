# Build an N64 ROM with Docker

Use [KI Builder](tools/ki-builder/README.md) to select your arcade files
folder. The Beta 6 app uses Docker automatically. In the source app, choose
**Docker**. From a Git clone, the equivalent CLI command is

```sh
./ki-build --method docker --assets "/path/to/KI Assets"
```

On Windows, use `.\ki-build.cmd` in PowerShell with the same options.
The checkout CLI writes to `build/native/` and needs Python 3.12+ on Mac
and Linux. Add `--target everdrive` for EverDrive 64 v2.5. To build
without Docker, see [native setup](docs/native-builder.md#requirements).

## Direct Docker Compose build

Use this route if you have a source ZIP or want to run Compose directly.
It uses `roms/` and `sources/` inside the project and writes to `output/`.

1. Install and start [Docker](https://docs.docker.com/get-started/get-docker/) (Docker Desktop on Windows/Mac, Docker Engine + Compose on Linux, using Linux containers). Allocate at least 8 GB RAM and 20 GB disk.
2. [Download the source ZIP](https://github.com/laphlaw/killer-instinct/archive/refs/heads/main.zip), extract it, and open the folder with `compose.yaml`.
3. Create `roms/` inside that folder and put your KI v1.5d `kinst.zip` (keep zipped) and `kinst.chd` (or `kinst.raw`) in it.
   - Optional: add KI (2013) announcer clips to `sources/ki2013/` ([content packs](docs/content-packs.md)).
4. Open a terminal in the `compose.yaml` folder and run one command below. Wait for **Ready** (ignore `output clipped` messages).

Docker pulls prebuilt AMD64/ARM64 N64 tools from GHCR once, caches them, and builds the ROM locally with embedded FMVs and read-only access to `roms/` and `sources/`.

## SummerCart64

```sh
docker compose run --rm --build summercart
```

Copy `output/Killer-Instinct.z64` to the SD card root ([SummerCart setup](platform/n64/cartridges.md#install-on-a-summercart64)).

## EverDrive 64 v2.5

```sh
docker compose run --rm --build everdrive
```

Copy `output/Killer-Instinct-ED-v2.5.z64` to the SD card and add `Q7=2` on its own line in `ED64/save_db.txt`. **Reset to the EverDrive menu before powering off** to keep saves ([EverDrive setup](platform/n64/cartridges.md#save-on-an-everdrive-64-v25)).
