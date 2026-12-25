# Assets

The 40C3 style guide as C++ data. Include `assets/<group>.h`; everything is in `namespace assets`. The data stays in flash, and only what a program names is linked into it.

`tools/assets/build.py` (needs [uv](https://docs.astral.sh/uv/)) makes every file here except `assets.h`, `assets.cpp` and this one. The same input gives the same bytes. `tools/assets/build.py --sheets build/sheets` draws everything as PNG.

Colors are the fixed ones, so all of this draws over any effect: `color::Green` and so on, from `core/palette.h`.

## Fonts: `fonts.h`

Plain `Font`s for `canvas.text()`. Each has ASCII, Latin-1, Latin Extended-A, Ș ș Ț ț ẞ, „ “ ” ‚ ‘ ’ ‹ ›, – — … • € ™, ← ↑ → ↓ and U+FFFD. Rarer dashes and spaces look like the common ones, and soft hyphens and zero-width characters take no space.

| Font | Capitals | Lines | For |
| --- | --- | --- | --- |
| `JERSEY_10` | 10 px | 16 px | small headings |
| `JERSEY_20` | 20 px | 32 px | talk titles; readable from two meters |
| `JERSEY_30` | 30 px | 48 px | hall names, short titles |
| `JERSEY_40` | 40 px | 64 px | times |
| `JERSEY_60` | 60 px | 96 px | one word or a clock: "40C3" is 180 px wide |
| `HACK_12` | 9 px | 14 px | body text, 45 characters across the screen |
| `HACK_BOLD_12` | 9 px | 14 px | emphasis in body text |

Jersey 10's sizes are whole multiples of one drawing, so no other size is crisp. The size is the height of the capitals. The top of the capitals is `ascent` minus that height below `y`.

```cpp
TextLine lines[3];
int n = wrap_text(JERSEY_20, title, 300, lines, 3);   // hyphenates long German words, ends in … when cut
for (int i = 0; i < n; i++) draw_text(canvas, JERSEY_20, 10, 40 + i * JERSEY_20.line_height, lines[i], color::Light);
```

## Logo: `logos.h`

`Bitmap`s: one bit per pixel, in any color. `draw(canvas, LOGO_96, x, y, color::Green)`, or `draw_scaled(...)` around a middle.

| Name | Size |
| --- | --- |
| `LOGO_200`, `LOGO_96`, `LOGO_48`, `LOGO_24` | the cube, about that high and 3/4 as wide |
| `LOGO_TEXT_304`, `LOGO_TEXT_200` | the cube with "MODEL_ CITIZENS", about that wide and half as high |
| `LOGO_200_TOP`, `_LEFT`, `_RIGHT`; `LOGO_96_TOP`, `_LEFT`, `_RIGHT` | the cube's faces: the eye, "40" and "C3" |

A face is a `Piece`: draw `piece.bitmap` at the cube's position plus `piece.x`, `piece.y`.

## Citizens: `citizens.h`

`draw(canvas, MONA_200, x, y, look_x, look_y, lid)`: the eyes look from -100 to 100 each way, and `lid` closes them from 0 to 100. Raise `lid` to 100 and back within 150 ms for a blink. `draw_eyes` moves the eyes alone, over a body that is already there.

| Citizen | 200 px high | 96 px high | 48 px high |
| --- | --- | --- | --- |
| Adam, the triangle | `ADAM_200`, 188 wide | `ADAM_96`, 91 | `ADAM_48`, 46 |
| Barbara, the circle | `BARBARA_200`, 200 | `BARBARA_96`, 96 | `BARBARA_48`, 48 |
| bip, the circuit board | `BIP_200`, 200 | `BIP_96`, 96 | `BIP_48`, 48 |
| bep, bip's arch enemy | `BEP_200`, 169 | `BEP_96`, 81 | `BEP_48`, 41 |
| Mona, the unicorn | `MONA_200`, 177 | `MONA_96`, 85 | `MONA_48`, 43 |
| Blahaj | `BLAHAJ_200`, 200 | `BLAHAJ_96`, 96 | `BLAHAJ_48`, 48 |
| the lucky cat | `LUCKY_CAT_200`, 200 | `LUCKY_CAT_96`, 96 | `LUCKY_CAT_48`, 48 |
| the big cat | `BIG_CAT_200`, 174 | `BIG_CAT_96`, 84 | `BIG_CAT_48`, 42 |

bip and Blahaj have no pupils: their whole eyes move, by a few pixels. The body is an `Image` (see below), so its colors can be exchanged: pass a table of 16 palette indices as `body_colors`, with `SKIP` for a color to leave out, such as the background of Blahaj (`color::Coral`).

## Kinds of pictures

- `Bitmap`: 1 bit per pixel, for `canvas.blit1` and `draw` with a color.
- `Image`: 4 bits per pixel, the fixed colors, for `canvas.blit4(x, y, i.px, i.w, i.h, CLEAR)`. Value 15, `CLEAR`, is see-through.

`draw_scaled` draws both at any size around a middle, which costs about as much as the pixels it covers.

## Licenses

The logo, citizens, icons and patterns are [CC0](https://events.ccc.de/congress/2026/infos/styleguide/), by the 40C3 design team. Jersey 10 is under the SIL Open Font License ([LICENSE-Jersey10.txt](LICENSE-Jersey10.txt)); the glyphs it lacks were drawn or combined for this. Hack is under the MIT and Bitstream Vera licenses ([LICENSE-Hack.txt](LICENSE-Hack.txt)).
