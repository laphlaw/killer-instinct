"""Desktop launcher for the Docker build."""

from pathlib import Path
import sys

if not getattr(sys, "frozen", False):
    sys.path.insert(0, str(Path(__file__).resolve().parent / "tools/docker"))

from builder_window import main  # noqa: E402

if __name__ == "__main__":
    main()
