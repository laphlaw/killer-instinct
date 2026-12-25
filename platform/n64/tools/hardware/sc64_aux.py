#!/usr/bin/env python3
"""Bounded SC64 AUX exchange without ROM writes, config reset or firmware changes.

Local POSIX serial backend. Packet format and X/AUX values follow official
SummerCart64 sw/deployer/src/sc64/{link,types}.rs. Bridge CMP is not N64 PKT ACK.
"""

import argparse, fcntl, json, os, re, select, struct, sys, termios, time, tty
from pathlib import Path

MESSAGES = {"ping": 0xFF000000, "halt": 0xFF000001, "reboot": 0xFF000002}


class PacketDecoder:
    def __init__(self):
        self.buffer = bytearray()
        self.discarded_bytes = 0

    def feed(self, data):
        self.buffer.extend(data)
        out = []
        while len(self.buffer) >= 8:
            token = bytes(self.buffer[:3])
            ident = self.buffer[3]
            length = struct.unpack(">I", self.buffer[4:8])[0]
            if token not in (b"CMP", b"PKT", b"ERR") or length > 4 * 1024 * 1024:
                del self.buffer[0]
                self.discarded_bytes += 1
                if self.discarded_bytes > 4096:
                    raise ValueError("SC64 packet stream did not resynchronize")
                continue
            if len(self.buffer) < 8 + length:
                break
            payload = bytes(self.buffer[8 : 8 + length])
            del self.buffer[: 8 + length]
            out.append((token, ident, payload))
        return out


class AuxReply:
    def __init__(self, message):
        self.message = message
        self.bridge = False
        self.n64 = False
        self.packets = 0
        self.debug_bytes = 0

    def feed(self, packet):
        token, ident, payload = packet
        self.packets += 1
        if token == b"ERR" and ident == ord("X"):
            raise RuntimeError("SC64 bridge rejected AUX command")
        if token == b"CMP" and ident == ord("X"):
            self.bridge = True
        if token == b"PKT" and ident == ord("X"):
            if len(payload) != 4:
                raise ValueError("Invalid AUX reply length")
            if struct.unpack(">I", payload)[0] == self.message:
                self.n64 = True
        if token == b"PKT" and ident == ord("U"):
            self.debug_bytes += len(payload)
            if b"ASSERTION FAILED:" in payload or b"CPU EXCEPTION" in payload:
                raise RuntimeError("Native failure seen while waiting for AUX")

    @property
    def acknowledged(self):
        return self.bridge and self.n64


def resolve_aux_port(port, explicit=None):
    from hardware.sc64_config import check_console, settings

    if explicit:
        check_console({"SC64_PORT": port, "SC64_AUX_PORT": str(explicit)}, "the command line")
        return str(Path(explicit))
    config = settings()
    if port == config.get("SC64_PORT") and config.get("SC64_AUX_PORT"):
        return config["SC64_AUX_PORT"]
    if port.startswith("serial://"):
        return port[len("serial://") :]
    if port.startswith("ftdi://"):
        serial = port.rsplit(":", 1)[-1]
        if re.fullmatch(r"[A-Za-z0-9]+", serial):
            candidate = Path("/dev/cu.usbserial-" + serial)
            if candidate.exists():
                return str(candidate)
    raise ValueError(
        "Supply --aux-port with the connected POSIX serial device; no unguarded upload fallback"
    )


def reset_link(fd, timeout=2):
    """Synchronize the USB packet stream using the SC64 DTR/DSR handshake."""

    def dsr_is_high():
        bits = struct.unpack("I", fcntl.ioctl(fd, termios.TIOCMGET, struct.pack("I", 0)))[0]
        return bool(bits & termios.TIOCM_DSR)

    def wait_dsr(high):
        deadline = time.monotonic() + timeout
        while dsr_is_high() != high:
            if time.monotonic() >= deadline:
                raise TimeoutError("SC64 DSR did not go " + ("high" if high else "low"))
            time.sleep(0.01)

    fcntl.ioctl(fd, termios.TIOCMBIS, struct.pack("I", termios.TIOCM_DTR))
    try:
        wait_dsr(True)
        termios.tcflush(fd, termios.TCIOFLUSH)
    finally:
        fcntl.ioctl(fd, termios.TIOCMBIC, struct.pack("I", termios.TIOCM_DTR))
    wait_dsr(False)


def exchange(port, name, timeout=10):
    if name not in MESSAGES or not 0 < timeout <= 60:
        raise ValueError("Invalid AUX message or timeout")
    message = MESSAGES[name]
    reply = AuxReply(message)
    decoder = PacketDecoder()
    begin = time.monotonic()
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(fd, termios.TCSANOW)
        attrs = termios.tcgetattr(fd)
        attrs[4] = attrs[5] = termios.B115200
        attrs[2] |= termios.CLOCAL | termios.CREAD
        attrs[2] &= ~termios.HUPCL
        termios.tcsetattr(fd, termios.TCSANOW, attrs)
        # Reset USB framing, not SC64 configuration or cartridge RAM.
        reset_link(fd)
        request = b"CMDX" + struct.pack(">II", message, 0)
        assert os.write(fd, request) == len(request)
        while time.monotonic() - begin < timeout:
            ready, _, _ = select.select(
                [fd], [], [], min(0.1, max(0, timeout - (time.monotonic() - begin)))
            )
            if not ready:
                continue
            try:
                data = os.read(fd, 65536)
            except BlockingIOError:
                continue
            for packet in decoder.feed(data):
                reply.feed(packet)
            if reply.acknowledged:
                break
    finally:
        os.close(fd)
    return {
        "message": name,
        "port": port,
        "SC64_command_accepted": reply.bridge,
        "N64_reply": reply.n64,
        "acknowledged": reply.acknowledged,
        "elapsed_seconds": time.monotonic() - begin,
        "packets": reply.packets,
        "debug_bytes_drained": reply.debug_bytes,
        "resync_bytes": decoder.discarded_bytes,
    }


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--port", required=True)
    p.add_argument("--message", choices=MESSAGES, default="ping")
    p.add_argument("--timeout", type=float, default=10)
    p.add_argument("--output", type=Path)
    a = p.parse_args()
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from hardware.cartridge_lock import CartridgeLock

    with CartridgeLock(a.port, "AUX " + a.message):
        result = exchange(a.port, a.message, a.timeout)
    if a.output:
        a.output.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))
    if not result["acknowledged"]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
