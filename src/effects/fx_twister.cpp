// A square column that rises between copper bars, twists itself up, and unwinds until its sides read
// 40 and C3.
// Every row is a square seen from the side: four corners on a circle, and up to three visible faces
// between them, each one row of its picture, squeezed. Per pixel: one addition and one lookup.
#include <cmath>
#include <cstring>

#include "assets/fonts.h"
#include "assets/tiles.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/dither.h"
#include "effects/ease.h"

namespace {

constexpr int TILE = 64;  // a side's picture
constexpr int FACES = 4, SHADES = 7, INKS = 8;
constexpr int BASE = color::FirstFree;
constexpr int BARS = BASE + FACES * SHADES * INKS;  // two ramps of 8, for the copper bars
constexpr int BAR_COUNT = 7, BAR_H = 26;
constexpr uint8_t COLORS[FACES] = {color::Green, color::Teal, color::Pink, color::Yellow};

struct State {
  uint8_t pictures[FACES][TILE * TILE];
  uint8_t bars[H];    // the color behind each row
  int32_t v[H];       // 16.16: the row of the pictures
  int16_t radius[H];  // sixteenths of a pixel
};

struct Twister final : Effect {
  State* s = nullptr;

  const char* name() const override { return "twister"; }
  Group group() const override { return Group::Solids; }
  bool races_beam() const override { return true; }
  uint32_t duration_ms() const override { return 23000; }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    write(s->pictures[0], "40"), write(s->pictures[1], "C3");
    for (int i = 0; i < TILE * TILE; i++) s->pictures[2][i] = uint8_t(assets::TILE_STARS.px[i] >> 1), s->pictures[3][i] = uint8_t(assets::TILE_SQUARES.px[i] >> 1);

    const uint32_t dark = FIXED_RGB[color::Dark], light = FIXED_RGB[color::Light];
    for (int f = 0; f < FACES; f++) {
      const uint32_t ground = FIXED_RGB[COLORS[f]];
      for (int k = 0; k < SHADES; k++) {
        const int lit = 70 + k * 186 / (SHADES - 1), first = BASE + (f * SHADES + k) * INKS;
        // The logo's letters are light on a deep color, the pictures dark on a bright one.
        const uint32_t back = mix_rgb(dark, ground, f < 2 ? lit * 3 / 8 : lit);
        pal.gradient(first, first + INKS - 1, back, f < 2 ? mix_rgb(dark, mix_rgb(ground, light, 200), lit) : dark);
      }
    }
    pal.gradient(BARS, BARS + 7, mix_rgb(dark, FIXED_RGB[color::Purple], 20), mix_rgb(dark, FIXED_RGB[color::Purple], 170));
    pal.gradient(BARS + 8, BARS + 15, mix_rgb(dark, FIXED_RGB[color::Orange], 20), mix_rgb(dark, FIXED_RGB[color::Orange], 190));
  }

  // Two letters that fill a side.
  static void write(uint8_t* picture, const char* text) {
    const Font& font = assets::JERSEY_60;
    constexpr int ROOM = 5, SIZE = TILE - 2 * ROOM;
    const int wide = text_width(font, text) - 6, high = 60;  // without the space after the last letter
    int pen = 0;
    for (; *text; text++) {
      const Glyph& g = *font.find(uint8_t(*text));
      for (int y = 0; y < SIZE; y++)
        for (int x = 0; x < SIZE; x++) {
          const int gx = (2 * x + 1) * wide / (2 * SIZE) - pen - g.dx, gy = (2 * y + 1) * high / (2 * SIZE) + font.ascent - high - g.dy;
          if (gx < 0 || gx >= g.w || gy < 0 || gy >= g.h) continue;
          if (font.bits[g.offset + uint32_t(gy * ((g.w + 7) / 8) + gx / 8)] & 0x80 >> gx % 8) picture[(y + ROOM) * TILE + x + ROOM] = INKS - 1;
        }
      pen += g.advance;
    }
  }

  void place_bars(uint32_t t) {
    memset(s->bars, color::Dark, sizeof s->bars);
    // They swing up and down, one behind the other. The nearest are painted last.
    for (int back = 1; back >= 0; back--)
      for (int i = 0; i < BAR_COUNT; i++) {
        const uint32_t phase = t * 11 + uint32_t(i) * 65536 / BAR_COUNT / 2;
        if ((cos16(phase) < 0) != (back == 1)) continue;
        const int top = H / 2 + sin16(phase) * 100 / 32768 - BAR_H / 2;
        for (int y = 0; y < BAR_H; y++) {
          const int row = top + y, glow = 7 - (y < BAR_H / 3 ? (BAR_H / 3 - y) * 7 / (BAR_H / 3) : (y - BAR_H / 3) * 7 / (BAR_H * 2 / 3));
          if (row >= 0 && row < H) s->bars[row] = uint8_t(BARS + (i & 1) * 8 + (glow < 0 ? 0 : glow));
        }
      }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms;
    const float time = float(t) / 1000;
    place_bars(t);

    // How wild it is: calm, then up to its wildest at 14 seconds, then it lets go and swings out.
    const float wild = ease_both(progress(t, 3000, 9000)) * (1 - ease_both(progress(t, 15500, 3500)));
    // Turns: of the whole, and between its top and its bottom.
    const float around = 6 * ease_both(progress(t, 2600, 16400));
    float twist = wild * (1.5f + 0.9f * sinf(time * 0.9f));
    if (t > 18000) twist += 0.22f * sinf((time - 18) * 7.5f) * expf(-(time - 18) * 1.5f) * progress(t, 18000, 300);
    const float bulge = wild * 0.36f;
    // Thin as a spring that is pulled, and thick when it's let go.
    const float swell = 1 + 0.4f * ease_back(progress(t, 18800, 900)) - 0.1f * wild;
    const float rise = (1 - ease_back(progress(t, 500, 1300))) * (H + 10);
    const int top = iround(rise);

    // The pictures keep their proportions, so where the column is thin they are short.
    for (int y = 0; y < H; y++) {
      const float k = float(y - H / 2) / H;
      const float wave = float(sin16(uint32_t(int32_t(k * 52000) - int32_t(t * 26)))) / 32768;
      s->radius[y] = int16_t(16 * 106 * swell * (1 - bulge * (0.5f + 0.5f * wave)));
    }
    int32_t v = int32_t((TILE / 2 + TILE * 4 * ease_both(progress(t, 5000, 13500))) * 65536);
    auto step = [&](int y) { return int32_t(TILE * 65536 * 16 / 1.4142f) / s->radius[y]; };
    int32_t w = v;
    for (int y = H / 2; y < H; y++) s->v[y] = v, v += step(y);
    for (int y = H / 2 - 1; y >= 0; y--) w -= step(y), s->v[y] = w;

    const int base_angle = int(around * 65536), whole = int(twist * 65536);
    for (int y = 0; y < H; y++) {
      uint8_t* row = canvas.row(y);
      if (y < top) {
        memset(row, s->bars[y], W);
        continue;
      }
      const int down = y - H / 2;
      const uint32_t angle = uint32_t(base_angle + whole / 256 * down * 256 / H);
      const int middle = 16 * W / 2 + int(wild * 26 * 16) * (sin16(t * 14 + uint32_t(down * 120)) >> 5) / 1024;
      int corner[FACES + 1];
      for (int k = 0; k < FACES; k++) corner[k] = middle + s->radius[y] * (sin16(angle + uint32_t(k) * 0x4000 - 0x4000) >> 3) / 4096;
      corner[FACES] = corner[0];

      const uint32_t at = uint32_t(s->v[y]) >> 16 & (TILE - 1);
      int left = W, right = 0;
      for (int k = 0; k < FACES; k++) {
        const int a = corner[k], b = corner[k + 1];
        if (b - a < 16) continue;  // seen from behind, or from the side
        int x0 = (a + 8) >> 4, x1 = (b + 8) >> 4;
        const uint32_t du = uint32_t(TILE * 65536) / uint32_t(b - a) * 16;
        uint32_t u = 0;
        if (x0 < 0) u = uint32_t(-x0) * du, x0 = 0;
        if (x1 > W) x1 = W;
        if (x0 < left) left = x0;
        if (x1 > right) right = x1;
        // Light from the upper left: how far the face turns towards it.
        const int facing = cos16(angle + uint32_t(k) * 0x4000 - 0x2000 + 0x0800);
        int bright = (facing > 0 ? facing : 0) * (SHADES * 16 - 16) / 22000;
        if (bright > SHADES * 16 - 16) bright = SHADES * 16 - 16;
        if (y - top < 3) bright = SHADES * 16 - 16;
        const uint8_t* picture = s->pictures[k] + at * TILE;
        const uint8_t* threshold = BAYER4[y & 3];
        const uint8_t first = uint8_t(BASE + k * SHADES * INKS);
        const uint8_t shades[4] = {uint8_t(first + ((bright + threshold[0]) >> 4) * INKS), uint8_t(first + ((bright + threshold[1]) >> 4) * INKS),
                                   uint8_t(first + ((bright + threshold[2]) >> 4) * INKS), uint8_t(first + ((bright + threshold[3]) >> 4) * INKS)};
        for (int x = x0; x < x1; x++, u += du) row[x] = uint8_t(shades[x & 3] + picture[u >> 16 & (TILE - 1)]);
        // The edge between two faces catches the light.
        if (x0 > 0 && x0 < W - 1) row[x0] = row[x0 + 1] = color::Light;
      }
      if (left > right) left = right = 0;
      if (right > 1 && right <= W) row[right - 1] = row[right - 2] = color::Light;
      memset(row, s->bars[y], size_t(left));
      memset(row + right, s->bars[y], size_t(W - right));
    }
  }
} twister;

}  // namespace

Effect& fx_twister = twister;
