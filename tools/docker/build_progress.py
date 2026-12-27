"""Estimate build completion from Docker and asset-tool output."""

MOVIE_GROUPS = {
    "selection": "Versus intros",
    "victory": "Victory sequences",
    "attract": "Attract mode",
    "ending": "Character endings",
}

# Approximate shares of the work after the Docker image is ready. The first
# build spends most of its time compiling the SDK. Cached builds skip that cost.
STAGES = (
    ("Checking /roms", 6, "Checking the arcade files…"),
    ("kinst.raw <-", 7, "Preparing the arcade hard disk…"),
    ("Optional packs, from", 8, "Checking the optional announcer clips…"),
    ("arcade-program arcade-ram", 9, "Extracting game data from the arcade ROMs…"),
    ("build_ram_snapshots.py", 15, "Reconstructing arcade memory…"),
    ("assets.mk ultra64-2025", 18, "Preparing arcade audio…"),
    ("assets.mk /ki/assets/generated/", 20, "Building stages and backgrounds…"),
    ("build_selection_movies.py", 24, "Extracting arcade movies…"),
    ("platform/n64/Makefile /ki/assets/generated/selection/", 27, "Preparing N64 movie frames…"),
    ("Makefile playable-assets", 59, "Packing fighters, effects and sound…"),
    ("$ gmake n64-cart64-fmv-media", 66, "Encoding movies for the cartridge…"),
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
        self.compiler = False
        self.movies = set()
        self.active_movies = set()
        self.compiler_objects = set()

    def advance(self, percent, message):
        # Parallel steps can finish out of order. Only the UI's success event
        # can reach 100%, after the ROM has been checked and moved into place.
        percent = min(percent, 99)
        if percent > self.percent:
            self.percent = percent
            self.send("progress", (percent, message))

    def movie_status(self):
        active = [name for key, name in MOVIE_GROUPS.items() if key in self.active_movies]
        count = f"{len(self.movies)} of {len(MOVIE_GROUPS)} movie groups complete"
        if not active:
            return count
        return f"Preparing {', '.join(active)}…\n{count}"

    def observe(self, line):
        if line.startswith("#"):
            if "Downloading gcc-" in line:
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

        if line.startswith("Preparing movie frames: "):
            movie = line.partition(": ")[2].strip()
            if movie in MOVIE_GROUPS and movie not in self.movies:
                self.active_movies.add(movie)
                self.send("status", self.movie_status())
            return
        if (
            line.startswith('  "output": "/ki/assets/generated/selection/')
            and "-frames.bin" in line
        ):
            movie = line.split('"')[3].rsplit("/", 1)[-1].removesuffix("-frames.bin")
            if movie not in MOVIE_GROUPS:
                return
            self.active_movies.discard(movie)
            self.movies.add(movie)
            stage(27 + 7 * len(self.movies), self.movie_status())
            return
        for marker, percent, message in STAGES:
            if marker in line:
                stage(percent, message)
                return
