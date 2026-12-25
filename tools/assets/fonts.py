"""Jersey 10 and Hack as 1-bit glyphs."""

import freetype as ft
import numpy as np

from emit import Module

LATIN = [*range(0x20, 0x7F), *range(0xA0, 0xAD), *range(0xAE, 0x180)]
EXTRA = [
    0x218, 0x219, 0x21A, 0x21B,  # Romanian
    0x1E9E,  # capital sharp s
    0x2013, 0x2014, 0x2018, 0x2019, 0x201A, 0x201C, 0x201D, 0x201E,
    0x2022, 0x2026, 0x2039, 0x203A, 0x20AC, 0x2122,
    0x2190, 0x2191, 0x2192, 0x2193,
]  # fmt: skip
CHARS = LATIN + EXTRA


def art(text):
    rows = [r for r in text.split() if r]
    return np.array([[c == "#" for c in r] for r in rows], bool)


# What Jersey 10 lacks, in its own manner: strokes of two pixels, corners of one. Each is
# (rows above the baseline at the top edge, bitmap); the advance is the width plus one.
JERSEY_DRAWN = {
    0xFFFD: (10, "######## ######## ##....## ##.##.## #####.## ####..## ####.### ######## ####.### ########"),
    0xA4: (8, "#.....# .#####. .##.##. .##.##. .##.##. .#####. #.....#"),  # currency
    0xA6: (10, "## ## ## ## .. .. ## ## ## ##"),  # broken bar
    0xAC: (6, "###### ###### ....## ....##"),  # not
    0xB1: (9, "..##.. ..##.. ###### ###### ..##.. ..##.. ...... ###### ######"),  # plus-minus
    0xB2: (10, "###. ..## .##. ##.. ####"),
    0xB3: (10, "###. ..## .##. ..## ###."),
    0xB5: (7, "##...## ##...## ##...## ##...## ##...## ####### ###.### ##..... ##....."),  # micro
    0xB9: (10, "## ## .# .# .#"),
    0xBC: (10, "##....#... ##...##... .#...#.... .#..##.... .#..#..... ...##..#.# ...#..##.# ..##..#### ..#.....## .##.....##"),
    0xBD: (10, "##....#... ##...##... .#...#.... .#..##.... .#..#..... ...##.###. ...#....## ..##...##. ..#...##.. .##...####"),
    0xBE: (10, "###....#.. ..##..##.. .##...#... ..##.##... ###..#.... ....##.#.# ....#.##.# ...##.#### ...#....## ..##....##"),
    0x138: (7, "##..## ##.##. ####.. #####. ##.### ##..## ##..##"),  # kra
    0x149: (10, "##....... ##....... .#....... #..##.##. ...#####. ...##..## ...##..## ...##..## ...##..## ...##..##"),
    0x166: (10, "###### ###### ..##.. ..##.. ###### ###### ..##.. ..##.. ..##.. ..##.."),
    0x167: (9, "..#.. .##.. .##.. ##### .##.. ##### .##.. .#### ..###"),
    0x17F: (10, "..### .#### .##.. .##.. ####. ####. .##.. .##.. .##.. .##.."),  # long s
    0x2190: (8, "...##... ..##.... .##..... ######## ######## .##..... ..##.... ...##..."),
    0x2191: (9, "...##... ..####.. .######. ##.##.## #..##..# ...##... ...##... ...##... ...##..."),
    0x2192: (8, "...##... ....##.. .....##. ######## ######## .....##. ....##.. ...##..."),
    0x2193: (9, "...##... ...##... ...##... ...##... #..##..# ##.##.## .######. ..####.. ...##..."),
}

# Letters Jersey 10 lacks, built as (base, a letter with the mark, that letter's base).
JERSEY_MARKED = {
    "Ĉ": "CÊE", "ĉ": "cêe", "Ĝ": "GÊE", "ĝ": "gêe", "Ĥ": "HÊE", "ĥ": "hÊE", "Ĵ": "JÊE", "ĵ": "ȷêe",
    "Ŝ": "SÊE", "ŝ": "sêe", "Ĕ": "EĂA", "ĕ": "eăa", "Ĭ": "IĂA", "ĭ": "ıăa", "Ŏ": "OĂA", "ŏ": "oăa",
    "Ĩ": "IÑN", "ĩ": "ıñn", "Ũ": "UÑN", "ũ": "uñn", "Ţ": "TŞS", "ţ": "tşs",
}  # fmt: skip


def unpack(slot):
    b = slot.bitmap
    if not b.rows or not b.width:
        return np.zeros((0, 0), bool)
    return np.unpackbits(np.array(b.buffer, np.uint8).reshape(b.rows, b.pitch), axis=1)[:, : b.width].astype(bool)


def trim(m, x, top):
    """Cuts empty edges off a bitmap whose top left pixel is at x, top (rows above the baseline)."""
    if not m.any():
        return np.zeros((0, 0), bool), 0, 0
    ys, xs = np.where(m.any(1))[0], np.where(m.any(0))[0]
    return m[ys[0] : ys[-1] + 1, xs[0] : xs[-1] + 1], x + int(xs[0]), top - int(ys[0])


class Placed:
    """Glyphs drawn on one large grid with the baseline between rows 31 and 32."""

    def __init__(self, m, x, top):
        self.grid = np.zeros((48, 48), bool)
        if m.size:
            self.grid[32 - top : 32 - top + m.shape[0], 8 + x : 8 + x + m.shape[1]] = m

    def back(self):
        return trim(self.grid, -8, 32)


def jersey(folder):
    faces = [ft.Face(str(folder / f"jersey-10-{p}-400-normal.ttf")) for p in ("latin", "latin-ext")]
    for f in faces:
        f.set_char_size(0, round(f.units_per_EM / 75 * 64), 72, 72)  # one pixel is 75 units

    def native(cp):
        for f in faces:
            if f.get_char_index(cp):
                f.load_char(cp, ft.FT_LOAD_RENDER | ft.FT_LOAD_TARGET_MONO | ft.FT_LOAD_NO_HINTING)
                s = f.glyph
                return *trim(unpack(s), s.bitmap_left, s.bitmap_top), round(s.linearHoriAdvance / 65536)
        return None

    def marked(base, donor, donor_base):
        bm, bx, btop, adv = native(ord(base))
        dm = native(ord(donor))
        em = native(ord(donor_base))
        mark = Placed(*dm[:3]).grid & ~Placed(*em[:3]).grid
        rows = np.where(Placed(*em[:3]).grid.any(1))[0]
        above = mark[: rows[0]].any()
        mark[rows[0] : rows[-1] + 1] = False  # the donor's letter may be drawn differently
        m, x, top = trim(mark, -8, 32)
        if above:
            top += btop - em[2]
        # Center it, and make room when it is wider than the letter.
        x = bx + round((bm.shape[1] - m.shape[1]) / 2 + 0.01)
        shift = max(0, -x)
        grid = Placed(bm, bx + shift, btop).grid | Placed(m, x + shift, top).grid
        adv = max(adv + shift, x + shift + m.shape[1] + 1)
        return *trim(grid, -8, 32), adv

    glyphs = {}
    for cp in [0xFFFD, *CHARS]:
        c = chr(cp)
        if cp in JERSEY_DRAWN:
            top, rows = JERSEY_DRAWN[cp]
            m = art(rows)
            glyphs[cp] = m, 0, top, m.shape[1] + 1
        elif c in JERSEY_MARKED:
            glyphs[cp] = marked(*JERSEY_MARKED[c])
        elif c in "Ŀŀ":
            m, x, top, adv = native(ord("L" if c == "Ŀ" else "l"))
            grid = Placed(m, x, top).grid
            at = x + (4 if c == "Ŀ" else 3)
            grid[32 - 6 : 32 - 4, 8 + at : 8 + at + 2] = True
            glyphs[cp] = *trim(grid, -8, 32), max(adv, at + 3)
        else:
            glyphs[cp] = native(cp if cp != 0xA0 else 0x20)
            assert glyphs[cp], hex(cp)
    return glyphs


HACK_SIZE = 12
# In the bold these fill up when hinted for crisp stems, so they keep the font's own hints.
HACK_BOLD_OWN = "mM…%‰@Œœ¾½¼™"
HACK_MARKS = {
    ("ÄËÏÖÜŸäëïöüÿ", "AEIOUYaeıouy"): (".#.#.", "##.##"),
    ("ÃÑÕĨŨãñõĩũ", "ANOIUanoıu"): (".#..# #.##.", ".##.# #.##."),
    ("ĂĔĞĬŎŬăĕğĭŏŭ", "AEGIOUaegıou"): ("#...# .###.", "#...# .###."),
    ("ŐŰőű", "OUou"): ("..#.# .#.#.", "..#.# .#.#."),
}
HACK_REPLACEMENT = (9, "###### #....# #.##.# ##..## ####.# ###.## ###### ###.## ######")


def hack(path, bold):
    face = ft.Face(str(path))
    face.set_pixel_sizes(0, HACK_SIZE)

    def load(cp, own=False):
        flags = ft.FT_LOAD_RENDER | ft.FT_LOAD_TARGET_MONO | (0 if own else ft.FT_LOAD_FORCE_AUTOHINT)
        face.load_char(cp, flags)
        s = face.glyph
        m, x, top = trim(unpack(s), s.bitmap_left, s.bitmap_top)
        if x > 0 and x + m.shape[1] > 6:
            x -= 1  # keep a gap to the next letter
        return m, x, top, 7

    glyphs = {0xFFFD: (art(HACK_REPLACEMENT[1]), 0, HACK_REPLACEMENT[0], 7)}
    for cp in CHARS:
        c = chr(cp)
        if cp == 0x1E9E:
            continue  # below
        assert face.get_char_index(cp), hex(cp)
        glyphs[cp] = load(cp, own=bold and c in HACK_BOLD_OWN)
    # Hack has no capital sharp s: this is one, as wide as its B.
    rows = "####. ##.## ##.## ##.## ##.#. ##.## ##.## ##.## ####." if bold else ".####. #....# #...#. #..#.. #...#. #....# #....# #....# #.###."
    m = art(rows)
    glyphs[0x1E9E] = m, 0, m.shape[0], 7
    # At this size the font's dots, tildes, breves and double acutes run together, and some
    # letters with them look the same: draw these marks apart.
    for (left, right), rows in HACK_MARKS.items():
        for c, base in zip(left, right):
            m, x, top, adv = load(ord(base))
            mark = art(rows[bold])
            at = max(0, x + (m.shape[1] - mark.shape[1]) // 2)
            grid = Placed(m, x, top).grid | Placed(mark, at, top + 1 + mark.shape[0]).grid
            glyphs[ord(c)] = *trim(grid, -8, 32), adv
    return glyphs


# Characters that look like one of the font's, and some that take no space.
ALIASES = {
    0x2002: 0x20, 0x2003: 0x20, 0x2007: 0x20, 0x2009: 0x20, 0x200A: 0x20, 0x202F: 0x20,
    0x2010: 0x2D, 0x2011: 0x2D, 0x2012: 0x2013, 0x2015: 0x2014, 0x2212: 0x2013,
    0x201B: 0x2019, 0x2032: 0x2019, 0x201F: 0x201C, 0x2033: 0x201D,
}  # fmt: skip
INVISIBLE = [0xAD, *range(0x200B, 0x2010), 0x2028, 0x2029, 0x2060, 0xFE0E, 0xFE0F, 0xFEFF]


def pack(module, name, glyphs, ascent, line_height, sizes, shown):
    """Adds a Font for each (size, scale)."""
    glyphs = dict(glyphs)
    for cp, same in ALIASES.items():
        glyphs[cp] = glyphs[same]
    for cp in INVISIBLE:
        glyphs[cp] = np.zeros((0, 0), bool), 0, 0, 0
    for size, scale in sizes:
        key = f"{name}_{size}".lower()
        bits, seen, records = bytearray(), {b"": 0}, []
        for cp, (m, x, top, adv) in sorted(glyphs.items()):
            h, w = m.shape
            packed = np.packbits(np.kron(m, np.ones((scale, scale), bool)), axis=1).tobytes() if m.size else b""
            if packed not in seen:
                seen[packed] = len(bits)
                bits += packed
            dy = (ascent - top) * scale if m.size else 0
            values = [cp, seen[packed], w * scale, h * scale, x * scale, dy, adv * scale]
            assert max(values[2:4] + values[6:]) < 256 and all(-128 <= v < 128 for v in values[4:6]), hex(cp)
            records.append("{" + ",".join(map(str, values)) + "}")
        module.data("uint8_t", f"{key}_bits", bits, 1)
        module.records("Glyph", f"{key}_glyphs", records, 16, 6)
        cap = glyphs[ord("H")][2] * scale
        module.define(
            f"Font {name}_{size}",
            f"{{{key}_bits, {key}_glyphs, {len(records)}, {line_height * scale}, {ascent * scale}}}",
            12,
            f"capitals {cap} px high, lines {line_height * scale} px, {len(bits) + 16 * len(records)} bytes",
        )
        shown.append((f"{name}_{size}", cap, line_height * scale, ascent * scale, len(bits) + 16 * len(records)))


def build(folder):
    module = Module("fonts", "Jersey 10 (OFL 1.1) and Hack (MIT and Bitstream Vera): see LICENSE-*.txt.")
    shown = []
    # Lines are set tight: only the tildes on capitals and the cedillas reach into the next one.
    pack(module, "JERSEY", jersey(folder), 13, 16, [(10, 1), (20, 2), (30, 3), (40, 4), (60, 6)], shown)
    pack(module, "HACK", hack(folder / "Hack-Regular.ttf", False), 11, 14, [(HACK_SIZE, 1)], shown)
    pack(module, "HACK_BOLD", hack(folder / "Hack-Bold.ttf", True), 11, 14, [(HACK_SIZE, 1)], shown)
    return module, shown
