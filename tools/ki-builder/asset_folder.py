"""Discover the N64 inputs and isolate them from unrelated files in the folder."""

from pathlib import Path
import sys
import tempfile
import zipfile

import announcer

if not getattr(sys, "frozen", False):
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from tools.assets import setup  # noqa: E402


class Selection:
    """Keep only the verified ROM set and recognized clips for the current selection."""

    def __init__(self, folder):
        self.folder = folder
        self._temporary = tempfile.TemporaryDirectory(prefix="ki-selection-")
        work = Path(self._temporary.name)
        try:
            self.arcade = self._arcade_files(work)
            self.voices = self._announcers(work)
        except Exception:
            self.close()
            raise

    def close(self):
        self._temporary.cleanup()

    def _arcade_files(self, work):
        # Ignore album tracks and large unrelated ZIP members during ROM discovery.
        sizes = {setup.build_program_image.ROM_SIZE, setup.DISK_BYTES}
        inventory = setup.scan(self.folder, sizes=sizes)
        try:
            roms, (kind, disk) = setup.identify(self.folder, inventory=inventory)
        except setup.SetupError as exc:
            raise ValueError(
                f"Choose a folder containing the KI v1.5d arcade set.\n\n{exc}"
            ) from exc
        # Repack only the nine recognized members, including loose or split ROMs.
        archive = work / "kinst.zip"
        with zipfile.ZipFile(archive, "w") as output:
            for name, source in roms.items():
                output.writestr(name, source.read())
        return [archive, disk if kind == "chd" else disk.path]

    def _announcers(self, work):
        wanted = {
            entry["source"]["sha256"]: entry["source"]["bytes"]
            for entry in announcer.REFERENCES.values()
        }
        matches = setup.build_packs.scan([self.folder], wanted, candidates=None)
        clips = {}
        for slot, entry in announcer.REFERENCES.items():
            expected = entry["source"]
            match = matches.get(expected["sha256"])
            if match:
                path = work / expected["name"]
                path.write_bytes(match.read())
                digest = announcer.inspect_clip(slot, path)
                if digest != expected["sha256"]:
                    raise ValueError(
                        f"{path.name} changed during the scan. Select the folder again."
                    )
                clips[slot] = (path, digest)
        return clips
