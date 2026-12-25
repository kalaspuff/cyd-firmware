#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = [
#   "freetype-py==2.5.1",
#   "lxml==6.2.1",
#   "numpy==2.5.5",
#   "pillow==13.0.0",
#   "resvg-py==0.6.0",
#   "shapely==2.2.0",
#   "svgelements==1.9.6",
# ]
# ///
"""Turns the 40C3 style guide into src/assets: fonts, logos, citizens, icons, tiles, outlines. And the CYBER
logo, which is from elsewhere.

    tools/assets/build.py                  # rebuild src/assets
    tools/assets/build.py --only icons     # just one group
    tools/assets/build.py --check          # fail if src/assets isn't what this makes
    tools/assets/build.py --sheets build/sheets   # contact sheets, drawn by the C++ itself

The style guide is downloaded once and checked against a hash, so every run gives the same bytes.
"""

import argparse
import filecmp
import hashlib
import os
import subprocess
import sys
import tempfile
import urllib.request
import zipfile
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import cyber
import fonts
import outlines
import pictures
import tiles
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "src/assets"
URL = "https://events.ccc.de/congress/2026/infos/styleguide/40c3-styleguide-full-v5.zip"
SHA256 = "1b9a210010adcd5e0af1b77a88b4707cef16a6a2e605408f107bb3820453f79b"
# The guide's copy of the Jersey 10 license lacks the font's copyright notice, which the font file has.
LICENSES = [
    ("fonts/jersey-10_License.txt", "LICENSE-Jersey10.txt", "Copyright 2023 The Soft Type Project Authors (https://github.com/scfried/soft-type-jersey)\n\n"),
    ("fonts/Hack-License.txt", "LICENSE-Hack.txt", ""),
]


def style_guide(path):
    if path is None:
        cache = Path(os.environ.get("XDG_CACHE_HOME", Path.home() / ".cache")) / "cyd-firmware"
        path = cache / URL.rsplit("/", 1)[1]
        if not path.exists():
            cache.mkdir(parents=True, exist_ok=True)
            print("Downloading", URL)
            with urllib.request.urlopen(URL, timeout=60) as r:
                data = r.read(50_000_000)
            part = path.with_suffix(".part")
            part.write_bytes(data)
            part.replace(path)
    if hashlib.sha256(path.read_bytes()).hexdigest() != SHA256:
        sys.exit(f"{path} isn't the style guide this was made for: delete it, or update URL and SHA256.")
    return zipfile.ZipFile(path)


def make(job):
    """One generated file. Runs in a process of its own."""
    maker, path = job
    guide = zipfile.ZipFile(path)
    if maker is not fonts.build:
        made = maker(guide.read)
        return getattr(made, "module", made)
    with tempfile.TemporaryDirectory() as t:
        for name in guide.namelist():
            if name.startswith("fonts/") and name.endswith(".ttf"):
                (Path(t) / Path(name).name).write_bytes(guide.read(name))
        return fonts.build(Path(t))[0]


MAKERS = {
    "fonts": fonts.build, "citizens": pictures.citizens, "logos": pictures.logos,
    "icons": pictures.icons, "outlines": outlines.build, "tiles": tiles.build,
    "cyber": cyber.build,
}  # fmt: skip


def build(guide, out, groups):
    with ProcessPoolExecutor(min(4, os.cpu_count() or 1)) as pool:
        modules = list(pool.map(make, [(m, guide.filename) for name, m in MAKERS.items() if name in groups]))
    for m in modules:
        m.write(out)
        print(f"{m.name:10} {m.bytes:7} bytes")
    print(f"{'total':10} {sum(m.bytes for m in modules):7} bytes of flash")
    for source, name, notice in LICENSES:
        (out / name).write_bytes(notice.encode() + guide.read(source).replace(b"\r\n", b"\n"))


def sheets(folder):
    folder.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as t:
        sources = [ROOT / "tools/assets/sheets.cpp", *OUT.glob("*.cpp"), ROOT / "src/core/canvas.cpp", ROOT / "src/core/palette.cpp"]
        subprocess.run(["g++", "-std=c++17", "-O1", f"-I{ROOT / 'src'}", *map(str, sources), "-o", f"{t}/sheets"], check=True)
        subprocess.run([f"{t}/sheets", t], check=True)
        for ppm in sorted(Path(t).glob("*.ppm")):
            Image.open(ppm).save(folder / f"{ppm.stem}.png", optimize=True)
            print(folder / f"{ppm.stem}.png")


def main():
    args = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    args.add_argument("--source", type=Path, help="the style guide's zip, instead of downloading it")
    args.add_argument("--check", action="store_true", help="change nothing, and fail when src/assets is out of date")
    args.add_argument("--only", nargs="+", choices=MAKERS, help="just these groups")
    args.add_argument("--sheets", type=Path, metavar="DIR", help="only draw the contact sheets of src/assets, as PNG")
    args = args.parse_args()
    if args.sheets:
        return sheets(args.sheets)
    guide = style_guide(args.source)
    if not args.check:
        return build(guide, OUT, args.only or MAKERS)
    with tempfile.TemporaryDirectory() as t:
        build(guide, Path(t), args.only or MAKERS)
        stale = [p.name for p in Path(t).iterdir() if not (OUT / p.name).exists() or not filecmp.cmp(p, OUT / p.name, False)]
    if stale:
        sys.exit(f"Out of date: {', '.join(sorted(stale))}. Run tools/assets/build.py.")


if __name__ == "__main__":
    main()
