# N64 game assets and cartridge media

[N64 overview](README.md)

## Asset bundle

The game reads an asset bundle, `assets.dfs`, and six tables from
`assets/generated/n64-playable`, or from `N64_PLAYABLE_ASSETS` if it is set.
`tools/assets/setup.py` builds them from the generated assets with
[build_playable_assets.py](tools/packaging/build_playable_assets.py); to build
them alone, run `gmake -f platform/n64/Makefile playable-assets`. The tool
writes them only if every file matches the
[bundle manifest](tools/packaging/playable_assets.json). The bundle
packs the 2025 narration, `assets/generated/audio/ultra64-2025.wav`, that
`setup.py` makes; if it is missing, the bundle leaves it out and the N64 plays
the original narration. To import a
bundle that was built elsewhere:

```sh
gmake n64-playable-assets N64_ASSET_SOURCE=/absolute/path/to/verified-bundle
```

The fighter-bank generator reads the owner-provided `kinst.raw` and the main
RAM snapshot that the build makes from the ROM and disk image. See
[Arcade program and RAM](../../BUILD.md#arcade-program-and-ram).

## Finishers and timeout animations

Both development and release ROMs include the original body and glow poses
for all 23 No Mercies, including Ultimate combos, and all ten Humiliations.
All 11 timeout reactions keep every frame, full vertical detail and original
glows. Adjacent body pixels share a color horizontally within each run.
A draw plays both fighters’ timeout reactions.
The game decodes these frames as it needs them. Display rate depends on
the scene.

## Cartridge media

The [setup command](../../BUILD.md#make-the-assets) makes the cartridge media.

- Setup encodes the cartridge streams and ending metadata into
  `build/n64-media/streams` from the frame caches in
  `assets/generated/selection`. Setup checks the sizes and hashes against the
  [movie catalog](tools/packaging/cart64_fmv_catalog.json) and regenerates
  incomplete or outdated streams. The encoder uses the same CPU-independent
  settings on Intel and ARM and omits the x264 version tag.
  To force a new encode, run
  `gmake n64-cart64-fmv-media N64_FMV_FRAMES="$PWD/assets/generated/selection"`.
  To use streams kept elsewhere, set `N64_FMV_STREAMS` to their absolute
  directory.
- The game build encodes its MPEG-1 attract and versus streams from
  `attract-frames.bin` and `selection-frames.bin` in
  `assets/generated/selection`. To use prebuilt streams, pass their
  absolute directories as `N64_FMV_ATTRACT_MPEG1` and `N64_FMV_VERSUS_MPEG1`.
- The game build also extracts and encodes Eyedol’s victory movie from the
  original arcade data. Existing prepared stream directories can be reused.
- The attract logo headers are committed under
  [`assets/opening`](assets/opening). They are hand-made recreations of the
  logos, built once with the tools in `tools/logo3d`. Set `OPENING_DATA` to
  use other copies.

The [movie catalog](tools/packaging/cart64_fmv_catalog.json) records the
expected encodes and their hashes.

Both cartridge builds apply the [MPEG-1 decoder patch](third_party/libdragon/mpeg1-chroma.patch)
to a copy in the build directory. It corrects how the RSP decoder rounds
negative motion vectors for color prediction. The installed SDK, source
checkout and encoded movies stay unchanged. No manual patch step is needed.

## Announcer recordings

Select **KI (2013)** under **Options → Gameplay → Announcer** from the title or while
paused in a normal fight to use the desktop Enhanced Ultra Combo and Combo
Breaker calls. **Original** is the default. The Announcer row appears when the cartridge
includes at least one of the two recordings.

The cartridge packs `assets/generated/audio/ultra-combo.wav` and
`combo-breaker.wav` when they exist. The setup command copies them there from
`sources/ki2013/` independently. Either call works without the full desktop
pack. See [Content packs](../../docs/content-packs.md).

With [`ASSET_DIR`](../../BUILD.md#make-the-assets), setup searches that folder
for the recordings. Normal builds use those staged calls even if an older
Git setting exists. An explicit `N64_ANNOUNCER_DIR` still takes priority.

Without `ASSET_DIR`, to require both recordings across worktrees, keep the two WAVs in a permanent
directory outside the checkout and run this once in the repository:

```sh
git config --local kiport.n64AnnouncerDir /absolute/path/to/n64-announcer
```

Every playable N64 build then uses that directory and fails if either WAV is
missing. Use `--global` to apply it to future clones on the same machine.
The setting also applies to plain `gmake n64`. For a build from a
source archive, set `N64_ANNOUNCER_DIR` to the same directory.

The cartridge build uses FFmpeg to encode each WAV as mono IMA ADPCM at
15,625 Hz. Each voice takes at most 32 KiB. If a recording was omitted, its
arcade call plays.

## Preview Ultra 64

From the repository root, build the standalone ROM with the
[N64 toolchain](setup.md#local-prerequisites). The logo assets are in this checkout.

```sh
python3 tools/local_config.py -- gmake -j8 -C platform/n64 ultra-logo
```

Open `build/n64/ultra64.z64` in Ares. It loads the game's
[Ultra 64 renderer](src/frontend/media/ultra64hd_logo3d.c) and loops all
225 pictures at 30 pictures per second, without audio.

| Player 1 | Action |
| --- | --- |
| Start | Pause or resume |
| D-pad left or right | Pause and step one picture backward or forward |
| Hold Z | Play at quarter speed |
| A | Replay from the beginning |

To check playback with narration, build the [playable game](../../BUILD.md)
and let the opening run through the KI logo in Ares. The game enters the
shot at picture 10 and holds picture 219 while it loads the next logo.
The [audio mixer](src/audio/ultra64_voice.c) synthesizes the laser over
either narration track. A steady 87 Hz hum and a fine crackle follow the
beam in stereo and fade as the rim closes.

Check `ULTRA64_VOICE complete` and `ARCADE_OPENING release scene=4` in
the log. Compute the draw rate as `(drawn - 1) * 1000000 / elapsed_us`.
This measures completed draws on the N64 clock, excluding warmup and the
final hold. Check `max_interval_us`, `skipped` and `audio_gaps` as well.
