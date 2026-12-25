"""The style guide's logos, citizens and icons as pictures: 1 bit where one color will do, else 4."""

from dataclasses import dataclass

import numpy as np

from emit import Module
from svg import Svg

SS = 12  # supersampling
CLEAR = 15
DARK, LIGHT, GREEN, TEAL, LAVENDER, PURPLE, PINK, CORAL, ORANGE, YELLOW = range(10)
COLORS = "Dark Light Green Teal Lavender Purple Pink Coral Orange Yellow Sage Forest Taupe Brown Black White".split()

# Paints are palette index + 1, so that 0 can mean nothing. ERASE cuts through what is below.
ERASE = 0
NEAREST = {
    "#dfeed5": LIGHT, "#ebedf0": LIGHT, "#031202": DARK, "#001300": DARK, "#000000": DARK, "#75b54b": GREEN,
    "#75b44b": GREEN, "#eb6f83": CORAL, "#ea6f82": CORAL, "#f28931": ORANGE, "#fab93e": YELLOW,
    "#eb5d9d": PINK, "#999fcd": LAVENDER,
}  # fmt: skip


def painted(svg, change=None):
    """The file's own colors, but for `change`: {shape: palette index, ERASE - 1 or None}."""
    paint = [NEAREST[f] + 1 for f in svg.fills]
    for i, p in (change or {}).items():
        paint[i] = None if p is None else p + 1
    return paint


def only(svg, paints):
    """Just these shapes: {shape: paint}."""
    return [paints.get(i) for i in range(len(svg.fills))]


@dataclass
class Frame:
    """Where the pixels of a picture lie in its drawing."""

    x: float
    y: float
    sx: float  # units per pixel
    sy: float
    w: int
    h: int


def cover(svg, paint, f, ss=SS):
    """The share of each pixel that each paint covers: {paint: h x w}."""
    a = svg.paint(paint, (f.x, f.y, f.w * f.sx, f.h * f.sy), f.w * ss, f.h * ss)
    a = a.reshape(f.h, ss, f.w, ss)
    return {int(p): (a == p).mean((1, 3)) for p in np.unique(a)}


def fit(svg, paint, height=None, width=None, snap=False):
    """A frame that holds the painted shapes at this height or width. With `snap`, nudges its
    scale and position until the edges of the shapes fall between pixels, so that lines keep even
    widths."""
    x0, y0, x1, y1 = svg.bounds(paint)
    unit = (y1 - y0) / height if height else (x1 - x0) / width
    w, h = max(1, int(np.ceil((x1 - x0) / unit - 0.02))), max(1, int(np.ceil((y1 - y0) / unit - 0.02)))
    f = Frame((x0 + x1) / 2 - w * unit / 2, (y0 + y1) / 2 - h * unit / 2, unit, unit, w, h)
    if not snap:
        return f

    f = Frame(f.x - 2 * unit, f.y - 2 * unit, unit, unit, w + 4, h + 4)
    for axis in "xy":
        f = nudge(svg, paint, f, axis)
    return f


def nudge(svg, paint, f, axis):
    """Moves and scales a frame along one axis, all from one rendering with a margin."""
    size, start, unit = (f.w, f.x, f.sx) if axis == "x" else (f.h, f.y, f.sy)
    margin, ss = 4, 16
    wide = Frame(**{**f.__dict__, axis: start - margin * unit, "w" if axis == "x" else "h": size + 2 * margin})
    fine = (wide.w * ss, wide.h * 4) if axis == "x" else (wide.w * 4, wide.h * ss)
    a = svg.paint(paint, (wide.x, wide.y, wide.w * wide.sx, wide.h * wide.sy), *fine)
    if axis == "y":
        a = a.T
    across = a.shape[0] // 4
    sums = []  # for each paint, the running coverage along the axis, for each row across it
    for p in np.unique(a):
        m = (a == p).reshape(across, 4, -1).mean(1)
        sums.append(np.pad(np.cumsum(m, 1), ((0, 0), (1, 0))))
    best = None
    reach = min(0.04, 1 / size)  # so that the size changes by a pixel at most
    for k in np.linspace(1 - reach, 1 + reach, 33):
        for shift in np.arange(-8, 8) / 16:
            first = size / 2 * (1 - k) + shift * k + margin
            edges = np.clip((first + np.arange(size + 1) * k) * ss, 0, a.shape[1])
            low = np.minimum(edges.astype(int), a.shape[1] - 1)
            blur = 0
            for c in sums:
                share = np.diff(c[:, low] + (c[:, low + 1] - c[:, low]) * (edges - low), axis=1) / (k * ss)
                blur += np.minimum(share, 1 - share).sum()
            blur += abs(k - 1) * 2
            if best is None or blur < best[0] - 1e-6:
                best = blur, k, first - margin
    _, k, first = best
    return Frame(**{**f.__dict__, axis: start + first * unit, "s" + axis: unit * k})


def pick(cov, thin=1.0, paper=1.0):
    """Gives each pixel to the paint that covers most of it. `thin` > 1 favors the dark lines,
    `paper` < 1 favors any paint over none."""
    paints = sorted(cov)
    weight = {0: paper, DARK + 1: thin}
    stack = np.stack([cov[p] * weight.get(p, 1.0) for p in paints])
    return np.array(paints)[stack.argmax(0)]


def crop(a):
    ys, xs = np.where(a.any(1))[0], np.where(a.any(0))[0]
    return a[ys[0] : ys[-1] + 1, xs[0] : xs[-1] + 1], int(xs[0]), int(ys[0])


def subframe(f, x, y, w, h):
    return Frame(f.x + x * f.sx, f.y + y * f.sy, f.sx, f.sy, w, h)


class Pictures:
    def __init__(self, name, about):
        self.module = Module(name, about)
        self.shown = []  # (kind, name, w, h, bytes, note)

    def bitmap_value(self, key, m):
        bits = self.module.data("uint8_t", f"{key}_bits", np.packbits(m, axis=1).tobytes(), 1)
        return f"{{{m.shape[1]}, {m.shape[0]}, {bits}}}"

    def bitmap(self, name, m, note=""):
        self.module.define(f"Bitmap {name}", self.bitmap_value(name.lower(), m), 8, f"{m.shape[1]} x {m.shape[0]}")
        self.shown.append(("Bitmap", name, m.shape[1], m.shape[0], m.shape[0] * ((m.shape[1] + 7) // 8), note))

    def piece(self, name, m, note=""):
        c, x, y = crop(m)
        self.module.define(
            f"Piece {name}", f"{{{x}, {y}, {self.bitmap_value(name.lower(), c)}}}", 12, f"{c.shape[1]} x {c.shape[0]} at {x}, {y}"
        )
        self.shown.append(("Piece", name, c.shape[1], c.shape[0], c.shape[0] * ((c.shape[1] + 7) // 8), note))

    def image_value(self, key, a):
        """a holds paints: palette index + 1, 0 where there is none."""
        v = np.where(a == 0, CLEAR, a - 1).astype(np.uint8)
        assert not ((a - 1) == CLEAR).any()
        if v.shape[1] % 2:
            v = np.pad(v, ((0, 0), (0, 1)), constant_values=CLEAR)
        px = self.module.data("uint8_t", f"{key}_px", (v[:, ::2] << 4 | v[:, 1::2]).tobytes(), 1)
        return f"{{{a.shape[1]}, {a.shape[0]}, {px}}}"

    def image(self, name, a, note=""):
        self.module.define(f"Image {name}", self.image_value(name.lower(), a), 8, f"{a.shape[1]} x {a.shape[0]}")
        self.shown.append(("Image", name, a.shape[1], a.shape[0], a.shape[0] * ((a.shape[1] + 1) // 2), note))


# ------------------------------------------------------------------------------------------ Logos


def logos(read):
    p = Pictures("logos", "The 40C3 logo. CC0, from the 40C3 style guide.")
    cube = Svg(read("Assets/Logos/40C3_Logo_A.svg"))
    faces = {"TOP": [0], "LEFT": [1, 3], "RIGHT": [2, 4]}  # the eye, "40", "C3"
    for height in (200, 96, 48, 24):
        paint = only(cube, dict.fromkeys(range(5), 1))
        f = fit(cube, paint, height, snap=height < 200)
        m, x, y = crop(pick(cover(cube, paint, f)) > 0)
        p.bitmap(f"LOGO_{height}", m, "the cube")
        if height >= 96:
            for face, shapes in faces.items():
                part = pick(cover(cube, only(cube, dict.fromkeys(shapes, 1)), subframe(f, x, y, m.shape[1], m.shape[0])))
                p.piece(f"LOGO_{height}_{face}", part > 0, f"a face of LOGO_{height}")
    text = Svg(read("Assets/Logos/40C3_LogoText_A.svg"))
    for width in (304, 200):
        paint = painted(text)
        f = fit(text, paint, width=width, snap=True)
        m, _, _ = crop(pick(cover(text, paint, f)) > 0)
        p.bitmap(f"LOGO_TEXT_{width}", m, "the cube with MODEL_ CITIZENS")
    return p


# --------------------------------------------------------------------------------------- Citizens


@dataclass
class EyeSpec:
    white: list  # shapes
    pupil: list
    ring: list = ()  # drawn over the white, in the body
    colors: tuple = (LIGHT, DARK, DARK)  # white, pupil, lash


@dataclass
class CitizenSpec:
    file: str
    eyes: list
    skin: int  # the closed lid
    change: dict = None
    thin: float = 1.0
    extra: str = ""  # shapes to add, where {r} is
    radius: dict = None  # this, by height
    twins: bool = False  # the second eye is a copy of the first
    bands: tuple = ()  # colors from top to bottom
    paper: dict = None  # by height, see pick(): keeps thin lines whole in small sizes


CITIZENS = {
    "ADAM": CitizenSpec("Adam", [EyeSpec([1], [3], [2]), EyeSpec([4], [6], [5])], LIGHT),
    "BARBARA": CitizenSpec(
        "Barbara", [EyeSpec([5], [6, 7], colors=(LIGHT, DARK, LIGHT)), EyeSpec([2], [3, 4], colors=(LIGHT, DARK, LIGHT))], DARK
    ),
    "BIP": CitizenSpec(
        "bip",
        [EyeSpec([], [3], colors=(GREEN, GREEN, GREEN)), EyeSpec([], [4], colors=(GREEN, GREEN, GREEN))],
        None,
        paper={96: 0.8, 48: 0.62},
    ),
    "BEP": CitizenSpec("bep", [EyeSpec([4, 5], [5]), EyeSpec([1, 2, 3], [2, 3])], GREEN),
    "MONA": CitizenSpec("Mona", [EyeSpec([19], [21], [20]), EyeSpec([10], [12], [11])], GREEN, thin=1.15),
    "BLAHAJ": CitizenSpec("Blahaj", [EyeSpec([], [4], colors=(LIGHT, LIGHT, LIGHT))], DARK),
    "LUCKY_CAT": CitizenSpec("Luckycat", [EyeSpec([3, 7], [7], [4]), EyeSpec([8, 10], [10], [9])], LIGHT, thin=1.25),
    # Black in the file, and striped in the guide, so that it shows on a dark background.
    "BIG_CAT": CitizenSpec(
        "bigcat",
        [EyeSpec([3], [0]), EyeSpec([4], [2])],
        PINK,
        change={3: ERASE - 1, 4: ERASE - 1},
        extra='<circle cx="94.9" cy="32.1" r="{r}"/><circle cx="113.6" cy="32.4" r="{r}"/>',
        radius={200: 6.1, 96: 6.6, 48: 8.4},
        twins=True,
        bands=(PINK, ORANGE, YELLOW, GREEN, TEAL),
        paper={96: 1.15, 48: 1.3},
    ),
}


def close(body, eye, x, y, skin, around=False):
    """Puts skin where the eye goes, and in the seam around it, or (`around`) all around it."""
    mask = np.zeros(body.shape, bool)
    mask[y : y + eye.shape[0], x : x + eye.shape[1]] = eye
    near = np.pad(mask, 1)
    near = near[1:-1, 1:-1] | near[:-2, 1:-1] | near[2:, 1:-1] | near[1:-1, :-2] | near[1:-1, 2:]
    body[mask | (near & (around | (body == 0)))] = skin + 1


def citizens(read):
    p = Pictures("citizens", "The model citizens. CC0, from the 40C3 style guide.")
    for name, spec in CITIZENS.items():
        source = read(f"Assets/Citizens/{spec.file}.svg")
        eye_shapes = {s for e in spec.eyes for s in [*e.white, *e.pupil]}
        for height in (200, 96, 48):
            if height == 200 or spec.radius:
                svg = Svg(source, spec.extra.format(r=(spec.radius or {}).get(height)))
            everything = painted(svg, spec.change)
            body_paint = [None if i in eye_shapes else v for i, v in enumerate(everything)]
            f = fit(svg, everything, height)
            paper = (spec.paper or {}).get(height, 1.0)
            body = pick(cover(svg, body_paint, f), spec.thin, paper)
            if spec.bands:
                band = np.arange(f.h) * len(spec.bands) // f.h
                body = np.where(body > 0, np.array(spec.bands)[band][:, None] + 1, 0)
            eyes = []
            for i, e in enumerate(spec.eyes):
                key = f"{name}_{height}_eye{i}".lower()
                ink = cover(svg, only(svg, dict.fromkeys(e.pupil, 1)), f)[1]
                pupil, px, py = crop(ink > 0.45 * min(1, paper))
                if i and spec.twins:
                    # The same bitmap at the nearest pixel: at a few pixels, any other looks odd.
                    px, py = px + round((pupil.shape[1] - first[1].shape[1]) / 2), py + round((pupil.shape[0] - first[1].shape[0]) / 2)
                    pupil = first[1]
                if e.white:
                    shapes = {**dict.fromkeys([*e.white, *e.pupil], 1), **dict.fromkeys(e.ring, 0)}
                    white, x, y = crop(cover(svg, only(svg, shapes), f)[1] > 0.5)
                    if i and spec.twins:
                        white, _, dx, dy = first
                        x, y = px - dx, py - dy
                    close(body, white, x, y, spec.skin)
                    px, py = px - x, py - y
                    first = white, pupil, px, py
                    span = [white.shape[1] - pupil.shape[1], white.shape[0] - pupil.shape[0]]
                    value = p.bitmap_value(f"{key}_white", white)
                else:
                    x = y = 0
                    reach = max(1, round(height / 60))
                    if spec.skin is not None:
                        close(body, pupil, px, py, spec.skin, True)
                    span, value = None, "{0, 0, nullptr}"
                if span:
                    # Leave a rim of white, without which stray pixels of it remain.
                    rim_x, rim_y = (max(1, round(v * 0.12)) for v in span)
                    left, right = min(rim_x, px), max(span[0] - rim_x, px)
                    up, down = min(rim_y, py), max(span[1] - rim_y, py)
                else:
                    left, right, up, down = px - reach, px + reach, py - reach, py + reach
                eyes.append(
                    f"{{{value}, {p.bitmap_value(f'{key}_pupil', pupil)}, {x}, {y}, {px}, {py}, {left}, {right}, {up}, {down}, "
                    + ", ".join(f"color::{COLORS[c]}" for c in e.colors)
                    + f", {max(1, round(height / 60))}}}"
                )
            key = f"{name}_{height}"
            p.module.records("Eye", f"{key.lower()}_eyes", eyes, 44, 1)
            before = p.module.bytes
            image = p.image_value(key.lower(), body)
            p.module.define(
                f"Citizen {key}", f'{{"{name.lower()}", {image}, {key.lower()}_eyes, {len(eyes)}}}', 20, f"{f.w} x {f.h}"
            )
            p.shown.append(("Citizen", key, f.w, f.h, p.module.bytes - before, ""))
    return p


# ------------------------------------------------------------------------------------------ Icons

# The guide has keys but no lock: this one has the same flat, square lines as its short key.
LOCK = b"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 80"><g>
<path fill="#75b54b" d="M10,34V10L20,0H44L54,10V34H44V14L40,10H24L20,14V34Z"/>
<path fill="#75b54b" fill-rule="evenodd" d="M0,34H64V80H0Z M27,46V56H29V68H35V56H37V46Z"/></g></svg>"""


@dataclass
class IconSpec:
    file: str
    sizes: tuple  # heights, or widths when wide
    change: dict = None
    shapes: list = None  # only these
    wide: bool = False
    turn: int = 0  # quarter turns to the left
    snap: bool = True
    paper: float = 1.0


# One color: every shape is ink but the ones changed to ERASE - 1.
BITMAPS = {
    "CHAOSKNOTEN": IconSpec("Icons_Deco/Chaosknoten", (200, 96, 48), snap=False),
    "BLINKENROCKET": IconSpec("Boxes/Box_Blinken", (96, 48), change={0: None}),
    "LOCK": IconSpec("", (96, 48, 24)),
    "KEY": IconSpec("Icons_Deco/Icon_KeyShort", (128, 64, 32), wide=True),
    "PHONE": IconSpec("Boxes/Box_BTX", (132, 66, 44, 22), change={0: None}),
    "KEYBOARD": IconSpec("Boxes/Box_Keyboard", (240, 120), turn=-1),
    "MATE": IconSpec("Boxes/Box_Mate", (200, 96, 64), change={0: None}, paper=0.8),
    "TROJAN": IconSpec("Boxes/Box_Trojan", (240, 120, 60), change={0: None, 8: ERASE - 1}, wide=True),
    "BITSPIDER": IconSpec("Icons_Deco/Icon_Bitspider", (96, 48)),
    "STAR": IconSpec("Icons_Deco/Star", (48, 24)),
    "SWIRL": IconSpec("Icons_Deco/Icon_Swirl", (48,), snap=False),
    "ARROW": IconSpec("Icons_Deco/Arrow", (48, 24), wide=True),
    "TICKS": IconSpec("Icons_Deco/Lines0", (96,)),
}
IMAGES = {
    # The boxed rocket, light, with its flame in orange: exchange that color to make it flicker.
    "ROCKET": IconSpec("Boxes/Box_Fairydust", (200, 96, 48), change={0: None, 1: ORANGE}, snap=False),
    "ROCKET_BADGE": IconSpec("Icons_Deco/Fairydust", (96, 48), snap=False),
    "CAT": IconSpec("Icons_Deco/Icon_Cat", (64,), wide=True, paper=0.9),
    "HELLO": IconSpec("Icons_Deco/Icon_HelloThere", (128, 64), wide=True, snap=False),
    "SMILEY": IconSpec("Icons_Deco/Icon_Smiley", (48,), snap=False),
    "TV": IconSpec("Icons_Deco/Icon_TV", (64,)),
    "USB": IconSpec("Icons_Deco/Icon_USB", (48,)),
    "CHAOSPOST": IconSpec("Icons_Deco/Chaospost", (128, 64), wide=True, snap=False),
}


def heart(svg, step_x, step_y, w, h):
    """The Blinkenheart on a grid of whole pixels: every window is w x h."""
    windows = [svg.bounds(only(svg, {i: 1}))[:2] for i in range(len(svg.fills))]
    cells = {(round(x / 9.9), round(y / 15.6)) for x, y in windows}
    assert len(cells) == len(windows)
    m = np.zeros((7 * step_y + h, 12 * step_x + w), bool)
    for x, y in cells:
        m[y * step_y : y * step_y + h, x * step_x : x * step_x + w] = True
    return m


def icons(read):
    p = Pictures("icons", "Icons and decorations. CC0, from the 40C3 style guide.")
    windows = Svg(read("Assets/Icons_Deco/Icon_Blinkenheart.svg"))
    for size, *grid in ((168, 14, 22, 10, 14), (84, 7, 11, 5, 7), (46, 4, 6, 3, 4)):
        p.bitmap(f"BLINKENHEART_{size}", heart(windows, *grid))
    for name, spec in {**BITMAPS, **IMAGES}.items():
        svg = Svg(read(f"Assets/{spec.file}.svg") if spec.file else LOCK)
        paint = painted(svg, spec.change)
        if name in BITMAPS:
            paint = [min(v, 1) if v is not None else None for v in paint]
        for size in spec.sizes:
            f = fit(svg, paint, **{"width" if spec.wide else "height": size}, snap=spec.snap)
            a, _, _ = crop(pick(cover(svg, paint, f), paper=spec.paper))
            a = np.rot90(a, spec.turn)
            if name in BITMAPS:
                p.bitmap(f"{name}_{size}", a > 0)
            else:
                p.image(f"{name}_{size}", a)
    return p
