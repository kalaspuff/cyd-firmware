// Copper bars and a sine scroller in Jersey 10.
// Per pixel: the bars are one memset for each row. For the text and its shadow, two bits are
// looked up in columns of the font, which are worked out once.
#include <cstring>

#include "assets/fonts.h"
#include "core/effect.h"
#include "core/sine.h"

namespace {

constexpr char TEXT[] =
    "40C3 * MODEL CITIZENS * BE EXCELLENT TO EACH OTHER * 40 YEARS OF CONGRESS * USE MORE BANDWIDTH * TAP ME FOR TALKS * ";

// What an asterisk looks like: the style guide's star. A column for each entry, from the left.
constexpr uint16_t STAR[] = {0x010, 0x010, 0x038, 0x07C, 0x1FF, 0x07C, 0x038, 0x010, 0x010, 0};
constexpr int STAR_W = sizeof STAR / sizeof STAR[0];

constexpr int BASE = color::FirstFree;
constexpr int SHADES = 9;    // of a bar, from its edge to its middle
constexpr int TINTS = 4;
constexpr int LETTER = BASE + SHADES * TINTS;  // a color for each row of the letters
constexpr int CAPS = 10;     // rows of a capital, in the font's drawing
constexpr int ZOOM = 8;      // pixels for each of them
constexpr int SHADOW = 5;
constexpr int BARS = 9, THICK = 2 * SHADES * 2;  // two rows for each shade
constexpr uint32_t SPEED = 250;  // pixels a second
constexpr int START = 260;   // pixels: where the text begins
constexpr int MAX_COLUMNS = 900;

struct State {
  uint16_t columns[MAX_COLUMNS];  // of the text: bit 0 is the top row
  int count;
  uint8_t bar[H];
  uint8_t row_of[256];            // the letter's row for a distance from its top, or CAPS for none
  uint16_t bits[SHADOW + W];      // of the columns on the screen, and those before it
  int16_t top[SHADOW + W];
};

struct Scroller final : Effect {
  State* s = nullptr;

  const char* name() const override { return "scroller"; }
  Group group() const override { return Group::Text; }
  bool races_beam() const override { return true; }
  static int advance(char c) {
    if (c == '*') return STAR_W;
    const Glyph* g = assets::JERSEY_10.find(uint32_t(c));
    return g ? g->advance : 0;
  }
  // Once through the text.
  uint32_t duration_ms() const override {
    int columns = 0;
    for (const char* c = TEXT; *c; c++) columns += advance(*c);
    return uint32_t(columns * ZOOM + START) * 1000 / SPEED;
  }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    const Font& font = assets::JERSEY_10;
    int pen = 0;
    for (const char* c = TEXT; *c; c++) {
      if (pen + advance(*c) > MAX_COLUMNS) break;
      if (*c == '*') {
        for (uint16_t column : STAR) s->columns[pen++] = column;
        continue;
      }
      const Glyph* g = font.find(uint32_t(*c));
      if (!g) continue;
      for (int y = 0; y < g->h; y++) {
        const int row = y + g->dy - (font.ascent - CAPS);
        if (row < 0 || row >= CAPS) continue;
        for (int x = 0; x < g->w; x++)
          if (pen + g->dx + x >= 0 && font.bits[g->offset + uint32_t(y * ((g->w + 7) / 8) + x / 8)] & 0x80 >> x % 8)
            s->columns[pen + g->dx + x] |= uint16_t(1u << row);
      }
      pen += g->advance;
    }
    s->count = pen;
    for (int i = 0; i < 256; i++) s->row_of[i] = uint8_t(i / ZOOM < CAPS ? i / ZOOM : CAPS);

    static constexpr uint8_t COLORS[TINTS] = {color::Green, color::Teal, color::Forest, color::Pink};
    const uint32_t dark = FIXED_RGB[color::Dark], light = FIXED_RGB[color::Light];
    for (int i = 0; i < TINTS; i++) {
      const uint32_t c = FIXED_RGB[COLORS[i]];
      for (int k = 0; k < SHADES; k++)
        pal.set(BASE + i * SHADES + k, k < 6 ? mix_rgb(dark, c, 30 + k * 45) : mix_rgb(c, light, (k - 5) * 45));
    }
    pal.gradient(LETTER, LETTER + CAPS - 1, 0xFFFFFF, mix_rgb(light, FIXED_RGB[color::Yellow], 200));
  }

  // The bars go around a drum: up at its back, down at its front.
  void bars(uint32_t t) {
    memset(s->bar, color::Dark, sizeof s->bar);
    const uint32_t swing = uint32_t(sin16(t * 7) / 2);
    for (int front = 0; front < 2; front++) {
      for (int i = 0; i < BARS; i++) {
        const uint32_t a = t * 16 + swing + uint32_t(i * 65536 / BARS);
        const int depth = cos16(a);
        if ((depth > 0) != front) continue;
        const int middle = H / 2 + (sin16(a) * (H / 2 - 14) >> 15);
        const int tint = i % 3 == 2 ? (i == 5 ? 3 : 1) : 0;
        const int shades = front ? SHADES : SHADES - 4;  // the back is darker and thinner
        for (int y = -THICK / 2; y < THICK / 2; y++) {
          const int k = SHADES - 1 - (y < 0 ? -y - 1 : y) / 2 - (SHADES - shades);
          if (k >= 0 && middle + y >= 0 && middle + y < H) s->bar[middle + y] = uint8_t(BASE + tint * SHADES + k);
        }
      }
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms;
    bars(t);
    const int scroll = int(t * SPEED / 1000) - START;
    for (int i = 0; i < SHADOW + W; i++) {
      const int x = i - SHADOW + scroll;
      const int column = x / ZOOM;
      s->bits[i] = x < 0 ? 0 : s->columns[column % s->count];
      s->top[i] = int16_t((H - CAPS * ZOOM) / 2 + (sin16(uint32_t(i) * 130 + t * 26) * 48 >> 15) + (sin16(uint32_t(i) * 60 - t * 15) * 16 >> 15));
    }

    for (int y = 0; y < H; y++) {
      uint8_t* row = canvas.row(y);
      memset(row, s->bar[y], W);
      const uint16_t* bits = s->bits + SHADOW;
      const int16_t* top = s->top + SHADOW;
      for (int x = 0; x < W; x++) {
        const uint32_t down = uint32_t(y - top[x]);
        if (down < CAPS * ZOOM) {
          const int r = s->row_of[down];
          if (bits[x] >> r & 1) {
            row[x] = uint8_t(LETTER + r);
            continue;
          }
        }
        const uint32_t behind = uint32_t(y - SHADOW - top[x - SHADOW]);
        if (behind < CAPS * ZOOM && bits[x - SHADOW] >> s->row_of[behind] & 1) row[x] = color::Dark;
      }
    }
  }
} scroller;

}  // namespace

Effect& fx_scroller = scroller;
