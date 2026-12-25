// Kefrens bars: ribbons that wind down the screen, named after the Amiga group that made them.
// Every row paints a small piece of each ribbon into one line, over what the rows above left there,
// and shows the line. So per row there are a copy of 320 bytes and a few short pieces.
#include <cstring>

#include "core/effect.h"
#include "core/sine.h"

namespace {

constexpr int RIBBONS = 4;
constexpr int SHADES = 10;  // of a ribbon, from its edge to its middle
constexpr int DEPTHS = 4;   // how far back it is
constexpr int RAMPS = color::FirstFree;
constexpr uint8_t COLORS[RIBBONS] = {color::Green, color::Pink, color::Teal, color::Yellow};

struct State {
  alignas(4) uint8_t line[W];
};

struct Kefrens final : Effect {
  State* s = nullptr;

  const char* name() const override { return "kefrens"; }
  Group group() const override { return Group::Pattern; }
  bool races_beam() const override { return true; }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    const uint32_t dark = FIXED_RGB[color::Dark], light = FIXED_RGB[color::Light];
    for (int i = 0; i < RIBBONS; i++) {
      for (int d = 0; d < DEPTHS; d++) {
        for (int k = 0; k < SHADES; k++) {
          const uint32_t c = FIXED_RGB[COLORS[i]];
          const uint32_t full = k == 0 ? dark : k < 7 ? mix_rgb(dark, c, 50 + k * 34) : mix_rgb(c, light, (k - 6) * 70);
          pal.set(RAMPS + (i * DEPTHS + d) * SHADES + k, mix_rgb(dark, full, 130 + d * 42));
        }
      }
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms;
    // How the ribbons wind changes slowly.
    const int swing = 74 + (sin16(t * 5) * 26 >> 15), sway = 54 + (sin16(t * 7 + 20000) * 30 >> 15);
    const uint32_t tight = uint32_t(330 + (sin16(t * 4 + 8000) * 170 >> 15));
    const uint32_t bend = uint32_t(210 + (sin16(t * 6) * 120 >> 15));

    memset(s->line, color::Dark, W);
    for (int y = 0; y < H; y++) {
      const uint32_t row = uint32_t(y);
      const int middle = W / 2 + (sin16(t * 13 + row * bend) * sway >> 15);
      // From the back to the front: with four of them a quarter turn apart, that is a rotation.
      const uint32_t a = t * 26 + row * tight + uint32_t(sin16(t * 9 + row * 170));
      const uint32_t first = (a + 0x4000 + 0x2000) >> 14;
      static constexpr uint8_t ORDER[RIBBONS] = {2, 1, 3, 0};
      for (const uint8_t o : ORDER) {
        const uint32_t i = (o - first) & 3;
        const uint32_t angle = a + i * 0x4000;
        const int near = cos16(angle - 0x4000) + 32768;  // 0 to 65535
        const int x = middle + (sin16(angle - 0x4000) * swing >> 15);
        const int half = 13 + (near * 17 >> 16);
        ribbon(x, half, RAMPS + int(i * DEPTHS + uint32_t(near >> 14)) * SHADES);
      }
      memcpy(canvas.row(y), s->line, W);
    }
  }

  void ribbon(int x, int half, int ramp) {
    const int step = (SHADES << 8) / half;
    int k = 0;
    for (int i = 0; i < half; i++, k += step) {
      const uint8_t c = uint8_t(ramp + (k >> 8));
      const int left = x - half + i, right = x + half - 1 - i;
      if (unsigned(left) < unsigned(W)) s->line[left] = c;
      if (unsigned(right) < unsigned(W)) s->line[right] = c;
    }
  }
} kefrens;

}  // namespace

Effect& fx_kefrens = kefrens;
