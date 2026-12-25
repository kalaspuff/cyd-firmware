// A flight through a bending tunnel, papered with the style guide's squares. It speeds up and
// slows down, and pink rings come by.
// Where the paper lies is worked out for one point in 8x8 pixels. Per pixel between them: two
// additions, one lookup in the paper and one in a table of colors.
#include <cmath>
#include <cstring>

#include "assets/tiles.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/dither.h"

namespace {

constexpr int STEP = 8;
constexpr int GW = W / STEP + 1, GH = H / STEP + 1;
constexpr int BASE = color::FirstFree;
constexpr int FOGS = 8;  // how bright: 0 is all dark
constexpr int INKS = 8;  // from ground to ink
constexpr int TILE = 64;
constexpr int DEPTH = 9000;  // pixels of paper, times the distance from the middle

// The paper is 8 tiles around: a turn is 65536, so a pixel of it is 128.
struct Point {
  uint16_t around;
  int32_t depth;  // pixels of the paper, 24.8
  int16_t light;  // 0 to 225: with the most that dithering adds, the brightest fog
};

enum Paper : uint8_t { GreenInk, GreenGround, Accent, PAPERS };

struct State {
  uint8_t paper[TILE * TILE];
  uint16_t arc[257];     // the angle whose tangent is i / 256
  Point rows[2][GW];
};

struct Tunnel final : Effect {
  State* s = nullptr;

  const char* name() const override { return "tunnel"; }
  Group group() const override { return Group::Flight; }
  bool races_beam() const override { return true; }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    for (int i = 0; i < TILE * TILE; i++) s->paper[i] = uint8_t(assets::TILE_SQUARES.at(i % TILE, i / TILE) / 2);
    for (int i = 0; i <= 256; i++) s->arc[i] = uint16_t(atanf(float(i) / 256) * 10430.378f);
    const uint32_t dark = FIXED_RGB[color::Dark], green = FIXED_RGB[color::Green], pink = FIXED_RGB[color::Pink];
    const uint32_t pairs[PAPERS][2] = {{mix_rgb(dark, green, 40), FIXED_RGB[color::Light]}, {green, dark}, {pink, dark}};
    for (int p = 0; p < PAPERS; p++)
      for (int f = 0; f < FOGS; f++) {
        const int first = BASE + (p * FOGS + f) * INKS, fog = f * 256 / (FOGS - 1);
        pal.gradient(first, first + INKS - 1, mix_rgb(dark, pairs[p][0], fog), mix_rgb(dark, pairs[p][1], fog));
      }
  }

  // The angle of (x, y), 65536 to the turn.
  uint16_t angle(int x, int y) const {
    const int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (!ax && !ay) return 0;
    const int a = ax >= ay ? s->arc[ay * 256 / ax] : 0x4000 - s->arc[ax * 256 / ay];
    const int half = x < 0 ? 0x8000 - a : a;
    return uint16_t(y < 0 ? -half : half);
  }

  void fill(Point* row, int y, uint32_t t, int turn, int32_t ahead) const {
    // The far end is off the middle, and what is nearer less so.
    const int bx = sin16(t * 11) * 70 / 32768 + sin16(t * 5) * 30 / 32768, by = sin16(t * 8 + 9000) * 52 / 32768;
    for (int i = 0; i < GW; i++) {
      const int x0 = i * STEP - W / 2, y0 = y - H / 2;
      const int off = int(isqrt(uint32_t(x0 * x0 + y0 * y0) * 16));  // quarters of a pixel
      const int bend = off < 800 ? 800 - off : 0;
      const int x = x0 * 16 - bx * 16 * bend / 800, y1 = y0 * 16 - by * 16 * bend / 800;  // sixteenths
      const int r = int(isqrt(uint32_t(x * x + y1 * y1))) + 1;
      const int light = (r - 16 * 13) / 5;
      row[i] = Point{uint16_t(angle(x, y1) + turn), DEPTH * 16 * 256 / r + ahead, int16_t(light < 0 ? 0 : light > 225 ? 225 : light)};
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms;
    // 210 pixels of paper a second, give or take 170.
    const int32_t ahead = int32_t(t * 210 * 32 / 125) - (cos16(t * 14) * 130 >> 7) + 33280;
    const int turn = int(t * 2) + sin16(t * 6) / 3;

    // Tiles are solid and lined by turns; every eighth ring is pink.
    Point *upper = s->rows[0], *lower = s->rows[1];
    fill(lower, 0, t, turn, ahead);
    for (int gy = 0; gy < GH - 1; gy++) {
      Point* const swap = upper;
      upper = lower, lower = swap;
      fill(lower, (gy + 1) * STEP, t, turn, ahead);
      for (int j = 0; j < STEP; j++) {
        const int y = gy * STEP + j;
        uint8_t* out = canvas.row(y);
        const uint8_t* threshold = BAYER4[y >> 1 & 3];
        auto between = [j](int a, int b) { return a + (b - a) * j / STEP; };
        for (int gx = 0; gx < GW - 1; gx++, out += STEP) {
          const Point &a = upper[gx], &b = upper[gx + 1], &c = lower[gx], &d = lower[gx + 1];
          int light = between(a.light, c.light);
          const int light_to = between(b.light, d.light);
          if (light <= 0 && light_to <= 0) {
            memset(out, color::Dark, STEP);
            continue;
          }
          // Differences of angles, so that it doesn't matter where the turn ends.
          const int left = a.around + int16_t(c.around - a.around) * j / STEP;
          const int right = b.around + int16_t(d.around - b.around) * j / STEP;
          int u = left, v = between(a.depth, c.depth);
          const int du = int16_t(right - left) / STEP, dv = (between(b.depth, d.depth) - v) / STEP;
          const int dl = (light_to - light) / STEP;
          for (int i = 0; i < STEP; i++) {
            const uint32_t pu = uint32_t(u) >> 7, pv = uint32_t(v) >> 8;
            const int fog = (light + threshold[i >> 1 & 3] * 2) >> 5;
            const int look = (pv & 7 * 64) == 0 ? Accent : (pu ^ pv) & 64 ? GreenGround : GreenInk;
            out[i] = uint8_t(BASE + (look * FOGS + fog) * INKS + s->paper[(pv & 63) * TILE + (pu & 63)]);
            u += du, v += dv, light += dl;
          }
        }
      }
    }
  }
} tunnel;

}  // namespace

Effect& fx_tunnel = tunnel;
