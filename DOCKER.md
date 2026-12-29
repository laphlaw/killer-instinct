# Build an N64 ROM with Docker

Works on Windows, macOS, and Linux. Requires your Killer Instinct v1.5d arcade files and an 8 MiB Expansion Pak on console.

1. Install and start [Docker](https://docs.docker.com/get-started/get-docker/) (Docker Desktop on Windows/Mac, Docker Engine + Compose on Linux; Linux containers). Allocate at least 8 GB RAM and 20 GB disk.
2. [Download the source ZIP](https://github.com/laphlaw/killer-instinct/archive/refs/heads/main.zip), extract it, and open the folder with `compose.yaml`.
   - Prefer a GUI on macOS/Windows? Use [KI Builder](tools/ki-builder/README.md#using-ki-builder).
3. Create `roms/` inside that folder and put `kinst.zip` (keep zipped) and `kinst.chd` (or `kinst.raw`) in it.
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

## Without Docker

- Native N64 builds: [N64 on Mac](N64.md) · [N64 on Windows (WSL)](N64-Windows.md)
- Desktop builds: [Build instructions](BUILD.md#make-the-assets)
