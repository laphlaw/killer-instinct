# KI Builder

Build an N64 ROM from your own **Killer Instinct v1.5d** arcade files.
Keep these together in one folder anywhere on your computer.

```text
KI Assets/
  kinst.zip
  kinst.chd
```

You can use `kinst.raw` instead of `kinst.chd`. Builder scans subfolders
and ZIPs, so you can leave the ROMs zipped.

## Download

**KI Builder 1.0.1 Beta 6** · [macOS](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.6/KI-Builder-macOS.zip) · [Windows x64](https://github.com/laphlaw/killer-instinct/releases/download/ki-builder-v1.0.1-beta.6/KI-Builder.exe) · [Release notes and checksums](https://github.com/laphlaw/killer-instinct/releases/tag/ki-builder-v1.0.1-beta.6)

**Beta 6 requires Docker.** It includes the graphical app for macOS and
Windows x64. For native builds, Linux or the command line, use the
[source instructions](#run-from-source) below.

1. Unzip and open **KI-Builder.app** on Mac or run **KI-Builder.exe** on Windows.
2. Click **Install Docker** if prompted. Use Linux containers on Windows.
3. Select **SummerCart64** (also for Ares) or **EverDrive 64 v2.5**.
4. Click **Choose folder…**, select your arcade files folder and click **Build Killer Instinct**.

Builder opens the output folder when it's done. A new build replaces files
with the same names. [Install the ROM on your cartridge](../../platform/n64/README.md#build-and-play).

## Run from source

For macOS, Windows x64 or Linux, start with the [requirements and Git clone](../../docs/native-builder.md#requirements).
Choose one way to build from the repository root.

| Interface | macOS or Linux | Windows PowerShell |
| --- | --- | --- |
| Command line | `./ki-build --assets "/path/to/KI Assets"` | `.\ki-build.cmd --assets "C:\KI Assets"` |
| Graphical app | `python3 tools/ki-builder/main.py` | `py -3 tools/ki-builder/main.py` |

Running the app from source needs Python 3.12+ with Tk. Select your cartridge and
folder as above. **Native** is the default. The app remembers your last
method. Choose **Docker** in the app or add `--method docker` to a
[CLI command](../../docs/native-builder.md#options) to use Docker instead.
For Docker installer or menu downloads from source, install `certifi` in the Python environment running Builder.

## Using KI Builder

- **Announcer** — Put either or both KI (2013) recordings (`ANN_ComboUltra_1.wav` and `ANN_ComboBreaker.wav`) in your folder. Select the folder again if you add files. Builder includes recognized clips by default. Uncheck either clip to omit it. In the game, select **Options → Audio → Announcer → KI (2013)**. Missing calls use arcade audio.
- **Intro** — Leave **Change Ultra 64 Release Year** checked for 2025 or uncheck it for the original 1995 intro.
- **SummerCart64 menu** — Only available with Docker. See [menu troubleshooting](#tested-summercart64-compatibility) if the game hangs when selected.

## Which game does it build?

| How you start Builder | Game source | Default ROM folder |
| --- | --- | --- |
| Packaged app or CLI | Latest stable game release | `~/KI-Builder/output/` |
| App run from source | Your Git clone | `output/` in the clone |
| CLI run from source | Your Git clone | `build/native/` in the clone |

The app header shows the Builder version. The Build button shows the game
version. Reopen the packaged app to check for a newer game. In a clone,
Native builds the last commit and Docker uses the working files.
On Windows, `~` means your user profile folder.
All native builds [share downloaded tools](../../docs/native-builder.md#setup-and-reuse).

## Troubleshooting

- **No Native option?** The Beta 6 download only offers Docker. Use [the source version](#run-from-source) for Native.
- **App blocked?** Check the download against the release checksums. On macOS, click **Done**, then **System Settings → Privacy & Security → Open Anyway**. On Windows, use **More info → Run anyway** for a verified download.
- **Missing tools or a failed download?** See [first-time setup and troubleshooting](../../docs/native-builder.md#troubleshooting).

## Tested SummerCart64 compatibility

On a physical N64 with SummerCart64 firmware **v2.20.2**, we saw these results.

- Stock **N64FlashcartMenu v0.4.0** hung after selecting the ROM.
- **v0.4.0 with [PR #526](https://github.com/n64brew/N64FlashcartMenu/pull/526)** launched normally.

If your game already launches, keep your current menu. If it hangs, try the patched menu.

1. Choose **Docker** if the method selector is present, select **SummerCart64**, expand **Optional Features**, and check **Include patched SummerCart64 menu (v0.4.0)**.
2. Click **Build**. Builder downloads the [official v0.4.0 menu](https://github.com/n64brew/N64FlashcartMenu/releases/tag/V0.4.0), verifies size and SHA-256, and compiles the [patched `sc64menu.n64`](https://github.com/n64brew/N64FlashcartMenu/commit/1933f3efe74a3169b1cf3f5859ea22a97b84046c) beside `Killer-Instinct.z64`.
3. Power off the N64, back up the SD card's existing `sc64menu.n64`, and copy both output files to the SD root. (KI Builder never writes to your SD card or modifies cartridge firmware.)

## For developers

[Package the app and CLI](../../docs/builder-development.md) · [Release checklist](../../RELEASING.md)
