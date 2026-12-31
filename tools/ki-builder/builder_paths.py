"""Per-user paths shared by the checkout and packaged Builder."""

from pathlib import Path
import shutil
import tempfile
import uuid

MENU_NAME = "sc64menu.n64"


def builder_home():
    return Path.home() / "KI-Builder"


def tool_cache():
    # Linux and Windows also need this default before Python is available.
    return builder_home() / "build/ki-build-cache"


def publish_outputs(rom, output, patched=None, log=print):
    """Install the ROM last and restore the old menu if publication fails."""
    output.parent.mkdir(parents=True, exist_ok=True)
    if rom.stat().st_dev != output.parent.stat().st_dev:
        with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
            stage = Path(tmp)
            shutil.copyfile(rom, stage / rom.name)
            if patched:
                patched = shutil.copyfile(patched, stage / MENU_NAME)
            publish_outputs(stage / rom.name, output, patched, log)
        return
    if not patched:
        rom.replace(output)
        return
    menu = output.with_name(MENU_NAME)
    if not patched.is_file() or not patched.stat().st_size:
        raise ValueError("The patched SummerCart64 menu is missing.")
    backup = None
    if menu.is_file() or menu.is_symlink():
        backup = menu.replace(menu.with_name(f".{menu.name}.{uuid.uuid4().hex}.bak"))
    installed = False
    try:
        patched.replace(menu)
        installed = True
        rom.replace(output)
    except OSError:
        if backup:
            backup.replace(menu)
        elif installed:
            menu.unlink()
        raise
    if backup:
        try:
            backup.unlink()
        except OSError as exc:
            log(f"Could not remove the previous menu at {backup}: {exc}\n")
