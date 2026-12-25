#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["pyserial>=3.5,<4", "esptool==5.7.0"]
# ///
"""Tests tools/cyd.py against build/fake_device (`make fake`): the firmware's own console and
effects behind a pseudo-terminal that can lose and damage bytes."""

import concurrent.futures
import contextlib
import hashlib
import io
import os
import pathlib
import random
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import unittest.mock
import zlib

import serial

import cyd

ROOT = pathlib.Path(__file__).resolve().parent.parent
FAULTS = 400  # in a million bytes: about a third of the 1 KB packets arrive damaged


@contextlib.contextmanager
def fake_device(faults: int = 0):
    process = subprocess.Popen([ROOT / "build/fake_device", str(faults)], stdout=subprocess.PIPE, text=True)
    try:
        yield process.stdout.readline().strip()
    finally:
        process.kill()
        process.wait()
        process.stdout.close()


def run(port: str, *args: str) -> subprocess.CompletedProcess:
    env = {**os.environ, "CYD_PORT": port}
    return subprocess.run([sys.executable, ROOT / "tools/cyd.py", *args], env=env, capture_output=True, text=True, timeout=100)


def read_png(path: pathlib.Path) -> tuple[int, int, bytes]:
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    at, pixels, size = 8, b"", (0, 0)
    while at < len(data):
        length, kind = struct.unpack_from(">I4s", data, at)
        body = data[at + 8 : at + 8 + length]
        assert zlib.crc32(kind + body) == struct.unpack_from(">I", data, at + 8 + length)[0]
        if kind == b"IHDR":
            size = struct.unpack_from(">II", body)
        elif kind == b"IDAT":
            pixels += body
        at += length + 12
    return *size, zlib.decompress(pixels)


class Commands(unittest.TestCase):
    def test_a_run_on_a_good_line(self):
        with fake_device() as port, tempfile.TemporaryDirectory() as folder:
            a, b = pathlib.Path(folder, "a.png"), pathlib.Path(folder, "b.png")
            done = run(port, "run", "time", "fx rings", "wait 2.5", f"shot {a}", "tap 160 120", f"shot {b} 2", "bench 200", "flip", "info", "effects")
            self.assertEqual(done.returncode, 0, done.stderr)
            for expected in ("certain", "taps 1 last 160,120", "flips 1", "arena"):
                self.assertIn(expected, done.stdout)
            width, height, pixels = read_png(a)
            self.assertEqual((width, height, len(pixels)), (320, 240, 240 * 961))
            self.assertGreater(len({pixels[i : i + 3] for i in range(1, 961, 3)}), 4)
            self.assertEqual(read_png(b)[:2], (640, 480))

    def test_texts_and_transitions(self):
        with fake_device() as port, tempfile.TemporaryDirectory() as folder:
            path = pathlib.Path(folder, "text.png")
            done = run(port, "run", "wait 1", "text 'CYBER CYBER CYBER'", "wait 0.8", f"shot {path}", "info", "wait 1.5", "wait 1", "next iris", "wait 0.2", "info")
            self.assertEqual(done.returncode, 0, done.stderr)
            self.assertIn("over flash", done.stdout)
            self.assertIn("over iris", done.stdout)
            pixels = read_png(path)[2]
            self.assertEqual(pixels[1:4], bytes([0xF7, 0xEF, 0x18]))  # the logo's yellow, in RGB565
            self.assertEqual({pixels[i + 1 : i + 4] for i in range(961 * 40, 961 * 41 - 1, 3)}, {b"\0\0\0", pixels[1:4]})
            self.assertEqual(run(port, "next sideways").returncode, 1)

    def test_a_failure_stops_the_run(self):
        with fake_device() as port:
            done = run(port, "run", "tap 1000 5", "flip")
            self.assertEqual(done.returncode, 1)
            self.assertIn("tap <x 0-319>", done.stderr)
            self.assertIn("flips 0", run(port, "info").stdout)

    def test_touch_shows_taps_as_they_come(self):
        with fake_device() as port:
            done = run(port, "run", "touch 1", "info")
            self.assertEqual(done.returncode, 0, done.stderr)
            self.assertIn("touching for 1 s\ntap 0\ntap 1\ntap 2\ntap 3\ntap 4\n$ info", done.stdout)
            self.assertEqual(run(port, "touch", "0").returncode, 1)

    def test_reboot_waits_for_the_firmware(self):
        with fake_device() as port:
            done = run(port, "run", "tap 1 1", "reboot", "info")
            self.assertEqual(done.returncode, 0, done.stderr)
            self.assertIn("taps 0", done.stdout)


class BadLine(unittest.TestCase):
    def test_taps_happen_exactly_once(self):
        with fake_device(FAULTS * 5) as port:
            device = cyd.Cyd(cyd.open_port(port))
            device.connect()
            for i in range(60):
                device.request(f"tap {i} 7", patience=0.15)
            info = device.request("info", patience=0.15)
            self.assertIn("taps 60 last 59,7", info)
            self.assertGreater(device.retries, 0)
            device.port.close()

    def test_pictures_arrive_whole(self):
        with fake_device(FAULTS) as port:
            device = cyd.Cyd(cyd.open_port(port))
            device.connect()
            picture = device.shot()  # checks the device's CRC-32
            self.assertEqual(len(picture), 512 + 320 * 240)
            self.assertGreater(device.retries, 0)
            device.port.close()

    def test_touch_ends(self):
        with fake_device(FAULTS * 5) as port:
            done = run(port, "touch", "2")
            self.assertEqual(done.returncode, 0, done.stderr)
            self.assertIn("tap ", done.stdout)

    def test_bench_shows_every_effect(self):
        with fake_device(FAULTS) as port:
            done = run(port, "bench", "100")
            self.assertEqual(done.returncode, 0, done.stderr)
            effects = run(port, "effects").stdout.split()
            self.assertEqual([line.split()[0] for line in done.stdout.splitlines()], effects)


class Board(serial.Serial):
    """The serial port of a CYD whose DTR and RTS drive its reset and boot pins, over a real one."""

    def __init__(self, path: str, state: str = "running"):
        self.state, self.resets, self.bootloaders = state, 0, 0
        super().__init__(None)
        self.port, self.timeout = path, 0.05
        self.lines = {"dtr": False, "rts": False}

    def move(self, line: str, on: bool) -> None:
        self.lines[line] = on
        dtr, rts = self.lines["dtr"], self.lines["rts"]
        if rts and not dtr:
            self.state = "in reset"
        elif self.state == "in reset":
            self.state = "bootloader" if dtr and not rts else "running"
            self.resets += 1
            self.bootloaders += self.state == "bootloader"

    def _update_dtr_state(self):
        self.move("dtr", self._dtr_state)

    def _update_rts_state(self):
        self.move("rts", self._rts_state)

    cts = dsr = ri = cd = property(lambda self: False)

    def read(self, size=1):
        data = super().read(size)
        return data if self.state == "running" else b""

    def write(self, data):
        return super().write(data) if self.state == "running" else len(data)


@contextlib.contextmanager
def bridge(board: Board):
    """Esptool's RFC 2217 bridge, as its own main loop runs it, for one connection."""
    from esp_rfc2217_server.redirector import Redirector

    board.open()
    board.dtr = board.rts = False
    server = socket.create_server(("127.0.0.1", 0))

    def serve():
        client, _ = server.accept()
        board.rts = True
        board.dtr = True
        redirector = Redirector(board, client)
        with contextlib.suppress(OSError):
            redirector.shortcircuit()
        client.close()
        board.dtr = False
        board.rts = False

    thread = threading.Thread(target=serve, daemon=True)
    thread.start()
    yield f"rfc2217://127.0.0.1:{server.getsockname()[1]}"
    thread.join(10)
    server.close()
    board.close()


class Bridge(unittest.TestCase):
    def test_opening_leaves_the_board_running(self):
        with fake_device() as port:
            board = Board(port)
            with bridge(board) as url:
                board.resets = 0
                device = cyd.Cyd(cyd.open_port(url))
                device.connect()
                self.assertEqual((board.state, board.bootloaders), ("running", 0))
                self.assertLessEqual(board.resets, 1)  # the bridge's own, as it takes the connection
                device.request("tap 1 2")
                self.assertEqual(len(device.shot()), 512 + 320 * 240)
                device.port.close()
            self.assertEqual((board.state, board.bootloaders), ("running", 0))

    def test_a_board_in_its_bootloader_is_restarted(self):
        with fake_device() as port:
            board = Board(port)
            with bridge(board) as url:
                opened = cyd.open_port(url)
                board.state = "bootloader"
                with contextlib.redirect_stdout(io.StringIO()):
                    cyd.Cyd(opened).connect()
                self.assertEqual(board.state, "running")
                opened.close()
            self.assertEqual(board.state, "running")


class Chip:
    """Esptool's helper as seen by backup(), with a line that loses bytes and whole packets."""

    ESP_CMDS = {"READ_FLASH": 0xD2}

    def __init__(self, content: bytes, seed: int, faults: float):
        self.content, self.random, self.faults = content, random.Random(seed), faults
        self.reading, self.sent, self.answers, self.blocks = None, 0, [], []
        self.reads, self.stop_at = 0, None
        self._port = unittest.mock.Mock()

    def check_command(self, _name, code, args):
        assert code == 0xD2 and self.reading is None
        offset, length, size, in_flight = struct.unpack("<IIII", args)
        assert size == 1024 and in_flight == 1
        self.reads += 1
        if self.reads == self.stop_at:
            raise OSError("the cable came off")
        self.blocks.append(offset // cyd.BLOCK)
        self.reading, self.sent = self.content[offset : offset + length], 0
        self.next()

    def next(self):
        if self.sent >= len(self.reading):
            self.answers.append(hashlib.md5(self.reading).digest())
            self.reading = None
            return
        packet = self.reading[self.sent : self.sent + 1024]
        self.sent += 1024
        kind = self.random.random() / self.faults if self.faults else 1
        if kind < 0.3:
            return  # lost
        if kind < 0.6:
            packet = packet[:500] + packet[526:]
        elif kind < 1:
            packet = packet[:700] + bytes([packet[700] ^ 4]) + packet[701:]
        self.answers.append(packet)

    def read(self):
        if not self.answers:
            raise RuntimeError("Timed out waiting for packet")
        return self.answers.pop(0)

    def write(self, data):
        received = struct.unpack("<I", data)[0]
        if self.reading is not None and received >= self.sent:
            self.next()

    def flush_input(self):
        self.answers.clear()

    def sync(self):
        if self.reading is not None:
            raise RuntimeError("still reading")

    def flash_md5sum(self, offset, length):
        if self.reading is not None or (self.faults and self.random.random() < 0.1):
            raise RuntimeError("Timed out waiting for packet")
        return hashlib.md5(self.content[offset : offset + length]).hexdigest().upper()


class Backup(unittest.TestCase):
    def test_a_bad_line_and_going_on(self):
        size = 8 * cyd.BLOCK
        content = bytearray(b"\xff" * size)
        content[: 2 * cyd.BLOCK] = random.Random(1).randbytes(2 * cyd.BLOCK)
        content[5 * cyd.BLOCK + 5000 : 5 * cyd.BLOCK + 9000] = random.Random(2).randbytes(4000)
        chip = Chip(bytes(content), seed=3, faults=0.05)
        with (
            unittest.mock.patch.object(cyd, "FLASH_BYTES", size),
            unittest.mock.patch.object(cyd.time, "sleep"),
            unittest.mock.patch("esptool.cmds.attach_flash"),
            contextlib.redirect_stdout(io.StringIO()),
            tempfile.TemporaryDirectory() as folder,
        ):
            path = pathlib.Path(folder, "flash.bin")
            chip.stop_at = 30  # in the second block
            with self.assertRaises(OSError):
                cyd.backup(chip, path)
            self.assertFalse(path.exists())
            self.assertEqual(set(chip.blocks), {0, 1})
            chip.blocks, chip.reading = [], None
            chip.answers.clear()
            cyd.backup(chip, path)
            self.assertEqual(path.read_bytes(), content)
            self.assertEqual(set(chip.blocks), {1, 5})  # not the first again, and no blank ones
            with self.assertRaises(cyd.Failure):
                cyd.backup(chip, path)  # never over a finished one


class Images(unittest.TestCase):
    def test_only_merged_images_are_taken(self):
        with tempfile.TemporaryDirectory() as folder:
            path = pathlib.Path(folder, "image.bin")
            good = bytearray(b"\xff" * 0x12000)
            good[0x1000] = good[0x10000] = 0xE9
            good[0x8000:0x8002] = b"\xaa\x50"
            path.write_bytes(good)
            self.assertEqual(cyd.load_image(str(path)), good)
            app = pathlib.Path(folder, "app.bin")
            app.write_bytes(good[0x10000:] * 9)
            with self.assertRaises(cyd.Failure):
                cyd.load_image(str(app))


def main() -> int:
    """Runs the tests side by side, as most of their time is waiting."""
    tests = [t for suite in unittest.defaultTestLoader.loadTestsFromModule(sys.modules[__name__]) for t in suite]
    # This one replaces parts of modules, and the image test is instant: both go last, on their own.
    alone = [t for t in tests if isinstance(t, (Backup, Images))]
    began = time.monotonic()
    failed = False

    def run_one(test):
        result = unittest.TestResult()
        test.run(result)
        return test, result

    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        results = list(pool.map(run_one, [t for t in tests if t not in alone]))
    results += [run_one(t) for t in alone]
    for test, result in results:
        print("passed" if result.wasSuccessful() else "FAILED", test.id())
        for _, trace in result.failures + result.errors:
            failed = True
            print(trace)
    print(f"{len(results)} tests in {time.monotonic() - began:.1f} s")
    return failed


if __name__ == "__main__":
    sys.exit(main())
