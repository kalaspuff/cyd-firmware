// The 320x240 canvas of palette indices and its drawing primitives. All of them clip.
#pragma once
#include <cstdint>

constexpr int W = 320, H = 240;  // landscape

// One character: a 1-bit bitmap of w x h at bits + offset, placed at (dx, dy) from the pen and the
// top of the line.
struct Glyph {
  uint32_t code;    // Unicode code point
  uint32_t offset;  // into Font::bits
  uint8_t w, h;
  int8_t dx, dy;
  uint8_t advance;
};

// A 1-bit font. Bitmaps have their rows padded to whole bytes, most significant bit first.
struct Font {
  const uint8_t* bits;
  const Glyph* glyphs;  // sorted by code
  uint16_t count;
  uint8_t line_height;
  uint8_t ascent;  // from the top of the line to the baseline

  const Glyph* find(uint32_t code) const;  // falls back to '?', then to nullptr
};

struct Canvas {
  uint8_t* px;  // W*H, row-major, one palette index per pixel

  // Set by the device while the previous frame is still on its way to the display: returns once
  // row y may be overwritten. See Effect::races_beam.
  void (*wait_row)(int y) = nullptr;

  // The start of row y, once it may be written.
  uint8_t* row(int y) {
    if (wait_row) wait_row(y);
    return px + y * W;
  }

  void pixel(int x, int y, uint8_t c) {
    if (unsigned(x) < unsigned(W) && unsigned(y) < unsigned(H)) px[y * W + x] = c;
  }
  void fill(uint8_t c);
  void rect(int x, int y, int w, int h, uint8_t c);   // filled
  void frame(int x, int y, int w, int h, uint8_t c);  // its 1 px outline
  void hline(int x, int y, int w, uint8_t c) { rect(x, y, w, 1, c); }
  void vline(int x, int y, int h, uint8_t c) { rect(x, y, 1, h, c); }
  void line(int x0, int y0, int x1, int y1, uint8_t c);
  void disc(int cx, int cy, int r, uint8_t c);  // filled circle

  // 1 bit per pixel, rows padded to whole bytes, most significant bit first. Zeros are left alone,
  // or painted bg when it is 0 or more.
  void blit1(int x, int y, const uint8_t* bits, int w, int h, uint8_t fg, int bg = -1);
  // One palette index per pixel. Pixels equal to key are left alone.
  void blit8(int x, int y, const uint8_t* src, int w, int h, int key = -1);
  // Two pixels per byte, high nibble first, rows padded to whole bytes: for pictures in the 16
  // fixed colors. base is added to each index.
  void blit4(int x, int y, const uint8_t* src, int w, int h, int key = -1, uint8_t base = 0);

  // Draws UTF-8 text with its line's top left at (x, y), and returns the pen's x after it.
  int text(int x, int y, const Font& font, const char* utf8, uint8_t c);
};

int text_width(const Font& font, const char* utf8);

// Reads one code point and moves s past it: U+FFFD for bytes that aren't UTF-8, 0 at the end.
uint32_t utf8_next(const char*& s);
