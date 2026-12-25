# Assets

The 40C3 style guide as C++ data, and the CYBER logo, which is from elsewhere. Include `assets/<group>.h`; everything is in `namespace assets`. The data stays in flash, and only what a program names is linked into it.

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

## CYBER: `cyber.h`

`CYBER_304` is the logo of the CYBER stickers, a `Bitmap` of 304 x 73 px with strokes of 13 px. It is not part of the style guide: see the licenses below. Its yellow, #F3EC19, isn't one of the fixed colors, but `Overlay` can paint with it (`src/core/overlay.h`). It is made from `tools/assets/cyber/cyber-logo.png`.

## Icons: `icons.h`

`Bitmap`s, in any one color. The number is the height, or the width where the table says so.

| Name | Sizes | What |
| --- | --- | --- |
| `CHAOSKNOTEN` | 200, 96, 48 | the Chaosknoten |
| `BLINKENHEART` | 168, 84, 46 | the heart of windows, 13 x 8 of them. A window every 14 x 22, 7 x 11 or 4 x 6 px, and 10 x 14, 5 x 7 or 3 x 4 px large |
| `BLINKENROCKET` | 96, 48 | the rocket in windows |
| `LOCK` | 96, 48, 24 | a padlock (the guide has none: drawn to match its key) |
| `KEY` | 128, 64, 32 wide | a key |
| `PHONE` | 132, 66, 44, 22 | the pixelated telephone |
| `KEYBOARD` | 240, 120 wide | a keyboard |
| `MATE` | 200, 96, 64 | a Mate bottle |
| `TROJAN` | 240, 120, 60 wide | the trojan horse on wheels |
| `BITSPIDER` | 96, 48 | the spider on its thread |
| `STAR`, `ARROW`, `SWIRL`, `TICKS` | 48 and 24, 48 and 24 wide, 48, 96 | decorations |

`Image`s, in the fixed colors: `draw(canvas, ROCKET_96, x, y)`.

| Name | Sizes | What |
| --- | --- | --- |
| `ROCKET` | 200, 96, 48 | Fairydust, light, its flame `color::Orange`: exchange that color to make it flicker |
| `ROCKET_BADGE` | 96, 48 | Fairydust, dark on an orange oval |
| `CAT`, `HELLO` | 64 wide; 128 and 64 wide | a cat's head; two eyes, a nose and a mouth |
| `SMILEY`, `TV`, `USB` | 48, 64, 48 | icons |
| `CHAOSPOST` | 128, 64 wide | the Chaospost horn |

## Tiles: `tiles.h`

Seamless squares for rotozoomers and tunnels: `tile.at(u, v)` wraps around, and gives 0 (background) to 15 (ink) with smooth edges. Put a ramp of 16 colors in the palette and add its first index. The ink is thin in the pattern tiles, so zoom in rather than out.

| Tile | Size | What |
| --- | --- | --- |
| `TILE_PATTERN_0` to `TILE_PATTERN_3` | 128 | the four line patterns, packed: computers; furniture; cheese and tools; cobwebs and plants |
| `TILE_SQUARES`, `TILE_STARS` | 64 | the four square icons; stars in a checkerboard |
| `TILE_CROSSES`, `TILE_DIAMONDS` | 32 | a grid with diagonals; a checkerboard on its corner |
| `TILE_LOGO`, `TILE_CHAOSKNOTEN`, `TILE_HEART`, `TILE_SWIRL`, `TILE_CAT`, `TILE_BARBARA` | 64 | one icon each |
| `FACE_TOP`, `FACE_LEFT`, `FACE_RIGHT` | 64 | the logo's faces as squares, for the sides of a cube (these don't repeat seamlessly) |

A tile of 128 takes 16 KB, which fits in the ESP32's 32 KB flash cache, so sampling it at any angle should be fast (not measured yet). If it isn't, copy a tile of 64 to the arena.

## Outlines: `outlines.h`

Polylines, for drawing things line by line: `draw(canvas, OUTLINE_LOGO, cx, cy, scale, color, 0, t_ms / 4, pen)` draws the first `t_ms / 4` pixels of its length, and 256 is the nominal size. To move the points yourself, take `points` (sixteenths of a pixel, around the middle) and `strokes`; a `closed` one goes back to its first point.

| Outline | Nominal size | What |
| --- | --- | --- |
| `OUTLINE_LOGO` | 153 x 200 | the cube. `OUTLINE_LOGO_TOP`, `_LEFT` and `_RIGHT` are its faces, around the same middle |
| `OUTLINE_FLAT_TOP`, `_LEFT`, `_RIGHT` | 64 x 64 | the faces as squares, from -512 to 512, for a cube in 3D |
| `OUTLINE_ROCKET` | 112 x 200 | Fairydust. `OUTLINE_ROCKET_HULL` and `_FLAME` are its parts |
| `OUTLINE_CHAOSKNOTEN` | 187 x 200 | its 13 strands, as single lines: a pen of 7 px gives their true width |
| `OUTLINE_PATTERN_0` to `OUTLINE_PATTERN_3` | 304 wide | the line patterns, as single lines, from left to right |

On a cube, a face's u axis points right and its v axis down in the texture. The left face's right edge joins the right face's left edge. The top's bottom edge (v = 64) joins the top of the left face, and its right edge (u = 64), read upwards, the top of the right face.

## Kinds of pictures

- `Bitmap`: 1 bit per pixel, for `canvas.blit1` and `draw` with a color.
- `Image`: 4 bits per pixel, the fixed colors, for `canvas.blit4(x, y, i.px, i.w, i.h, CLEAR)`. Value 15, `CLEAR`, is see-through.

`draw_scaled` draws both at any size around a middle, which costs about as much as the pixels it covers.

## Licenses

The logo, citizens, icons and patterns are [CC0](https://events.ccc.de/congress/2026/infos/styleguide/), by the 40C3 design team. Jersey 10 is under the SIL Open Font License ([LICENSE-Jersey10.txt](LICENSE-Jersey10.txt)); the glyphs it lacks were drawn or combined for this. **The CYBER logo is not CC0: its license is unknown.** Ask before you use it anywhere else. Hack is under the MIT and Bitstream Vera licenses ([LICENSE-Hack.txt](LICENSE-Hack.txt)).
