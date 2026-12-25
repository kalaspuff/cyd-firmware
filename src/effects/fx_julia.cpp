// A Julia set that never holds still: its constant walks around the edge of the Mandelbrot set,
// where the prettiest ones live. In bands of the style guide's colors with a dithered seam.
// The set looks the same upside down, so only the upper half is worked out, at half resolution, and
// the lower one is that half turned around. Per point: three multiplications for each step, in
// 20.12 fixed point, and one lookup at the end.
#include <cmath>

#include "core/effect.h"
#include "core/sine.h"
#include "effects/dither.h"

namespace {

constexpr int CW = W / 2, CH = H / 2;  // blocks
constexpr int ONE = 4096;
constexpr int STEPS = 44;             // at most, for a point
constexpr uint32_t FAR = 8u << 24;    // |z| * |z| from which on it's leaving, in 8.24
constexpr int SHIFT = 21, PARTS = 90 << (24 - SHIFT);
constexpr int BASE = color::FirstFree;
constexpr int FINE = 16;              // parts of a step

struct State {
  uint8_t part[PARTS];  // how far on to the next step it is, for the |z| * |z| it left with
};

struct Julia final : Effect {
  State* s = nullptr;

  const char* name() const override { return "julia"; }
  Group group() const override { return Group::Pattern; }
  bool races_beam() const override { return true; }
  uint32_t duration_ms() const override { return 3 * 8700; }

  void start(FrameCtx& ctx, Canvas&, Palette&) override {
    s = ctx.arena.make<State>();
    for (int i = 0; i < PARTS; i++) {
      const float r2 = float(i) / float(1 << (24 - SHIFT));
      const float k = r2 <= 8 ? 0 : log2f(log2f(r2) / 3);
      // Each band is flat for its first half, and goes over to the next in the second.
      const int within = k >= 1 ? 0 : FINE - 1 - int(k * FINE);
      s->part[i] = uint8_t(within < FINE / 2 ? 0 : within * 2 - FINE + 1);
    }
  }

  // The bands, from the outside in, and what glitters at the edge. Every few seconds the next set.
  static void colors(uint32_t t, Palette& pal) {
    static constexpr int BANDS = 7, SETS = 3;
    static constexpr uint8_t OF[SETS][BANDS] = {
        {color::Purple, color::Pink, color::Coral, color::Orange, color::Yellow, color::Yellow, color::Light},
        {color::Forest, color::Forest, color::Green, color::Green, color::Teal, color::Light, color::Light},
        {color::Lavender, color::Lavender, color::Teal, color::Teal, color::Light, color::Yellow, color::Pink},
    };
    constexpr uint32_t STAY = 8700, BLEND = 1500;
    const uint32_t set = t / STAY % SETS, in = t % STAY;
    const int k = in < STAY - BLEND ? 0 : int((in - (STAY - BLEND)) * 256 / BLEND);
    const uint32_t dark = FIXED_RGB[color::Dark];
    for (int i = 0; i <= STEPS + 1; i++) {
      // Two steps of nothing, then a band for each step, and later on fewer.
      const int band = i < 2 ? 0 : i < 7 ? i - 2 : i < 10 ? 5 : 6;
      const uint32_t c = mix_rgb(FIXED_RGB[OF[set][band]], FIXED_RGB[OF[(set + 1) % SETS][band]], k);
      pal.set(BASE + i, i < 2 ? dark : i < 5 ? mix_rgb(dark, c, 70 + (i - 2) * 80) : c);
    }
    pal.set(BASE + STEPS + 2, dark);
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    const uint32_t t = ctx.t_ms;
    colors(t, pal);
    // Just outside of the big heart, c = e^ia / 2 - e^2ia / 4. It stays out of the cusp on the
    // right, where the set falls into dust.
    const uint32_t a = 0x8000 + uint32_t(sin16(t * 65536 / 52000 + 0xE000) * 3 / 4);
    const int out = 4096 + 90 + (sin16(t * 9) * 60 >> 15);
    const int cr = ((cos16(a) >> 4) - (cos16(2 * a) >> 5)) * out >> 12;
    const int ci = ((sin16(a) >> 4) - (sin16(2 * a) >> 5)) * out >> 12;
    // It turns, and breathes.
    const uint32_t turn = t * 2 + uint32_t(sin16(t * 3) / 4);
    const int zoom = 94 + (sin16(t * 5 + 0xC000) * 12 >> 15);  // units per block
    const int ux = cos16(turn) * zoom >> 7, uy = sin16(turn) * zoom >> 7;  // in 1/256 units

    for (int y = 0; y < CH / 2; y++) {
      canvas.row(2 * y + 1);
      uint8_t* out0 = canvas.px + 2 * y * W;
      const uint8_t* threshold = BAYER4[y & 3];
      const int dy = 2 * y + 1 - CH, dx = 1 - CW;
      int px = (dx * ux - dy * uy) / 2, py = (dx * uy + dy * ux) / 2;
      for (int x = 0; x < CW; x++, out0 += 2, px += ux, py += uy) {
        int zr = px >> 8, zi = py >> 8, n = 0;
        uint32_t r2;
        for (;;) {
          const int rr = zr * zr, ii = zi * zi;
          r2 = uint32_t(rr) + uint32_t(ii);
          if (r2 > FAR || n == STEPS) break;
          zi = (zr * zi >> 11) + ci;
          zr = ((rr - ii) >> 12) + cr;
          n++;
        }
        uint8_t c = BASE + STEPS + 2;
        if (r2 > FAR) {
          const uint32_t i = r2 >> SHIFT;
          c = uint8_t(BASE + n + (s->part[i < PARTS ? i : PARTS - 1] > threshold[x & 3]));
        }
        out0[0] = out0[1] = out0[W] = out0[W + 1] = c;
      }
    }
    for (int y = H / 2; y < H; y++) {
      uint8_t* row = canvas.row(y);
      const uint8_t* from = canvas.px + (H - y) * W - 1;
      for (int x = 0; x < W; x++) row[x] = *from--;
    }
  }
} julia;

}  // namespace

Effect& fx_julia = julia;
