"""KI Builder's release identity, independent of the game in version.mk."""

VERSION = "1.0.1"
BUILD = 10  # Increase for every published package.
BETA = True

LABEL = f"{VERSION} Beta {BUILD}" if BETA else VERSION
WINDOW_TITLE = f"KI Builder Beta {BUILD}" if BETA else f"KI Builder {VERSION}"
TAG = f"ki-builder-v{VERSION}" + (f"-beta.{BUILD}" if BETA else "")
