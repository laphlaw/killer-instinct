"""Keep files made from the arcade games out of Git.

A tool that writes data made from the user's ROM, or a receipt that names it,
calls require_private. The path must be outside the repository or under a
folder that .gitignore excludes for that purpose.
"""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# Folders .gitignore excludes for files made from the arcade games.
IGNORED = ("build", "assets/generated")
PACK_ASSETS = "content/packs"


def is_private(path):
    path = Path(path).resolve()
    if not path.is_relative_to(ROOT):
        return True
    relative = path.relative_to(ROOT)
    if any(relative.is_relative_to(folder) for folder in IGNORED):
        return True
    # content/packs/<kind>/<pack>/assets/..., which content/packs/*/.gitignore excludes.
    parts = relative.parts
    return len(parts) >= 5 and relative.is_relative_to(PACK_ASSETS) and parts[4] == "assets"


def require_private(path, what):
    """Raise ValueError unless path is outside the repository or Git ignores it."""
    if not is_private(path):
        raise ValueError(
            f"{what} is made from the arcade game and must stay out of Git: write it "
            f"outside the repository, under build/ or assets/generated/, or in a pack's "
            f"assets/ folder, not {path}"
        )
