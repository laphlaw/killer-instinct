"""Writable output location for locally generated verification reports."""


def verification_directory(root):
    directory = root / "build" / "verification"
    directory.mkdir(parents=True, exist_ok=True)
    return directory
