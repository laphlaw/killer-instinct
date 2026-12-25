#!/usr/bin/env python3
"""Show, power, reserve or run jobs on the N64 consoles in the local settings.

KI_LOCAL_CONFIG selects one console's settings file. See the N64 README.
"""

import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import shlex
import signal
import subprocess
import sys

if not __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from hardware.cartridge_lock import TOKENS, CartridgeBusy, CartridgeLock
from hardware.console_power import ConsolePower, read_state
from hardware.sc64_config import settings
from local_config import CONSOLE_KEYS, config_path, console_files, load, same_cartridge


def deployer(values):
    return values.get("SC64_DEPLOYER") or Path.home() / ".local/bin/sc64deployer"


def selected():
    values = settings()
    if not values.get("SC64_PORT"):
        raise ValueError("Configure SC64_PORT for the selected console")
    return values


def status(args):
    for path, values in console_files():
        try:
            with CartridgeLock(values["SC64_PORT"], "status read", brief=True):
                state = read_state(deployer(values), values["SC64_PORT"])
                print(f"{path.stem}: free, power {state or 'unconfirmed'}")
        except CartridgeBusy as error:
            print(f"{path.stem}: {error}")
    return 0


def power(args):
    values = selected()
    control = ConsolePower(deployer(values), values["SC64_PORT"])
    try:
        control.set(args.state)
    finally:
        if control.log:
            print(json.dumps(dict(settings=str(config_path()), **control.log[-1])))
    return 0


def hold(args):
    values = selected()
    lock = CartridgeLock(values["SC64_PORT"], args.note).acquire()
    print(f"Holding the cartridge in {config_path()} as process {os.getpid()}", flush=True)
    if args.command:
        # Replacing this process keeps the lock for exactly as long as the command.
        for fd in lock.fds:
            os.set_inheritable(fd, True)
        os.execvpe(args.command[0], args.command, {**os.environ, **values})
    print("Press Ctrl-C to release it", flush=True)
    try:
        signal.pause()
    except KeyboardInterrupt:
        print("Released")
    return 0


def job_consoles(configs):
    """Load one settings file per job and refuse any overlap between them."""
    consoles = [
        (Path(config).expanduser().resolve(), load(Path(config).expanduser())) for config in configs
    ]
    for n, (path, values) in enumerate(consoles):
        missing = [key for key in CONSOLE_KEYS if key != "SC64_AUX_PORT" and not values.get(key)]
        if missing:
            raise ValueError(f"{path} must set {', '.join(missing)}")
        for other, others in consoles[:n]:
            if path.stem == other.stem:
                raise ValueError(f"Two jobs use the settings name {path.stem}")
            if same_cartridge(values["SC64_PORT"], others["SC64_PORT"]):
                raise ValueError(f"{path} and {other} select the same cartridge")
            if {values[key] for key in CONSOLE_KEYS[2:]} & {
                others[key] for key in CONSOLE_KEYS[2:]
            }:
                raise ValueError(f"{path} and {other} share a power shortcut")
        # The same checks the job's own tools will make.
        ConsolePower(
            deployer(values),
            values["SC64_PORT"],
            off=values["SC64_POWER_OFF_SHORTCUT"],
            on=values["SC64_POWER_ON_SHORTCUT"],
        )
    return consoles


def run(args):
    consoles = job_consoles([config for config, _ in args.job])
    commands = [shlex.split(command) for _, command in args.job]
    if not all(commands):
        raise ValueError("Every job needs a command")
    output = args.output.resolve()
    if output.exists():
        raise ValueError(f"Choose a fresh output folder; {output} exists")
    # Take every lock before starting, so a busy console stops the whole run.
    locks = [
        CartridgeLock(values["SC64_PORT"], f"console run {output.name}") for _, values in consoles
    ]
    held = []
    started = []
    results = {}

    def stop(*_):
        # As with Ctrl-C, each job gets a chance to restore its console.
        for _, process in started:
            if process.poll() is None:
                process.send_signal(signal.SIGINT)

    # A background shell may ignore SIGINT, which the jobs would inherit.
    signals = {
        signal.SIGTERM: signal.signal(signal.SIGTERM, stop),
        signal.SIGINT: signal.signal(signal.SIGINT, signal.default_int_handler),
    }
    try:
        for lock in locks:
            held.append(lock.acquire())
        output.mkdir(parents=True)
        for (path, _), command, lock in zip(consoles, commands, locks, strict=True):
            name = path.stem
            folder = output / name
            folder.mkdir()
            argv = [part.replace("{output}", str(folder)) for part in command]
            # Settings inherited from this shell could belong to the other console.
            env = {key: value for key, value in os.environ.items() if key not in CONSOLE_KEYS}
            env.update(KI_LOCAL_CONFIG=str(path), KI_JOB_OUTPUT=str(folder), **{TOKENS: lock.token})
            result = results[name] = dict(
                settings=str(path),
                command=argv,
                output=str(folder),
                log=str(output / f"{name}.log"),
                started=datetime.now(timezone.utc).isoformat(timespec="seconds"),
                status=None,
                passed=False,
            )
            with Path(result["log"]).open("wb") as log:
                try:
                    process = subprocess.Popen(
                        argv,
                        env=env,
                        stdin=subprocess.DEVNULL,
                        stdout=log,
                        stderr=subprocess.STDOUT,
                        pass_fds=lock.fds,
                    )
                except OSError as error:
                    result["error"] = str(error)
                    continue
            result["pid"] = process.pid
            started.append((name, process))
            print(f"{name}: started process {process.pid}, log {result['log']}", flush=True)
        for name, process in started:
            while True:
                try:
                    code = process.wait()
                    break
                except KeyboardInterrupt:
                    # Ctrl-C reached the jobs too. Let each one restore its console.
                    print("Waiting for the jobs to stop", flush=True)
            results[name].update(status=code, passed=code == 0)
            print(f"{name}: {'passed' if code == 0 else f'failed with status {code}'}", flush=True)
    finally:
        passed = len(results) == len(consoles) and all(
            result["passed"] for result in results.values()
        )
        if results:
            (output / "results.json").write_text(
                json.dumps(dict(passed=passed, jobs=results), indent=2) + "\n"
            )
        for lock in held:
            lock.release()
        for number, handler in signals.items():
            signal.signal(number, handler)
    print(f"Results: {output / 'results.json'}")
    return 0 if passed else 1


def parser():
    p = argparse.ArgumentParser(description=__doc__)
    commands = p.add_subparsers(required=True)
    c = commands.add_parser(
        "status", help="show the lock and power state of every configured console"
    )
    c.set_defaults(action=status)
    c = commands.add_parser("power", help="switch the selected console and confirm it")
    c.add_argument("state", choices=("on", "off"))
    c.set_defaults(action=power)
    c = commands.add_parser(
        "hold", help="reserve the selected console until Ctrl-C or the command exits"
    )
    c.add_argument("--note", default="manual hold", help="shown to a run that is refused")
    c.add_argument("command", nargs="*", help="command to run, after --")
    c.set_defaults(action=hold)
    c = commands.add_parser("run", help="run one job per console at the same time")
    c.add_argument(
        "--output", type=Path, required=True, help="fresh folder for every log and result"
    )
    c.add_argument(
        "--job",
        nargs=2,
        action="append",
        required=True,
        metavar=("SETTINGS", "COMMAND"),
        help="settings file and quoted command; {output} becomes that job's empty folder",
    )
    c.set_defaults(action=run)
    return p


def main():
    args = parser().parse_args()
    try:
        return args.action(args)
    except (OSError, ValueError, RuntimeError) as error:
        print(error, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
