"""Load per-machine tool settings or run a command with those settings."""

import argparse
import os
from pathlib import Path
import re
import subprocess


PATH_KEYS = (
    "SC64_DEPLOYER",
    "SC64_AUX_PORT",
    "N64_SDK_ROOT",
    "ARES_QA",
    "ASSET_DIR",
    "ARCADE_ROM_DIR",
    "ARCADE_REFERENCE_DIR",
    "N64_PLAYABLE_ASSETS",
    "N64_FMV_STREAMS",
    "N64_FMV_ATTRACT_MPEG1",
    "N64_FMV_VERSUS_MPEG1",
    "N64_FMV_ATTRACT_FRAMES_DIR",
    "N64_OPENING_MEDIA",  # Accepted for existing local configs.
    "OPENING_DATA",
)
SHORTCUT_KEYS = ("SC64_POWER_OFF_SHORTCUT", "SC64_POWER_ON_SHORTCUT")
KEYS = (*PATH_KEYS, "SC64_PORT", *SHORTCUT_KEYS)
# Settings that belong to one console and must change together.
CONSOLE_KEYS = ("SC64_PORT", "SC64_AUX_PORT", *SHORTCUT_KEYS)


def config_home():
    return Path(os.environ.get("XDG_CONFIG_HOME") or Path.home() / ".config").expanduser()


def config_path():
    override = os.environ.get("KI_LOCAL_CONFIG")
    if override:
        return Path(override).expanduser()
    return config_home() / "ki-port" / "local.toml"


def cartridge_serial(port):
    """Return the USB serial named by a deployer port or serial device, if any."""
    match = re.fullmatch(r"ftdi://s:[^:]+:[^:]+:([A-Za-z0-9]+)", port) or re.fullmatch(
        r"(?:serial://)?/dev/(?:cu|tty)\.usbserial-([A-Za-z0-9]+)", port
    )
    return match[1] if match else None


def same_cartridge(port, other):
    """Compare two ports. Ports that do not name a serial match only if equal."""
    serials = cartridge_serial(port), cartridge_serial(other)
    if None in serials:
        return port.removeprefix("serial://") == other.removeprefix("serial://")
    return serials[0] == serials[1]


def expand(values):
    return {
        key: str(Path(value).expanduser()) if key in PATH_KEYS and value else value
        for key, value in values.items()
    }


def load(path):
    with path.open("rb") as source:
        try:
            import tomllib
        except ImportError:
            raise ValueError("Reading local.toml requires Python 3.11 or newer") from None
        try:
            values = tomllib.load(source)
        except tomllib.TOMLDecodeError as error:
            raise ValueError(f"Invalid TOML in {path}: {error}") from error
    for key, value in values.items():
        if key not in KEYS:
            raise ValueError(f"Unknown local setting {key!r} in {path}")
        if not isinstance(value, str) or not value.strip() or "\x00" in value:
            raise ValueError(f"{key} must be a nonempty string in {path}")
    return expand(values)


def check_console(values, source):
    """Refuse settings that cannot all describe one console."""
    port, aux = (cartridge_serial(values.get(key) or "") for key in ("SC64_PORT", "SC64_AUX_PORT"))
    if port and aux and port != aux:
        raise ValueError(f"SC64_PORT and SC64_AUX_PORT name different cartridges in {source}")
    off, on = (values.get(key) for key in SHORTCUT_KEYS)
    if off and off == on:
        raise ValueError(f"Use separate shortcuts for Off and On in {source}")


def settings():
    path = config_path()
    explicit = bool(os.environ.get("KI_LOCAL_CONFIG"))
    try:
        values = load(path)
    except FileNotFoundError:
        if explicit:
            raise ValueError(f"Local config does not exist: {path}") from None
        values = {}
    check_console(values, path)

    env = expand({key: os.environ[key] for key in KEYS if key in os.environ})
    changed = {
        key
        for key in CONSOLE_KEYS
        if values.get(key) and env.get(key) not in (None, "", values[key])
    }
    if "SC64_PORT" in changed and same_cartridge(env["SC64_PORT"], values["SC64_PORT"]):
        changed.remove("SC64_PORT")
    if explicit and changed:
        # Often left over from a shell started with another console's settings.
        raise ValueError(
            f"{', '.join(sorted(changed))} in the environment differs from {path}. "
            "Unset it or select the settings file for that console"
        )
    if "SC64_PORT" in env and ("SC64_PORT" in changed or not values.get("SC64_PORT")):
        # A port override must not inherit settings from a different cartridge.
        for key in CONSOLE_KEYS:
            values.pop(key, None)
    elif len(changed.intersection(SHORTCUT_KEYS)) == 1:
        raise ValueError(f"Override both power shortcuts or neither; {path} sets the other one")
    values.update(env)
    check_console(values, "the combined settings")
    return values


def console_files():
    """Return (path, settings) for each local*.toml that describes a console."""
    selected = config_path()
    paths = {
        path.resolve()
        for folder in (selected.parent, config_home() / "ki-port")
        for path in folder.glob("local*.toml")
    }
    if selected.is_file():
        paths.add(selected.resolve())
    consoles = [(path, load(path)) for path in sorted(paths)]
    return [(path, values) for path, values in consoles if values.get("SC64_PORT")]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", nargs=argparse.REMAINDER, help="Command and arguments")
    command = parser.parse_args().command
    if command[:1] == ["--"]:
        command = command[1:]
    if not command:
        parser.error("Supply a command after --")
    try:
        env = {**os.environ, **settings()}
        if env.get("ASSET_DIR"):
            # Prefer the announcer calls staged by setup over legacy Git defaults.
            env.setdefault("N64_ANNOUNCER_DIR", "")
        if os.name == "posix":
            # Preserve GNU Make's jobserver descriptors and signal handling.
            os.execvpe(command[0], command, env)
        return subprocess.call(command, env=env)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
