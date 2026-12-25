// What lies over the effect while it's sent to the display: the mask of a transition, or a text that
// fills the screen. It is painted over each row on its way there, so the canvas never sees it, and
// the effect moves on below. The runner says how it looks in each frame, the display and the
// simulator call paint().
#pragma once
#include <cstdint>

#include "assets/assets.h"
#include "core/canvas.h"
#include "core/palette.h"

// A text in capitals as large as the screen allows, in up to three lines. A line that says CYBER is
// the logo.
struct BigText {
  static constexpr int LINES = 3, ROWS = 16, COLUMNS = 128;
  struct Line {
    const assets::Bitmap* logo;  // or nullptr: then the letters are in dots
    uint8_t dots[ROWS][COLUMNS / 8];  // most significant bit first
    uint16_t w, h;                    // in dots, or the logo's pixels
    uint8_t sx, sy;                   // the screen's pixels for each of those
  };
  Line line[LINES];
  uint8_t lines = 0;

  // False when the text is empty or too long to read from afar. Up to three words get a line each.
  bool set(const char* utf8);
};

struct Overlay {
  enum Kind : uint8_t { None, Iris, Blinds, Wipe, Tiles, Dissolve, Cube, Text };
  static constexpr int MASKS = Cube;  // the kinds from 1 to here are transitions

  // The colors that an overlay paints with: the fixed ones, and the yellow of the CYBER logo.
  static constexpr int LOGO_YELLOW = 16, COLORS = 17;
  static constexpr uint32_t LOGO_YELLOW_RGB = 0xF3EC19;

  Kind kind = None;

  // A mask: covers more and more of the picture, or uncovers it again.
  bool leaving = false;
  uint8_t color = color::Dark, edge = color::Dark;
  uint16_t amount = 0;  // 0 to 256. Covered at 256 all is, uncovered at 256 nothing

  // A text: a sheet as large as the screen, of one band for each line.
  struct Band {
    int16_t from, to;  // the part of it that is there, from left to right
    uint16_t zoom;     // of the letters, 256 is their size
  };
  uint8_t ink = color::Black, paper = LOGO_YELLOW;
  int16_t top = 0, height = H;  // where the sheet lies, squeezed to that height
  Band band[BigText::LINES] = {};
  BigText text;

  // Paints over the W pixels of row y. `colors` says what a pixel is for each of COLORS: RGB565 for
  // the display, or anything else.
  template <typename Pixel>
  void paint(int y, Pixel* row, const Pixel* colors) const;

  static uint16_t rgb565(int color);  // of one of COLORS
};

extern template void Overlay::paint(int, uint8_t*, const uint8_t*) const;
extern template void Overlay::paint(int, uint16_t*, const uint16_t*) const;

// "iris", "blinds" and so on, or nullptr.
const char* overlay_name(int kind);
