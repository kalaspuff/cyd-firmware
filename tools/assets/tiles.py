"""Seamless square textures with smooth edges."""

import numpy as np

from emit import Module
from outlines import FACES
from pictures import DARK, ERASE, Frame, cover, painted
from svg import Svg

LEVELS = 15


def coverage(svg, paint, x, y, unit, w, h):
    return cover(svg, paint, Frame(x, y, unit, unit, w, h), 8).get(1, np.zeros((h, w)))


def ink(svg, change=None):
    """Every shape as ink, but for the dark ones, which erase."""
    dark = {i: ERASE - 1 for i, f in enumerate(painted(svg)) if f == DARK + 1}
    return [None if p is None else min(p, 1) for p in painted(svg, {**dark, **(change or {})})]


def place(tile, a, x, y):
    """Adds a picture to a tile, around its edges."""
    n = len(tile)
    ys, xs = (np.arange(a.shape[0]) + y) % n, (np.arange(a.shape[1]) + x) % n
    tile[np.ix_(ys, xs)] = np.maximum(tile[np.ix_(ys, xs)], a)


def centered(svg, paint, size, tile, cx, cy):
    """Draws a picture so that its longer side is `size` pixels, around (cx, cy)."""
    w, h = svg.size
    unit = max(w, h) / size
    n = size + 2
    place(tile, coverage(svg, paint, w / 2 - n * unit / 2, h / 2 - n * unit / 2, unit, n, n), cx - n // 2, cy - n // 2)


def grow(m, by):
    for _ in range(by):
        m = m | np.roll(m, 1, 0) | np.roll(m, -1, 0) | np.roll(m, 1, 1) | np.roll(m, -1, 1)
    return m


def objects(a, gap):
    """The separate drawings in a picture, as pictures of their own."""
    near = grow(np.pad(a > 0.05, gap + 1), gap)
    label = np.zeros(near.shape, int)
    count = 0
    for y, x in zip(*np.nonzero(near)):
        if label[y, x]:
            continue
        count += 1
        label[y, x] = count
        todo = [(y, x)]
        while todo:
            v, u = todo.pop()
            for q in ((v + 1, u), (v - 1, u), (v, u + 1), (v, u - 1)):
                if near[q] and not label[q]:
                    label[q] = count
                    todo.append(q)
    label = label[gap + 1 : -gap - 1, gap + 1 : -gap - 1]
    result = []
    for i in range(1, count + 1):
        part = np.where(label == i, a, 0)
        ys, xs = np.nonzero(part.any(1))[0], np.nonzero(part.any(0))[0]
        result.append(part[ys[0] : ys[-1] + 1, xs[0] : xs[-1] + 1])
    return sorted(result, key=lambda p: (-p.size, p.shape))


def packed(parts, n, gap):
    """Packs drawings into a tile that wraps around, large ones first and then small ones again
    while there is room."""
    tile = np.zeros((n, n))
    spectrum = np.fft.rfft2

    def add(part):
        m = np.zeros((n, n))
        if max(part.shape) > n - gap:
            return False
        m[: part.shape[0], : part.shape[1]] = grow(np.pad(part > 0.05, 1), 1)[1:-1, 1:-1]
        taken = grow(tile > 0.05, gap)
        meets = np.rint(np.fft.irfft2(spectrum(taken.astype(float)) * np.conj(spectrum(m)), (n, n)))
        free = meets == 0
        if not free.any():
            return False
        # As close to the others as it can be.
        close = np.rint(np.fft.irfft2(spectrum(grow(tile > 0.05, gap + 6).astype(float)) * np.conj(spectrum(m)), (n, n)))
        y, x = np.unravel_index(np.where(free, close, -1).argmax(), (n, n))
        place(tile, part, x, y)
        return True

    left = [p for p in parts if not add(p)]
    for p in [*left, *parts, *parts]:
        add(p)
    return tile


def build(read):
    module = Module("tiles", "Seamless textures of the patterns, squares and icons. CC0, from the 40C3 style guide.")

    def write(name, a):
        n = len(a)
        levels = np.rint(np.clip(a, 0, 1) * LEVELS).astype(int)
        px = module.data("uint8_t", f"{name.lower()}_px", levels.ravel(), 1, n // 2)
        module.define(f"Tile {name}", f"{{{n.bit_length() - 1}, {px}}}", 8, f"{n} x {n}, {round(100 * a.mean())}% ink")

    def icon(name):
        return Svg(read(f"Assets/{name}.svg"))

    for i in range(4):
        svg = icon(f"Patterns/Pattern{i}")
        scale = 0.8
        w, h = (int(np.ceil(v * scale)) for v in svg.size)
        parts = objects(coverage(svg, ink(svg), 0, 0, 1 / scale, w, h), 1)
        write(f"TILE_PATTERN_{i}", packed([p for p in parts if p.size > 40], 128, 3))

    squares = [icon(f"Icons_Deco/Square{k}") for k in (1, 2, 3, 0)]
    a = np.zeros((64, 64))
    for svg, (x, y) in zip(squares, ((16, 16), (48, 16), (16, 48), (48, 48))):
        centered(svg, ink(svg), 26, a, x, y)
    write("TILE_SQUARES", a)

    star = icon("Icons_Deco/Star")
    a = np.zeros((64, 64))
    for x, y in ((16, 16), (48, 48)):
        centered(star, ink(star), 36, a, x, y)
    write("TILE_STARS", a)

    for name, file, size in (
        ("TILE_CROSSES", "Icons_Deco/Square1", 32), ("TILE_DIAMONDS", "Icons_Deco/Square2", 32),
    ):  # fmt: skip
        svg = icon(file)
        a = np.zeros((size, size))
        w, h = svg.size
        a = cover(svg, ink(svg), Frame(0, 0, w / size, h / size, size, size), 8)[1]
        write(name, a)

    for name, file, size in (
        ("TILE_LOGO", "Logos/40C3_Logo_A", 58), ("TILE_CHAOSKNOTEN", "Icons_Deco/Chaosknoten", 60),
        ("TILE_CAT", "Icons_Deco/Icon_Cat", 60), ("TILE_SWIRL", "Icons_Deco/Icon_Swirl", 58),
        ("TILE_HEART", "Icons_Deco/Icon_Blinkenheart", 58), ("TILE_BARBARA", "Citizens/Barbara", 60),
    ):  # fmt: skip
        svg = icon(file)
        a = np.zeros((64, 64))
        centered(svg, ink(svg), size, a, 32, 32)
        write(name, a)

    # The logo's faces, straightened into squares, for the sides of a cube.
    logo = icon("Logos/40C3_Logo_A")
    per = 16
    w, h = (int(np.ceil(v * per)) for v in logo.size)
    m = logo.paint(ink(logo), (0, 0, w / per, h / per), w, h) > 0
    n, ss = 64, 8
    at = (np.arange(n * ss) + 0.5) / (n * ss)
    for face, (_, origin, u, v) in FACES.items():
        gu, gv = np.meshgrid(at, at)
        x, y = (origin[k] + gu * (u[k] - origin[k]) + gv * (v[k] - origin[k]) for k in (0, 1))
        ix, iy = np.clip((x * per).astype(int), 0, w - 1), np.clip((y * per).astype(int), 0, h - 1)
        write(f"FACE_{face}", m[iy, ix].reshape(n, ss, n, ss).mean((1, 3)))
    return module
