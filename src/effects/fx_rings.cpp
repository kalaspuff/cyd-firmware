// Two sets of rings that drift across each other. It is also the example of how to write an effect:
// copy this file to fx_<name>.cpp, rename what is called rings, and add a line to registry.cpp.
#include "core/effect.h"
#include "core/sine.h"

namespace {

constexpr int SHIFT = 5;  // the distance table has an entry for every 32 of r * r
constexpr int DISTANCES = (W * W + H * H) >> SHIFT;
constexpr int BASE = color::FirstFree;

// Big state goes in the arena, not in members: those take memory while other effects play.
struct State {
  uint8_t distance[DISTANCES + 1];
};

struct Rings final : Effect {
  State* s = nullptr;

  const char* name() const override { return "rings"; }
  Group group() const override { return Group::Pattern; }
  bool races_beam() const override { return true; }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    for (int i = 0; i <= DISTANCES; i++) s->distance[i] = uint8_t(isqrt(uint32_t(i) << SHIFT));
    // Colors 0 to 31 are where one set of rings is lit, and 32 to 63 where both or none are.
    pal.gradient(BASE, BASE + 31, FIXED_RGB[color::Teal], FIXED_RGB[color::Lavender]);
    pal.gradient(BASE + 32, BASE + 63, FIXED_RGB[color::Dark], mix_rgb(FIXED_RGB[color::Dark], FIXED_RGB[color::Teal], 60));
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms;
    // Angles are 65536 to the turn, so t * 9 goes around once in 7.3 seconds.
    const int ax = W / 2 + sin16(t * 9) * 110 / 32768, ay = H / 2 + cos16(t * 7) * 80 / 32768;
    const int bx = W / 2 + cos16(t * 6) * 120 / 32768, by = H / 2 + sin16(t * 11) * 70 / 32768;
    const uint32_t grow = t / 24;

    for (int y = 0; y < H; y++) {
      uint8_t* row = canvas.row(y);
      // r * r along the row, by differences rather than a multiplication for each pixel.
      int ra = ax * ax + (y - ay) * (y - ay), da = 1 - 2 * ax;
      int rb = bx * bx + (y - by) * (y - by), db = 1 - 2 * bx;
      for (int x = 0; x < W; x++) {
        const uint32_t a = s->distance[ra >> SHIFT] - grow, b = s->distance[rb >> SHIFT] - grow;
        const uint32_t same = (~(a ^ b) & 16) << 1;
        row[x] = uint8_t(BASE + same + ((a + b) >> 3 & 31));
        ra += da, da += 2;
        rb += db, db += 2;
      }
    }
  }
} rings;

}  // namespace

Effect& fx_rings = rings;
