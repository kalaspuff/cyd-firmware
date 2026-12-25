"""Reads the style guide's SVGs: filled shapes, addressed by their position in the file."""

import copy
import io
import re

import numpy as np
import resvg_py
from lxml import etree
from PIL import Image

NS = "{http://www.w3.org/2000/svg}"
SHAPES = {NS + t for t in ("path", "rect", "circle", "ellipse", "polygon")}


class Svg:
    def __init__(self, source, extra=""):
        """`extra` holds more shapes, which go after the file's own."""
        self.root = etree.fromstring(source, etree.XMLParser(resolve_entities=False, no_network=True))
        rules = {}
        for names, body in re.findall(r"([^{}]+)\{([^}]*)\}", "".join(e.text or "" for e in self.root.iter(NS + "style"))):
            for n in re.findall(r"\.([\w-]+)", names):
                rules.setdefault(n, {}).update(re.findall(r"([\w-]+):\s*([^;]+);", body))
        if extra:
            self.root.extend(etree.fromstring(f'<svg xmlns="{NS[1:-1]}">{extra}</svg>'))
        in_defs = {e for d in self.root.iter(NS + "defs") for e in d.iter()}
        self.fills = []
        for e in list(self.root.iter()):
            if not isinstance(e.tag, str):
                continue
            for k, v in rules.get(e.attrib.pop("class", None), {}).items():
                e.set(k, v)
            if e.tag in SHAPES and e not in in_defs:
                if e.get("fill") == "none":
                    e.getparent().remove(e)
                else:
                    self.fills.append(e.get("fill", "#000000").lower())
        self.known_bounds = {}
        self.size = tuple(float(v) for v in self.root.get("viewBox").split())[2:]

    def shapes(self, root=None):
        root = self.root if root is None else root
        in_defs = {e for d in root.iter(NS + "defs") for e in d.iter()}
        return [e for e in root.iter() if e.tag in SHAPES and e not in in_defs]

    def paint(self, paint, box, width, height):
        """Fills shape i with paint[i] (0 erases what is below it, None leaves it out) and returns
        the paint at each of width x height points of box (x, y, w, h), 0 where there is none."""
        root = copy.deepcopy(self.root)
        for e, p in zip(self.shapes(root), paint, strict=True):
            if p is None:
                e.getparent().remove(e)
            else:
                e.set("fill", f"#ff{p:02x}00")
        root.set("viewBox", " ".join(f"{v:.6f}" for v in box))
        root.set("preserveAspectRatio", "none")
        root.set("width", str(width))
        root.set("height", str(height))
        png = resvg_py.svg_to_bytes(
            svg_string=etree.tostring(root).decode(), shape_rendering="crisp_edges", skip_system_fonts=True
        )
        a = np.asarray(Image.open(io.BytesIO(bytes(png))).convert("RGBA"))
        assert a.shape[:2] == (height, width), (a.shape, width, height)
        return np.where(a[..., 3] > 127, a[..., 1], 0)

    def bounds(self, paint):
        """The box around what is painted, to 1/16 of a unit."""
        key = tuple(paint)
        if key not in self.known_bounds:
            self.known_bounds[key] = self._bounds(paint)
        return self.known_bounds[key]

    def _bounds(self, paint):
        w, h = self.size
        margin = 0.3 * max(w, h)
        n = int((max(w, h) + 2 * margin) * 16)
        side = n / 16
        m = self.paint(paint, (-margin, -margin, side, side), n, n) > 0
        ys, xs = np.where(m.any(1))[0], np.where(m.any(0))[0]
        return xs[0] / 16 - margin, ys[0] / 16 - margin, (xs[-1] + 1) / 16 - margin, (ys[-1] + 1) / 16 - margin
