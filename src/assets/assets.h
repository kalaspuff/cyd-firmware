// The 40C3 style guide as data, and what draws it beyond core/canvas.h: pictures with other
// colors or sizes, citizens with eyes that move, wrapped text, tiles and outlines.
// README.md lists every asset; tools/assets/build.py makes fonts.*, pictures.*, tiles.* and
// outlines.*. Nothing here allocates, and all drawing is clipped to the canvas.
#pragma once

#include <cstdint>

#include "core/canvas.h"
#include "core/palette.h"

namespace assets {

// --------------------------------------------------------------------------------- Wrapped text

// A line made by wrap_text: a part of the text, and what follows it.
struct TextLine {
  enum Tail : uint8_t { None, Hyphen, Ellipsis };
  const char* text;
  uint16_t bytes;
  uint16_t width;  // in pixels, with its tail
  Tail tail;
};

// Breaks UTF-8 text into at most max_lines lines of at most max_width pixels, and returns how
// many it filled. Breaks at spaces, after hyphens, dashes and slashes, at soft hyphens and at
// newlines. A word that is too long for a line, or that would leave most of one empty, is
// hyphenated where a German or English syllable plausibly ends. What doesn't fit ends in an
// ellipsis. The lines point into the text.
int wrap_text(const Font& font, const char* utf8, int max_width, TextLine* lines, int max_lines);

// Draws a line with its top left at (x, y), and returns the pen's x after it.
int draw_text(Canvas& canvas, const Font& font, int x, int y, const TextLine& line, uint8_t c);

// ------------------------------------------------------------------------------------- Pictures

// One color of your choice, for Canvas::blit1.
struct Bitmap {
  uint16_t w, h;
  const uint8_t* bits;
};

// The value of the see-through pixels in an Image. No picture uses white.
constexpr uint8_t CLEAR = 15;

// The 16 fixed colors, for Canvas::blit4 with key CLEAR.
struct Image {
  uint16_t w, h;
  const uint8_t* px;
};

// Where a piece belongs in the picture it was cut from.
struct Piece {
  int16_t x, y;
  Bitmap bitmap;
};

inline void draw(Canvas& canvas, const Bitmap& b, int x, int y, uint8_t c) { canvas.blit1(x, y, b.bits, b.w, b.h, c); }
inline void draw(Canvas& canvas, const Image& i, int x, int y) { canvas.blit4(x, y, i.px, i.w, i.h, CLEAR); }

// With other colors: colors[i] is the palette index for the fixed color i, SKIP leaves it out.
constexpr uint8_t SKIP = 255;
void draw(Canvas& canvas, const Image& i, int x, int y, const uint8_t colors[16]);

// Centered on (cx, cy) and scaled by scale / 256, to the nearest pixel.
void draw_scaled(Canvas& canvas, const Bitmap& b, int cx, int cy, int scale, uint8_t c);
void draw_scaled(Canvas& canvas, const Image& i, int cx, int cy, int scale, const uint8_t* colors = nullptr);

// An eye of a citizen, drawn over the body, which has it closed.
struct Eye {
  Bitmap white;           // no size where the art has none: the pupil then moves freely
  Bitmap pupil;
  int16_t x, y;           // top left of the white in the body, or of the body where there is none
  int8_t px, py;          // top left of the pupil from there, as in the style guide
  int8_t left, right;     // px at the ends of its travel
  int8_t up, down;        // py at the ends of its travel
  uint8_t white_color, pupil_color;
  uint8_t lash_color;     // the edge of the lid
  uint8_t lash;           // its thickness, 0 for none
};

struct Citizen {
  const char* name;
  Image body;
  const Eye* eyes;
  uint8_t eye_count;
};

// Draws a citizen with its top left at (x, y). look_x and look_y run from -100 (left, up) to 100
// (right, down), and 0 is as in the style guide. lid runs from 0 (open) to 100 (closed).
void draw(Canvas& canvas, const Citizen& citizen, int x, int y, int look_x = 0, int look_y = 0, int lid = 0,
          const uint8_t* body_colors = nullptr);

// The eyes alone, over a body that is already there.
void draw_eyes(Canvas& canvas, const Citizen& citizen, int x, int y, int look_x, int look_y, int lid);

// ---------------------------------------------------------------------------------------- Tiles

// A seamless square texture, 1 << shift pixels wide, one byte per pixel: 0 is background, 15 is
// ink, and between them lie smooth edges. Add 16 for a ramp in the palette, or test >= 8.
struct Tile {
  uint8_t shift;
  const uint8_t* px;

  int size() const { return 1 << shift; }
  uint8_t at(int u, int v) const {
    const int mask = (1 << shift) - 1;
    return px[(v & mask) << shift | (u & mask)];
  }
};

// ------------------------------------------------------------------------------------- Outlines

struct Point {
  int16_t x, y;
};

struct Stroke {
  uint16_t first, count;  // points
  uint16_t length;        // in pixels at the nominal size
  bool closed;            // the last point joins the first, which isn't repeated
};

// Polylines in sixteenths of a pixel at the nominal size of w x h pixels, with the origin in the
// middle.
struct Outline {
  const Point* points;
  const Stroke* strokes;
  uint16_t point_count, stroke_count;
  uint16_t w, h;
  uint32_t length;  // of all strokes
};

// A line with a square pen. Unlike Canvas::line it costs nothing where it is off the canvas.
void draw_line(Canvas& canvas, int x0, int y0, int x1, int y1, uint8_t c, int pen = 1);

// Draws the part of an outline between two lengths along it (0 to outline.length), centered on
// (cx, cy) and scaled by scale / 256: raise `to` over time and it draws itself.
void draw(Canvas& canvas, const Outline& outline, int cx, int cy, int scale, uint8_t c, uint32_t from = 0,
          uint32_t to = UINT32_MAX, int pen = 1);

}  // namespace assets
