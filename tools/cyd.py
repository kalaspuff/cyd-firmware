#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["pyserial>=3.5,<4", "esptool==5.7.0"]
# ///
"""Talks to the CYD over its serial port, given as CYD_PORT: a device, or any URL that pyserial takes.

  export CYD_PORT=/dev/ttyUSB0                 # or rfc2217://host:2217
  tools/cyd.py info
  tools/cyd.py run 'time' 'fx rings' 'wait 2' 'shot a.png' 'tap 160 120' 'shot b.png'

Connecting can take long, so `run` does several commands, each quoted, in one go and stops at the
first that fails. Commands:

  info                version, frames per second, memory, why it last started
  shot FILE.png [N]   save what the display shows, enlarged N times
  tap X Y             tap the screen (0-319, 0-239)
  fx NAME|next        play an effect; `effects` lists them
  next [TRANSITION]   play the next effect: iris, blinds, wipe, tiles, dissolve, cube, or flash for a text
  alert [MINUTES]     announce the next talks now, as if they started in 10 minutes
  text [TEXT]         show a text over the effect (the console's `flash`, which is another thing here)
  bench [MS|last]     time each effect for MS milliseconds (2000), or show the last result again
  time [UNIX]         set the clock to this computer's, or to the time given
  touch SECONDS       show each tap as it comes: where, how firm, how many samples of 5 ms, and
                      touches that didn't count. `touch` alone shows what the panel reads at the
                      edges, and four numbers (left right top bottom) set that.
  wait SECONDS        let it run
  log [SECONDS]       show what it prints, until Ctrl-C or for that long
  flash [IMAGE]       write a merged image (default: the one that `pio run` built), and set the clock.
                      `flash latest` downloads the newest release. Settings are kept.
  backup FILE.bin     read the whole flash. Run it again to go on where it stopped.
  crash panic|hang    crash it, or stop its drawing, to see that it recovers. Use it in `run`, as
                      connecting may restart it once more: run 'crash panic' 'wait 5' wifi info
  anything else       goes to the device's console as it is: flip, reboot, light 50, help...

CYD_BAUD is the speed for flash and backup (230400).
"""

import binascii
import contextlib
import functools
import hashlib
import io
import os
import pathlib
import random
import re
import shlex
import struct
import sys
import time
import urllib.request
import zlib

import serial

CONSOLE_BAUD = 460800
FLASH_BAUD = int(os.environ.get("CYD_BAUD", "230400"))
FLASH_BYTES = 4 * 1024 * 1024
BLOCK = 64 * 1024
# The settings' partition, nvs, in partitions.csv: the merged image has only padding there.
SETTINGS = (0x9000, 0xE000)
RELEASE = "https://github.com/kalaspuff/cyd-firmware/releases/download/latest/"
IMAGE = pathlib.Path(__file__).resolve().parent.parent / ".pio/build/cyd/firmware.factory.bin"
MAGIC = bytes([0xA5, 0x5A, 0xC3, 0x3C])
W, H = 320, 240


class Failure(Exception):
    pass


def crc16(data: bytes) -> int:
    return binascii.crc_hqx(data, 0xFFFF)


def unpack(data: bytes) -> bytes:
    out, i = bytearray(), 0
    while i < len(data):
        c = data[i]
        if c < 128:
            out += data[i + 1 : i + 2 + c]
            i += c + 2
        else:
            out += data[i + 1 : i + 2] * (c - 125)
            i += 2
    return bytes(out)


def png(picture: bytes, scale: int = 1) -> bytes:
    """A PNG of a shot: 256 RGB565 colors and then the canvas."""
    colors = []
    for (c,) in struct.iter_unpack("<H", picture[:512]):
        r, g, b = c >> 11, c >> 5 & 63, c & 31
        colors.append(bytes((r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)) * scale)
    rows = []
    for y in range(H):
        row = picture[512 + y * W : 512 + (y + 1) * W]
        rows.append((b"\0" + b"".join(colors[p] for p in row)) * scale)

    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    header = struct.pack(">IIBBBBB", W * scale, H * scale, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b"")


def open_port(url: str) -> serial.SerialBase:
    """Opens the port so that the board just goes on running.

    The board's reset and boot pins hang on DTR and RTS: with both on or both off it runs, RTS alone
    holds it in reset, and DTR alone takes it to the bootloader at the next reset. Opening a local
    port switches both on, so they stay on.
    """
    remote = url.lower().startswith("rfc2217:")
    if remote and "ign_set_control" not in url:
        url += ("&" if "?" in url else "?") + "ign_set_control"  # esptool's bridge doesn't answer those
    port = serial.serial_for_url(url, do_not_open=True)
    port.baudrate = CONSOLE_BAUD
    port.timeout = 0.02
    if remote:
        # Esptool's bridge switches both on by itself, and takes a DTR from us as the wish for the
        # bootloader. This keeps pyserial from sending one.
        port.dsrdtr = True
    port.open()
    return port


class Cyd:
    """The console's program side: see src/core/console.h."""

    def __init__(self, port: serial.SerialBase, show_log: bool = False):
        self.port = port
        self.show_log = show_log
        self.seq = random.randrange(1, 100_000_000)
        self.buffer = b""
        self.retries = 0

    # --- lines

    def read_lines(self) -> list[bytes]:
        self.buffer += self.port.read(4096 if self.port.in_waiting > 1 else 1)
        *lines, self.buffer = self.buffer.split(b"\n")
        return [line.strip(b"\r") for line in lines]

    def drain(self) -> None:
        self.port.reset_input_buffer()
        self.buffer = b""

    def send(self, command: str) -> int:
        self.seq += 1
        self.write_frame(command)
        return self.seq

    def write_frame(self, command: str) -> None:
        body = f"{self.seq} {command}".encode()
        self.port.write(b"~%04x %s\n" % (crc16(body), body))

    def answer(self, line: bytes) -> str | None:
        """The text of an undamaged line that answers the current command."""
        at = line.rfind(b"~")
        if at >= 0 and re.fullmatch(rb"~[0-9a-f]{4} \d+ .*", line[at:], re.S):
            body = line[at + 6 :]
            if int(line[at + 1 : at + 5], 16) == crc16(body):
                seq, _, text = body.partition(b" ")
                return text.decode(errors="replace") if int(seq) == self.seq else None
        elif self.show_log and line:
            print("  |", line.decode(errors="replace"))
        return None

    def request(self, command: str, patience: float = 1.0, attempts: int = 10) -> list[str]:
        """Runs a command and returns the lines of its answer. The device does it once, however
        often it has to be asked. Patience is how long the next line may take."""
        self.send(command)
        for attempt in range(attempts):
            if attempt:
                self.retries += 1
                self.write_frame(command)
            lines: list[str] = []
            quiet_since = time.monotonic()
            while time.monotonic() - quiet_since < patience:
                done = None
                for line in self.read_lines():
                    text = self.answer(line)
                    if text is None:
                        continue
                    quiet_since = time.monotonic()
                    if text.startswith("err "):
                        raise Failure(f"{command}: {text[4:]}")
                    if re.fullmatch(r"ok \d+", text):
                        done = int(text[3:])
                    else:
                        lines.append(text)
                if done is not None:
                    if done == len(lines):
                        return lines
                    break  # a line got lost
        raise Failure(f"no answer to '{command}'")

    def connect(self) -> None:
        """Waits until the firmware answers, and restarts the board if it doesn't."""
        for reset in (False, True):
            if reset:
                print("no answer, restarting the board")
                self.port.dtr = False
                self.port.rts = True
                time.sleep(0.15)
                self.port.rts = False
            with contextlib.suppress(Failure):
                self.request("time", patience=0.5, attempts=12)
                return
        raise Failure("the board doesn't answer, even after a restart: does it run this firmware?")

    # --- pictures

    def shot(self) -> bytes:
        for _ in range(4):
            size, crc = self.request("shot")[0].split()
            picture = self.pull(int(size))
            with contextlib.suppress(Failure):
                self.request("resume")
            if picture is not None and zlib.crc32(picture) == int(crc, 16):
                return picture
            self.retries += 1
        raise Failure("the picture didn't arrive in one piece")

    def pull(self, size: int) -> bytes | None:
        picture = b""
        number = 0
        while len(picture) < size:
            self.send(f"pull {number}")
            for attempt in range(25):
                if attempt:
                    self.retries += 1
                    self.write_frame(f"pull {number}")
                part = self.packet(number, len(picture))
                if part is not None:
                    break
            else:
                return None
            if not part:
                return None
            picture += part
            number += 1
        return picture

    def packet(self, number: int, offset: int) -> bytes | None:
        """The packet, or None when it doesn't come or is damaged; b'' when the device refuses."""
        self.buffer = b""
        asked = heard = time.monotonic()
        while (now := time.monotonic()) - asked < 1.5:
            if self.buffer and now - heard > 0.15:
                return None  # the rest got lost
            more = self.port.read(self.port.in_waiting or 1)
            if not more:
                continue
            heard = time.monotonic()
            self.buffer += more
            for line in self.buffer.split(b"\n")[:-1]:
                if line.startswith(b"~") and (self.answer(line) or "").startswith("err"):
                    return b""
            while (at := self.buffer.find(MAGIC)) >= 0 and len(self.buffer) >= at + 16:
                n, length, start, crc = struct.unpack_from("<HHII", self.buffer, at + 4)
                end = at + 16 + length
                if length <= 1008 and len(self.buffer) < end:
                    break
                body = self.buffer[at + 16 : end]
                if length <= 1008 and zlib.crc32(self.buffer[at + 4 : at + 12] + body) == crc:
                    if (n, start) == (number, offset):
                        self.buffer = b""
                        return unpack(body)
                    self.buffer = self.buffer[end:]  # one from before, that came late
                else:
                    self.buffer = self.buffer[at + 4 :]
        return None

    # --- commands

    def do(self, words: list[str]) -> None:
        name, args = words[0], words[1:]
        method = getattr(self, "do_" + name, None)
        if method:
            method(*args)
            return
        for line in self.request(" ".join(words)):
            print(line)
        if name == "reboot":
            self.connect()

    def do_shot(self, path: str, scale: str = "1") -> None:
        began = time.monotonic()
        before = self.retries
        picture = self.shot()
        pathlib.Path(path).write_bytes(png(picture, int(scale)))
        print(f"{path}: {time.monotonic() - began:.1f} s, {self.retries - before} retries")

    def do_text(self, *words: str) -> None:
        self.request(" ".join(("flash", *words)))

    def do_wait(self, seconds: str) -> None:
        end = time.monotonic() + float(seconds)
        while time.monotonic() < end:
            for line in self.read_lines():
                self.answer(line)

    def do_touch(self, *args: str) -> None:
        if len(args) != 1:
            for line in self.request(" ".join(("touch", *args))):
                print(line)
            return
        # Lines come whenever someone taps, so they are shown at once rather than when all are there.
        command = f"touch {args[0]}"
        self.send(command)
        shown, began = 0, time.monotonic()
        asked = began
        while (now := time.monotonic()) - began < float(args[0]) + 5:
            if not shown and now - asked > 1:
                self.write_frame(command)
                asked = now
            for line in self.read_lines():
                text = self.answer(line)
                if text is None:
                    continue
                if text.startswith("err "):
                    raise Failure(f"{command}: {text[4:]}")
                if re.fullmatch(r"ok \d+", text):
                    if int(text[3:]) > shown:
                        print(f"({int(text[3:]) - shown} more lines got lost on the way)")
                    return
                shown += 1
                print(text)
        if not shown:
            raise Failure(f"no answer to '{command}'")

    def do_log(self, seconds: str = "inf") -> None:
        end = time.monotonic() + float(seconds)
        while time.monotonic() < end:
            for line in self.read_lines():
                print(line.decode(errors="replace"), flush=True)

    def do_time(self, unix: str | None = None) -> None:
        for _ in range(8):
            if unix is None:
                time.sleep(1 - time.time() % 1)
            asked = time.monotonic()
            self.request(f"time {unix or round(time.time())}")
            if unix or time.monotonic() - asked < 0.5:
                break  # else it had to be repeated, and is late
        now, trust = self.request("time")[0].split()
        print(time.strftime("%Y-%m-%d %H:%M:%S UTC", time.gmtime(int(now))), trust)

    def do_bench(self, *args: str) -> None:
        if args != ("last",):
            try:
                self.request(" ".join(("bench", *args)), patience=15, attempts=2)
            except Failure as failure:
                if "no answer" not in str(failure):
                    raise
        for line in self.request("bench last"):  # cheap to repeat until every line is there
            print(line)

    def do_flash(self, image: str | None = None) -> None:
        data = load_image(image)
        with bootloader(self.port) as esp:
            flash(esp, data)
        self.drain()
        self.connect()
        for line in self.request("info")[:1]:
            print(line)
        self.do_time()

    def do_backup(self, path: str) -> None:
        with bootloader(self.port) as esp:
            backup(esp, pathlib.Path(path))
        self.drain()
        self.connect()


# --- flash and backup, through esptool


@contextlib.contextmanager
def bootloader(port: serial.SerialBase, connect_mode: str = "default-reset"):
    """The chip's bootloader, with esptool's helper running on it, and then the firmware again."""
    from esptool.cmds import detect_chip
    from esptool.loader import StubFlasher

    # The older of esptool's two helpers: it also runs in QEMU, so it's the one that was tested.
    StubFlasher.set_stub_subdir("1")
    esp = detect_chip(port, connect_mode=connect_mode)
    try:
        esp = esp.run_stub()
        if FLASH_BAUD != 115200:
            esp.change_baud(FLASH_BAUD)
        yield esp
    finally:
        esp.hard_reset()
        port.baudrate = CONSOLE_BAUD
        port.timeout = 0.02


@functools.lru_cache
def load_image(image: str | None) -> bytes:
    if image == "latest":
        print("downloading the latest release")
        with urllib.request.urlopen(RELEASE + "cyd-firmware.bin", timeout=60) as r:
            data = r.read()
        with urllib.request.urlopen(RELEASE + "cyd-firmware.bin.sha256", timeout=60) as r:
            if hashlib.sha256(data).hexdigest() != r.read().decode().split()[0]:
                raise Failure("the download doesn't match its SHA-256")
    else:
        data = pathlib.Path(image or IMAGE).read_bytes()
    # A merged image for the ESP32 has the bootloader at 0x1000 and the partition table at 0x8000.
    if len(data) <= 0x10000 or data[0x1000] != 0xE9 or data[0x8000:0x8002] != b"\xaa\x50" or data[0x10000] != 0xE9:
        raise Failure("that isn't a merged image, which starts at offset 0 (firmware.factory.bin)")
    return data


def flash(esp, data: bytes) -> None:
    from esptool.cmds import attach_flash, write_flash

    attach_flash(esp)
    low, high = SETTINGS
    if data[low:high].strip(b"\xff"):
        raise Failure("this image brings its own settings, which would replace the device's")
    write_flash(esp, [(0, data[:low]), (high, data[high:])])


def read_block(esp, offset: int, length: int) -> bytes | None:
    """Reads a piece in packets of 1 KB, each sent once the last was acknowledged. None if damaged."""
    try:
        esp.check_command("read flash", esp.ESP_CMDS["READ_FLASH"], struct.pack("<IIII", offset, length, 1024, 1))
        esp._port.timeout = 0.7
        data = b""
        broken = False
        # A short packet spoils this piece, but the chip wants the rest acknowledged before it listens.
        for received in range(1024, length + 1, 1024):
            packet = esp.read()
            broken |= len(packet) != 1024
            data += packet
            esp.write(struct.pack("<I", received))
        digest = esp.read()
        return None if broken or digest != hashlib.md5(data).digest() else data
    except Exception as error:  # esptool raises several kinds, and any of them means: again
        if isinstance(error, (OSError, AttributeError, TypeError)):
            raise
        return None


def recover(esp) -> None:
    """After a packet that never came: acknowledges the rest until the chip listens again."""
    for _ in range(20):
        esp.write(struct.pack("<I", 0x7FFFFFFF))
        time.sleep(0.05)
        esp.flush_input()
        with contextlib.suppress(Exception):
            esp.sync()
            return
    raise Failure("lost the chip; run the same command again to go on")


def backup(esp, path: pathlib.Path) -> None:
    """Only blocks whose MD5 differs from the chip's are read, so blank ones and those from an
    earlier try cost nothing."""
    from esptool.cmds import attach_flash

    attach_flash(esp)
    part = path.with_name(path.name + ".part")
    if path.exists() and not part.exists():
        raise Failure(f"{path} exists already")
    if not part.exists() or part.stat().st_size != FLASH_BYTES:
        part.write_bytes(b"\xff" * FLASH_BYTES)
    retries = 0
    with part.open("r+b") as f:

        def matches(offset: int) -> bool:
            f.seek(offset)
            mine = hashlib.md5(f.read(BLOCK)).hexdigest()
            for attempt in range(6):
                try:
                    return esp.flash_md5sum(offset, BLOCK).lower() == mine
                except Exception:
                    if attempt == 5:
                        raise
                    recover(esp)
            return False

        for offset in range(0, FLASH_BYTES, BLOCK):
            state = "same"
            for _ in range(4):
                if matches(offset):
                    break
                state = "read"
                for at in range(offset, offset + BLOCK, 4096):
                    for attempt in range(30):
                        data = read_block(esp, at, 4096)
                        if data is not None:
                            break
                        retries += 1
                        recover(esp)
                    else:
                        raise Failure(f"can't read {at:#x}; run the same command again to go on, perhaps with a lower CYD_BAUD")
                    f.seek(at)
                    f.write(data)
                f.flush()
            else:
                raise Failure(f"the block at {offset:#x} never matches its MD5")
            print(f"\r{offset + BLOCK >> 10:5} KB  {state}  {retries} retries ", end="", flush=True)
        f.seek(0)
        digest = hashlib.sha256(f.read()).hexdigest()
    part.replace(path)
    print(f"\n{path}: SHA-256 {digest}")


def main() -> int:
    if len(sys.argv) < 2 or sys.argv[1] in ("-h", "--help"):
        print(__doc__)
        return 0
    try:
        words = sys.argv[1:]
        commands = [shlex.split(c) for c in words[1:]] if words[0] == "run" else [words]
        commands = [c for c in commands if c]
        url = os.environ.get("CYD_PORT")
        if not url:
            raise Failure("set CYD_PORT to the serial port, such as /dev/ttyUSB0 or rfc2217://host:2217")
        for c in commands:
            if c[0] == "flash":
                load_image(c[1] if len(c) > 1 else None)  # find out before connecting
        port = open_port(url)
        try:
            cyd = Cyd(port)
            # These work without the firmware, or want everything it says.
            if commands and commands[0][0] not in ("flash", "backup", "log"):
                cyd.connect()
            for c in commands:
                if len(commands) > 1:
                    print("$", shlex.join(c))
                cyd.do(c)
        finally:
            port.close()
    except (Failure, OSError, ValueError, TypeError) as error:
        print(f"cyd: {error}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print()
        return 130
    return 0


if __name__ == "__main__":
    if isinstance(sys.stdout, io.TextIOWrapper):
        sys.stdout.reconfigure(line_buffering=True)
    sys.exit(main())
