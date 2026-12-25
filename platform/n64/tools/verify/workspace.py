"""Shared checkout paths and receipt identities for N64 verification commands."""

import hashlib
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
sys.path.append(str(Path(__file__).resolve().parents[1]))

from n64_sdk import LIBDRAGON_SRC, N64_GCCPREFIX, N64_INST


def file_sha256(path):
    with Path(path).open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def file_identity(path):
    path = Path(path)
    return {"bytes": path.stat().st_size, "sha256": file_sha256(path)}
