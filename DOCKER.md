# Build an N64 ROM with Docker

Use the same steps on **Windows, Mac or Linux**. You need your own Killer
Instinct v1.5d arcade files and an Expansion Pak to play on a console.

1. [Install Docker](https://docs.docker.com/get-started/get-docker/) and start it.
   Use Docker Desktop on Windows or Mac, or Docker Engine with the Compose
   plugin on Linux. Use Linux containers. We recommend giving Docker
   8 GB of memory and 20 GB of free disk space for the first build.
2. [Download the source ZIP](https://github.com/laphlaw/killer-instinct/archive/refs/heads/main.zip)
   and extract it. Open the folder containing `compose.yaml`.
   On Mac, you can use the [KI Builder window](README.md#ki-builder-window) instead of steps 3–5.
3. Create a folder called `roms` there. Put **`kinst.zip`** (boot and sound
   ROMs) and **`kinst.chd`** (or `kinst.raw`) inside. Leave `kinst.zip` zipped.
   Optionally, put either or both KI (2013) announcer recordings in
   `sources/ki2013/`. See
   [optional audio](README.md#optional-audio).
4. Open a terminal in the folder containing `compose.yaml`. On Windows,
   right-click in the folder and choose **Open in Terminal**. On Mac,
   right-click the folder in Finder and choose **New Terminal at Folder**
   under **Services**.
5. Run **one** command below. Wait for **Ready** before copying the ROM.
   If Docker says `output clipped`, keep waiting. Missing announcer clips use the arcade voice.

Docker automatically downloads the prebuilt N64 tools for your computer
(AMD64 or ARM64) from GitHub Container Registry. It caches them for later
builds. The game is built locally.

## SummerCart64

```sh
docker compose run --rm --build summercart
```

Copy `output/Killer-Instinct.z64` to the top level of your
[SummerCart SD card](platform/n64/cartridges.md#install-on-a-summercart64).

## EverDrive 64 v2.5

```sh
docker compose run --rm --build everdrive
```

Copy `output/Killer-Instinct-ED-v2.5.z64` to your SD card. Add `Q7=2` on
its own line in `ED64/save_db.txt` once. **Reset to the EverDrive menu
before powering off** to [keep your saves](platform/n64/cartridges.md#save-on-an-everdrive-64-v25).

Docker downloads the tools first, then builds the game offline with
read-only access to `roms/` and `sources/`. The FMVs are inside the ROM. If a build
fails, fix the reported problem and run the same command again.

Prefer to build without Docker? See [Windows with WSL](N64-Windows.md)
or [Mac](N64.md). For desktop builds, start with
[your arcade files](BUILD.md#make-the-assets).
