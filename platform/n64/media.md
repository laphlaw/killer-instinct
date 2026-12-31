# N64 assets and cartridge media

[N64 overview](README.md)

## Asset bundle

Reads `assets.dfs` and 6 tables from `assets/generated/n64-playable` (override with `N64_PLAYABLE_ASSETS`). Built by `tools/assets/setup.py` via [build_playable_assets.py](tools/packaging/build_playable_assets.py) (standalone: `gmake -f platform/n64/Makefile playable-assets`) and verified against [playable_assets.json](tools/packaging/playable_assets.json).

- Packs `assets/generated/audio/ultra64-2025.wav` if present (otherwise plays original narration).
- Import an external bundle:

```sh
gmake n64-playable-assets N64_ASSET_SOURCE=/absolute/path/to/verified-bundle
```

Fighter banks read `kinst.raw` and the main RAM snapshot ([BUILD.md](../../BUILD.md#arcade-program-and-ram)).

## Finishers and timeout animations

- All 23 No Mercies (including Ultimates) and 10 Humiliations keep full original body and glow poses.
- All 11 timeout reactions keep every frame, full vertical detail, and original glows, with paired horizontal body colors per run. Draws play both fighters' timeout reactions. Decoded on demand.

## Cartridge media

Built by [setup.py](../../BUILD.md#make-the-assets) and verified against [cart64_fmv_catalog.json](tools/packaging/cart64_fmv_catalog.json):

- **Cart64 FMV streams** (`build/n64-media/streams` from `assets/generated/selection`): deterministic across Intel/ARM (omits x264 version tag). Force re-encode: `gmake n64-cart64-fmv-media N64_FMV_FRAMES="$PWD/assets/generated/selection"`. Reuse elsewhere: `N64_FMV_STREAMS=/abs/path`.
- **MPEG-1 attract/versus streams:** encoded from `attract-frames.bin` and `selection-frames.bin` (reuse via `N64_FMV_ATTRACT_MPEG1` / `N64_FMV_VERSUS_MPEG1`). Eyedol's victory movie is also extracted and encoded automatically.
- **Opening 3D logos:** committed under [assets/opening](assets/opening) (built with `tools/logo3d`; override with `OPENING_DATA`).
- **MPEG-1 chroma patch:** [mpeg1-chroma.patch](third_party/libdragon/mpeg1-chroma.patch) is applied automatically to a build-dir copy to fix negative motion-vector rounding in the RSP decoder.

## Announcer recordings

Optional KI (2013) Ultra Combo (`assets/generated/audio/ultra-combo.wav`) and Combo Breaker (`combo-breaker.wav`) clips — independent of the full desktop pack ([content-packs.md](../../docs/content-packs.md)). Enable via **Options → Audio → Announcer → KI (2013)** (default: Original; menu row hidden if neither is packed).

- Encoded via FFmpeg as mono IMA ADPCM at 15,625 Hz (≤ 32 KiB each). Missing clips fall back to arcade audio.
[KI Builder](../../tools/ki-builder/README.md#using-ki-builder) scans the folder you select. The following overrides apply to manual developer builds.

- With [`ASSET_DIR`](../../BUILD.md#make-the-assets), setup stages recordings automatically (takes precedence over `git config`, while `N64_ANNOUNCER_DIR` takes top priority).
- Without `ASSET_DIR`, require both across worktrees (fails build if missing):

```sh
git config --local kiport.n64AnnouncerDir /absolute/path/to/n64-announcer
```

Use `--global` for all clones on the machine, or `N64_ANNOUNCER_DIR=/abs/path` for source archives.

## Preview Ultra 64

Standalone logo ROM (no arcade assets needed, loops 225 frames at 30 fps without audio):

```sh
python3 tools/local_config.py -- gmake -j8 -C platform/n64 ultra-logo
```

Open `build/n64/ultra64.z64` in Ares ([ultra64hd_logo3d.c](src/frontend/media/ultra64hd_logo3d.c)):
- **Start:** pause/resume · **D-pad L/R:** step frame · **Hold Z:** quarter speed · **A:** replay.

For full opening playback with narration + synthesized stereo laser ([ultra64_voice.c](src/audio/ultra64_voice.c)), boot the full game in Ares (enters at frame 10, holds frame 219 while loading KI logo). Check `ULTRA64_VOICE complete` and `ARCADE_OPENING release scene=4` in the log; draw rate = `(drawn - 1) * 1000000 / elapsed_us`, plus `max_interval_us`, `skipped`, and `audio_gaps`.
