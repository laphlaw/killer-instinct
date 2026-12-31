"""Per-user paths shared by the checkout and packaged Builder."""

from pathlib import Path


def builder_home():
    return Path.home() / "KI-Builder"


def tool_cache():
    # Linux and Windows also need this default before Python is available.
    return builder_home() / "build/ki-build-cache"
