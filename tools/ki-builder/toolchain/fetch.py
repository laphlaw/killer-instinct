"""Collect pinned distfiles. The source package already contains them all."""

from concurrent.futures import ThreadPoolExecutor
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile


def sha256(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def fetch(line):
    expected, *urls = line.split()
    out = Path(sys.argv[1]) / urls[0].split("/")[-1]
    if out.exists():
        if sha256(out) != expected:
            raise ValueError(f"Unexpected file at {out}")
        return
    with tempfile.TemporaryDirectory(dir=out.parent) as folder:
        stage = Path(folder) / out.name
        for url in urls:
            result = subprocess.run(
                [
                    "curl",
                    "-q",
                    "-fsSL",
                    "--proto",
                    "=https",
                    "--retry",
                    "2",
                    "--max-time",
                    "300",
                    "-o",
                    stage,
                    url,
                ]
            )
            if result.returncode == 0 and sha256(stage) == expected:
                stage.rename(out)
                print("Verified", out.name, flush=True)
                return
    raise ValueError(f"No verified download for {out.name}")


if __name__ == "__main__":
    Path(sys.argv[1]).mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(fetch, Path(__file__).with_name("sources.txt").read_text().splitlines()))
