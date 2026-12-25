"""Polylines: the edges of filled shapes, and the middles of drawn lines."""

import numpy as np
from shapely import affinity
from shapely.geometry import LineString, Polygon
from shapely.ops import unary_union
from svgelements import SVG as Parsed
from svgelements import Path, Shape

import io

from emit import Module
from svg import Svg

UNIT = 16  # coordinates per pixel


# ------------------------------------------------------------------------------- Edges of shapes


def polygons(source, wanted):
    """The filled shapes at these positions in the file, as geometry."""
    shapes = [e for e in Parsed.parse(io.BytesIO(source), reify=True).elements() if isinstance(e, Shape)]
    result = []
    for i in wanted:
        area = Polygon()
        for sub in Path(shapes[i]).as_subpaths():
            sub = Path(sub)
            points = []
            for seg in sub:
                steps = 1 if type(seg).__name__ in ("Line", "Close", "Move") else 24
                points += [seg.point(t / steps) for t in range(steps + 1) if seg.end is not None and seg.start is not None]
            ring = [(p.x, p.y) for p in points]
            if len(ring) > 3:
                area = area.symmetric_difference(Polygon(ring).buffer(0))  # holes wind either way
        result.append(area)
    return result


def edges(geometry, tolerance):
    """Closed rings around the parts of a geometry, outer ones before their holes."""
    rings = []
    parts = getattr(geometry, "geoms", [geometry])
    for part in sorted(parts, key=lambda g: g.bounds[:2]):
        for ring in [part.exterior, *part.interiors]:
            if Polygon(ring).area > 4 * tolerance**2:
                rings.append((np.array(ring.simplify(tolerance).coords)[:-1], True))
    return rings


# ------------------------------------------------------------------------------ Middles of lines


def thin(m):
    """Zhang and Suen's thinning."""
    m = np.pad(m, 1).astype(np.uint8)
    while True:
        changed = False
        for step in (0, 1):
            n = [np.roll(m, s, (0, 1)) for s in ((1, 0), (1, -1), (0, -1), (-1, -1), (-1, 0), (-1, 1), (0, 1), (1, 1))]
            count = sum(n)
            turns = sum((n[i] == 0) & (n[(i + 1) % 8] == 1) for i in range(8))
            a, b = (n[0] * n[2] * n[4], n[2] * n[4] * n[6]) if step == 0 else (n[0] * n[2] * n[6], n[0] * n[4] * n[6])
            gone = (m == 1) & (count >= 2) & (count <= 6) & (turns == 1) & (a == 0) & (b == 0)
            if gone.any():
                m[gone] = 0
                changed = True
        if not changed:
            return m[1:-1, 1:-1].astype(bool)


def trace(shape, width):
    """Splits a skeleton into paths between ends and crossings, then joins them across crossings
    where they go straight on. Returns [(points, closed, (whether the start is loose, the end))]."""
    pixels = {(int(x), int(y)) for y, x in zip(*np.nonzero(thin(shape)))}
    outside = np.argwhere(~np.pad(shape, 1))[:, ::-1] - 1
    around = [(1, 0), (0, 1), (-1, 0), (0, -1), (1, 1), (-1, 1), (-1, -1), (1, -1)]

    def near(p):
        side = [(p[0] + dx, p[1] + dy) for dx, dy in around[:4] if (p[0] + dx, p[1] + dy) in pixels]
        # A diagonal step counts only where there is no way around the corner.
        diagonal = [
            (p[0] + dx, p[1] + dy)
            for dx, dy in around[4:]
            if (p[0] + dx, p[1] + dy) in pixels and (p[0] + dx, p[1]) not in pixels and (p[0], p[1] + dy) not in pixels
        ]
        return side + diagonal

    links = {p: near(p) for p in sorted(pixels)}
    crossing = {p for p, n in links.items() if len(n) > 2}
    # Crossings next to each other are one.
    knot, knots = {}, []
    for p in sorted(crossing):
        if p in knot:
            continue
        group, todo = [], [p]
        knot[p] = len(knots)
        while todo:
            q = todo.pop()
            group.append(q)
            for r in links[q]:
                if r in crossing and r not in knot:
                    knot[r] = len(knots)
                    todo.append(r)
        knots.append(tuple(np.mean(group, 0)))

    paths, seen = [], set()  # [points, knot at the start, knot at the end]

    def walk(p, before):
        points = [p]
        seen.add(p)
        while True:
            onward = [q for q in links[p] if q != before and (q in crossing or q not in seen)]
            if not onward:
                return points, None
            before, p = p, onward[0]
            if p in crossing:
                return points, knot[p]
            seen.add(p)
            points.append(p)

    for c in sorted(crossing):
        for p in links[c]:
            if p not in crossing and p not in seen:
                points, end = walk(p, c)
                paths.append([[knots[knot[c]], *points] + ([knots[end]] if end is not None else []), knot[c], end])
    for p in sorted(pixels - crossing):
        if p not in seen and len(links[p]) <= 1:
            points, end = walk(p, None)
            paths.append([points + ([knots[end]] if end is not None else []), None, end])
    loops = []
    for p in sorted(pixels - crossing):
        if p not in seen:
            loops.append((np.array(walk(p, None)[0], float), True, (False, False)))

    def length(points):
        return np.hypot(*np.diff(np.array(points, float), axis=0).T).sum() if len(points) > 1 else 0

    def heading(points):
        a = np.array(points, float)
        far = a[min(len(a) - 1, int(1.5 * width))]
        d = far - a[0]
        return d / (np.hypot(*d) or 1)

    # Stubs that thinning leaves in corners: short ones, and those that run into the tip of a
    # sharp corner, where the shape tapers. A line that really ends there is as wide as elsewhere.
    def stub(q):
        n = length(q[0])
        if (q[1] is None) == (q[2] is None):
            return False
        inward = q[0] if q[1] is None else q[0][::-1]
        near_tip = np.array(inward[min(len(inward) - 1, round(0.5 * width))])
        return n < 1.1 * width or (n < 9 * width and 2 * np.hypot(*(outside - near_tip).T).min() < 0.75 * width)

    paths = [q for q in paths if not stub(q)]

    # Two lines that cross at an angle share a short piece: pull it together into one crossing.
    def leaving(k, but):
        return [(q, e) for q in paths if q is not but for e in (0, 1) if q[1 + e] == k]

    for q in list(paths):
        a, b = q[1], q[2]
        if a is None or b is None or a == b or length(q[0]) > 5 * width:
            continue
        ends = [[heading(r[0][::-1] if e else r[0]) for r, e in leaving(k, q)] for k in (a, b)]
        along = np.subtract(knots[b], knots[a])
        along = along / (np.hypot(*along) or 1)
        if any(len(e) != 2 for e in ends) or any(abs(h @ along) > 0.99 for e in ends for h in e):
            continue
        (a0, a1), (b0, b1) = ends
        if max(min(-a0 @ b0, -a1 @ b1), min(-a0 @ b1, -a1 @ b0)) < 0.9:
            continue
        middle = tuple((np.array(knots[a]) + knots[b]) / 2)
        knots[a] = middle
        paths = [r for r in paths if r is not q]
        for r in paths:
            for end, at in ((1, 0), (2, -1)):
                if r[end] in (a, b):
                    r[end], r[0][at] = a, middle

    for k in range(len(knots)):
        while True:
            ends = [(q, 0) for q in paths if q[1] == k] + [(q, 1) for q in paths if q[2] == k]
            best = None
            for i, (q, qe) in enumerate(ends):
                for r, re in ends[i + 1 :]:
                    if q is r:
                        continue
                    straight = -float(np.dot(heading(q[0][::-1] if qe else q[0]), heading(r[0][::-1] if re else r[0])))
                    if len(ends) == 2 or straight > 0.85:
                        if best is None or straight > best[0]:
                            best = straight, q, qe, r, re
            if best is None:
                break
            _, q, qe, r, re = best
            first = q if qe else [q[0][::-1], q[2], q[1]]
            second = [r[0][::-1], r[2], r[1]] if re else r
            paths = [x for x in paths if x is not q and x is not r]
            paths.append([first[0] + second[0][1:], first[1], second[2]])
    result = loops
    for points, start, end in paths:
        a = np.array(points, float)
        loop = start is not None and start == end and len(a) > 3
        result.append((a[:-1] if loop else a, loop, (start is None, end is None)))
    return result


def straighten(points, closed, loose, width, tolerance):
    """Reduces a traced path to its corners, puts back the corners that thinning cut off, and
    makes what is nearly level or upright exactly so."""
    ring = np.vstack([points, points[:1]]) if closed else points
    around = np.hypot(*np.diff(ring, axis=0).T).sum()
    if closed and around < 14 * width:  # a small ring: keep it round
        return np.array(LineString(ring).simplify(tolerance / 3).coords)
    trim = 0
    if not closed and around > 4 * width:  # thinned lines bend where they end
        trim = round(0.6 * width)
        ring = ring[trim if loose[0] else 0 : len(ring) - (trim if loose[1] else 0)]
    if len(ring) < 3:
        return ring
    if closed:  # start at a corner, or simplifying keeps an arbitrary point
        far = int(np.hypot(*(ring - ring.mean(0)).T).argmax())
        ring = np.vstack([ring[far:-1], ring[: far + 1]])
    a = [np.array(p) for p in LineString(ring).simplify(tolerance).coords]

    def meet(p, q, r, s):
        d, e = q - p, s - r
        cross = d[0] * e[1] - d[1] * e[0]
        if abs(cross) < 0.25 * np.hypot(*d) * np.hypot(*e):
            return None
        return p + d * ((r - p)[0] * e[1] - (r - p)[1] * e[0]) / cross

    i = 0
    while i + 3 < len(a):
        p, q, r, s = a[i : i + 4]
        cut = np.hypot(*(r - q))
        if cut < width and np.hypot(*(q - p)) > 1.2 * cut and np.hypot(*(s - r)) > 1.2 * cut:
            corner = meet(p, q, r, s)
            if corner is not None and np.hypot(*(corner - (q + r) / 2)) < width:
                a[i + 1 : i + 3] = [corner]
                continue
        i += 1
    a = np.array(a)
    for _ in range(3):
        for i in range(len(a) - 1):
            d = np.abs(a[i + 1] - a[i])
            for axis in (0, 1):
                if d[axis] < min(0.6 * width, 0.12 * d[1 - axis]):
                    a[i : i + 2, axis] = a[i : i + 2, axis].mean()
        if closed:
            a[0] = a[-1] = (a[0] + a[-1]) / 2
    if not closed:  # thinning also shortens the ends
        for end, inner, free in ((0, 1, loose[0]), (-1, -2, loose[1])):
            if free:
                d = a[end] - a[inner]
                a[end] = a[end] + d / (np.hypot(*d) or 1) * (width * 0.4 + trim)
    return a


def middles(svg, shapes, line, tolerance=0.45, per_unit=4):
    """The middles of lines that are `line` units wide, in the drawing's units."""
    w, h = svg.size
    n = [None] * len(svg.fills)
    for s in shapes:
        n[s] = 1
    m = svg.paint(n, (-2, -2, w + 4, h + 4), round((w + 4) * per_unit), round((h + 4) * per_unit)) > 0
    lines = []
    for points, closed, loose in trace(m, line * per_unit):
        a = straighten(points, closed, loose, line * per_unit, tolerance * per_unit)
        lines.append(((a[:-1] if closed and len(a) > 3 else a) / per_unit - 2, closed and len(a) > 3))
    return lines


def in_drawing_order(lines):
    """Starts at the left, and goes on with the nearest end."""
    left = sorted(lines, key=lambda s: tuple(s[0].min(0)))
    done, at = [], np.zeros(2)
    while left:
        choices = []
        for i, (a, closed) in enumerate(left):
            if closed:
                k = int(np.hypot(*(a - at).T).argmin())
                choices.append((np.hypot(*(a[k] - at)), i, np.roll(a, -k, 0)))
            else:
                choices += [(np.hypot(*(a[0] - at)), i, a), (np.hypot(*(a[-1] - at)), i, a[::-1])]
        _, i, a = min(choices, key=lambda c: (round(float(c[0]), 6), c[1]))
        done.append((a, left.pop(i)[1]))
        at = a[0] if done[-1][1] else a[-1]
    return done


# -------------------------------------------------------------------------------------- The module


class Outlines:
    def __init__(self):
        self.module = Module("outlines", "Polylines of the logo, icons and patterns. CC0, from the 40C3 style guide.")

    def add(self, name, lines, middle, scale, size, parts=None):
        """`parts` names runs of lines that are also outlines of their own: {name: (first, count)}."""
        points, strokes, lengths = [], [], []
        for a, closed in lines:
            q = np.rint((a - middle) * scale * UNIT).astype(int)
            keep = [0] + [i for i in range(1, len(q)) if (q[i] != q[i - 1]).any()]
            q = q[keep]
            ring = np.vstack([q, q[:1]]) if closed else q
            length = max(1, round(np.hypot(*np.diff(ring, axis=0).T).sum() / UNIT)) if len(ring) > 1 else 1
            assert np.abs(q).max() < 32768 and length < 65536
            strokes.append(f"{{{len(points)}, {len(q)}, {length}, {'true' if closed else 'false'}}}")
            points += [f"{{{x}, {y}}}" for x, y in q]
            lengths.append(length)
        key = name.lower()
        self.module.records("Point", f"{key}_points", points, 4, 12)
        self.module.records("Stroke", f"{key}_strokes", strokes, 8, 6)
        for part, (first, count) in {name: (0, len(lines)), **(parts or {})}.items():
            total = sum(lengths[first : first + count])
            at = f" + {first}" if first else ""
            self.module.define(
                f"Outline {part}",
                f"{{{key}_points, {key}_strokes{at}, {len(points)}, {count}, {size[0]}, {size[1]}, {total}}}",
                20,
                f"{size[0]} x {size[1]}, {count} strokes, {total} px long",
            )


# The logo's faces as the squares they would be on a cube: origin, end of u, end of v.
FACES = {
    "TOP": ([0], (33.8, 7.8), (67.6, 27.4), (0, 27.4)),
    "LEFT": ([3, 1], (0, 33.8), (31.1, 51.8), (0, 70.4)),
    "RIGHT": ([4, 2], (36.2, 51.8), (67.6, 33.7), (36.2, 88.4)),
}


def flat_map(origin, u, v, size):
    """The shapely affine transformation from a face in the logo to a square around the origin."""
    m = np.array([[u[0] - origin[0], v[0] - origin[0]], [u[1] - origin[1], v[1] - origin[1]]]) / size
    i = np.linalg.inv(m)
    o = -i @ np.array(origin) - size / 2
    return [i[0, 0], i[0, 1], i[1, 0], i[1, 1], o[0], o[1]]


def build(read):
    out = Outlines()
    source = read("Assets/Logos/40C3_Logo_A.svg")
    lines, parts = [], {}
    for face, (shapes, *_) in FACES.items():
        rings = [r for g in polygons(source, shapes) for r in edges(g, 0.07)]
        parts[f"OUTLINE_LOGO_{face}"] = (len(lines), len(rings))
        lines += rings
    out.add("OUTLINE_LOGO", lines, (33.85, 44.2), 200 / 88.4, (153, 200), parts)
    for face, (shapes, origin, u, v) in FACES.items():
        square = Polygon([(-32, -32), (32, -32), (32, 32), (-32, 32)])
        flat = [affinity.affine_transform(g, flat_map(origin, u, v, 64)).intersection(square) for g in polygons(source, shapes)]
        out.add(f"OUTLINE_FLAT_{face}", [r for g in flat for r in edges(g, 0.2)], (0, 0), 1, (64, 64))

    rocket = polygons(read("Assets/Boxes/Box_Fairydust.svg"), [2, 3])
    box = unary_union(rocket).bounds
    scale = 200 / (box[3] - box[1])
    middle = ((box[0] + box[2]) / 2, (box[1] + box[3]) / 2)
    hull, flame = ([r for r in edges(g, 0.1)] for g in reversed(rocket))
    size = (round((box[2] - box[0]) * scale), 200)
    out.add(
        "OUTLINE_ROCKET", hull + flame, middle, scale, size,
        {"OUTLINE_ROCKET_HULL": (0, len(hull)), "OUTLINE_ROCKET_FLAME": (len(hull), len(flame))},
    )  # fmt: skip

    knot = Svg(read("Assets/Icons_Deco/Chaosknoten.svg"))
    strands = [s for i in range(len(knot.fills)) for s in middles(knot, [i], 4.6, 0.35)]
    out.add("OUTLINE_CHAOSKNOTEN", strands, np.array(knot.size) / 2, 200 / knot.size[1], (187, 200))
    for i in range(4):
        pattern = Svg(read(f"Assets/Patterns/Pattern{i}.svg"))
        lines = in_drawing_order(middles(pattern, range(len(pattern.fills)), 1.8))
        scale = 304 / pattern.size[0]
        out.add(f"OUTLINE_PATTERN_{i}", lines, np.array(pattern.size) / 2, scale, (304, round(pattern.size[1] * scale)))
    return out
