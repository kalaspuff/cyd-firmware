"""The CYBER logo, from cyber/cyber-logo.png. It isn't part of the style guide, and not CC0."""

from pathlib import Path

import numpy as np
from PIL import Image

from emit import Module

SOURCE = Path(__file__).parent / "cyber/cyber-logo.png"
# At this size the strokes are 13 px wide, and letters and gaps take whole pixels as well.
LETTER, PITCH, HEIGHT = 48, 64, 73


def build(_read):
    ink = np.asarray(Image.open(SOURCE).convert("RGB"))[..., 0] < 122  # black on yellow
    top, bottom = np.flatnonzero(ink.any(1))[[0, -1]]
    edges = np.flatnonzero(np.diff(np.r_[0, ink.any(0), 0]))
    letters = list(zip(edges[::2], edges[1::2]))
    assert len(letters) == 5
    out = np.zeros((HEIGHT, 4 * PITCH + LETTER), bool)
    for i, (left, right) in enumerate(letters):
        letter = Image.fromarray((ink[top : bottom + 1, left:right] * 255).astype(np.uint8))
        out[:, i * PITCH : i * PITCH + LETTER] = np.asarray(letter.resize((LETTER, HEIGHT), Image.Resampling.BOX)) >= 128
    m = Module("cyber", "The CYBER logo. Not from the 40C3 style guide, and its license is unknown: see README.md.")
    h, w = out.shape
    bits = m.data("uint8_t", f"cyber_{w}_bits", np.packbits(out, axis=1).ravel(), 1)
    m.define(f"Bitmap CYBER_{w}", f"{{{w}, {h}, {bits}}}", 8, f"{w} x {h}")
    return m
