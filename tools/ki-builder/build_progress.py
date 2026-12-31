"""Estimate build completion from Docker and asset-tool output."""

import re

LAYER_DOWNLOAD = re.compile(r"^#\d+\s+sha256:[0-9a-f]+\s+([\d.]+[kKMGT]?B)\s*/\s*([\d.]+[kKMGT]?B)")
MOVIE_GROUPS = {"selection", "victory", "attract", "ending"}
FMV_STATUS = "Preparing FMVs…"

# Approximate shares after the image is ready. Source builds of the SDK
# report compiler progress separately from the prebuilt ARM64 and AMD64 paths.
STAGES = (
    ("Checking /roms", 6, "Checking the arcade files…"),
    ("kinst.raw <-", 7, "Preparing the arcade hard disk…"),
    ("Optional packs, from", 8, "Checking the optional announcer clips…"),
    ("arcade-program arcade-ram", 9, "Extracting game data from the arcade ROMs…"),
    ("build_program_image.py", 10, "Decompressing the arcade program…"),
    ("build_ram_snapshots.py", 15, "Reconstructing arcade memory…"),
    ("Keeping the original 1995", 18, "Preparing arcade audio…"),
    ("assets.mk ultra64-2025", 18, "Preparing arcade audio…"),
    ("assets.mk /ki/assets/generated/", 20, "Building stages and backgrounds…"),
    ("build_selection_movies.py", 24, "Extracting arcade FMVs…"),
    ("platform/n64/Makefile /ki/assets/generated/selection/", 27, FMV_STATUS),
    ("Makefile playable-assets", 59, "Packing fighters, effects and sound…"),
    ("$ gmake n64-cart64-fmv-media", 66, "Encoding FMVs for the cartridge…"),
    ("All assets are ready.", 76, "Compiling the N64 game…"),
    ("[RSP] rsp_", 81, "Compiling graphics and audio routines…"),
    ("[DSOEXTERN]", 85, "Assembling game data…"),
    ("Adding '/tmp/", 88, "Packing files into the cartridge…"),
    ("[LD] Killer-Instinct", 90, "Linking the N64 game…"),
    ("[MSYM] Killer-Instinct", 92, "Compressing the game for the cartridge…"),
    ("Ready: output/", 99, "Finishing the build…"),
)


class BuildProgress:
    def __init__(self, send):
        self.send = send
        self.percent = 0
        self.image_step = None
        self.compiler = False
        self.movies = set()
        self.compiler_objects = set()

    def advance(self, percent, message):
        # Parallel steps can finish out of order. Only the UI's success event
        # can reach 100%, after the ROM has been checked and moved into place.
        percent = min(percent, 99)
        if percent > self.percent:
            self.percent = percent
            self.send("progress", (percent, message))

    def observe(self, line):
        if self.percent <= 5:
            for marker, message in (
                ("Downloading private Python", "Downloading private Python…"),
                ("Building private FFmpeg", "Building FFmpeg and x264 for this Mac…"),
                ("Using cached FFmpeg", "Checking cached media tools…"),
                ("Downloading verified GCC", "Downloading the N64 compiler sources…"),
                ("Compiling N64 GCC", "Building the N64 compiler. This can take several minutes…"),
                ("Checking pinned Windows", "Checking the Windows tool downloads…"),
                ("Fetching missing Linux", "Downloading and checking Linux tools…"),
                ("Preparing isolated Linux", "Preparing the Linux tools…"),
                ("Extracting verified Windows", "Preparing the Windows tools…"),
                ("Building pinned libdragon", "Building the N64 SDK…"),
                ("Using cached N64 SDK", "Checking cached build tools…"),
                ("Preparing patched SummerCart64", "Checking the SummerCart64 menu files…"),
                ("Compiling patched SummerCart64", "Building the patched SummerCart64 menu…"),
            ):
                if line.startswith(marker):
                    self.send("status", message)
                    return
        if line.startswith("#"):
            if "ghcr.io/laphlaw/ki-builder-tools" in line:
                self.advance(5, "Checking the Docker image for N64 tools…")
                if " FROM " in line:
                    self.image_step = line.split()[0]
            elif self.percent == 5 and self.image_step == line.split()[0]:
                if match := LAYER_DOWNLOAD.match(line):
                    size = f"{match[1]} of {match[2]}"
                    self.send("status", f"Downloading Docker image… Current layer {size}")
                elif " extracting " in line:
                    self.send("status", "Unpacking the Docker image…")
                elif line.split()[1:2] in (["DONE"], ["CACHED"]):
                    self.send("status", "Preparing the build environment…")
                    self.image_step = None
            elif "Downloading gcc-" in line:
                self.advance(6, "Downloading the N64 compiler source…")
            elif "Building the N64 cross-compiler" in line:
                self.compiler = True
                self.advance(9, "Building the N64 compiler. This can take several minutes…")
            elif self.compiler:
                # GCC emits one compile command per object. Treat the count as
                # a rough indicator, since the set varies by host and version.
                if "gcc_compile_target" in line and " -o " in line and self.percent < 52:
                    output = line.rpartition(" -o ")[2].strip().split()
                    if output and output[0].endswith(".o"):
                        self.compiler_objects.add(output[0])
                        count = len(self.compiler_objects)
                        self.advance(22 + min(30, count // 40), "Compiling the N64 toolchain…")
                for marker, percent, message in (
                    ("gcc_compile_target", 22, "Compiling the N64 toolchain…"),
                    ("newlib_compile_target", 53, "Building the N64 runtime libraries…"),
                    ("N64 SDK ready in", 67, "Saving the N64 build tools…"),
                ):
                    if percent > self.percent and marker in line:
                        self.advance(percent, message)
                        break
            return

        def stage(percent, message):
            if self.compiler:
                percent = 68 + percent * 32 // 100
            self.advance(percent, message)

        if line.startswith('  "output": "'):
            line = line.replace("\\", "/").replace("//", "/")
        if (
            line.startswith('  "output": "')
            and "/assets/generated/selection/" in line
            and "-frames.bin" in line
        ):
            movie = line.split('"')[3].rsplit("/", 1)[-1].removesuffix("-frames.bin")
            if movie not in MOVIE_GROUPS:
                return
            self.movies.add(movie)
            stage(27 + 7 * len(self.movies), FMV_STATUS)
            return
        for marker, percent, message in STAGES:
            if marker in line:
                stage(percent, message)
                return
