"""Connection settings for the SummerCart host tools."""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "tools"))
from local_config import check_console, settings


def add_connection_arguments(parser, *, aux=False, port_required=True):
    try:
        config = settings()
    except (OSError, ValueError) as error:
        parser.error(str(error))
    deployer = config.get("SC64_DEPLOYER") or Path.home() / ".local/bin/sc64deployer"
    port = config.get("SC64_PORT") or None
    parser.add_argument("--deployer", type=Path, default=Path(deployer))
    parser.add_argument("--port", default=port, required=port_required and port is None)
    if aux:
        parser.add_argument("--aux-port", help="POSIX serial device for the selected cartridge")
    return config
