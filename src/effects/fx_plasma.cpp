// Plasma, printed: flat bands of the style guide's colors with a dithered seam between them.
// Per 2x2 block: three sine lookups, one distance lookup and a dither compare, and two rows of
// two pixels to store.
#include "core/effect.h"
#include "core/sine.h"
#include "effects/dither.h"

namespace {

constexpr int CW = W / 2, CH = H / 2;  // blocks
constexpr int SHIFT = 4;               // the distance table has an entry for every 16 of r * r
constexpr int FAR = 180;               // blocks: no point is further from a center of the rings
constexpr int BANDS = 8;
constexpr int BASE = color::FirstFree;

struct State {
  uint8_t distance[(FAR * FAR >> SHIFT) + 1];
  uint8_t band[256];  // where a height lies: the band times 16, and how far on to the next one
  int16_t column[CW];
};

struct Plasma final : Effect {
  State* s = nullptr;

  const char* name() const override { return "plasma"; }
  Group group() const override { return Group::Pattern; }
  bool races_beam() const override { return true; }

  void start(FrameCtx& ctx, Canvas&, Palette&) override {
    s = ctx.arena.make<State>();
    for (int i = 0; i <= FAR * FAR >> SHIFT; i++) s->distance[i] = uint8_t(isqrt(uint32_t(i) << SHIFT));
    for (int i = 0; i < 256; i++) {
      // Each band is flat for the first half, and goes over to the next in the second.
      const int within = i % (256 / BANDS) * 16 / (256 / BANDS);
      s->band[i] = uint8_t(i / (256 / BANDS) << 4 | (within < 8 ? 0 : within * 2 - 15));
    }
  }

  void colors(uint32_t t, Palette& pal) {
    // The accent goes from pink to yellow to teal and back, 8 seconds each.
    static constexpr uint8_t ACCENTS[] = {color::Pink, color::Yellow, color::Teal};
    const uint32_t step = t / 8000, in = t % 8000;
    const uint32_t accent = mix_rgb(FIXED_RGB[ACCENTS[step % 3]], FIXED_RGB[ACCENTS[(step + 1) % 3]],
                                    in < 7000 ? 0 : int(in - 7000) * 256 / 1000);
    const uint32_t dark = FIXED_RGB[color::Dark], forest = FIXED_RGB[color::Forest], green = FIXED_RGB[color::Green];
    const uint32_t bands[BANDS] = {dark, dark, forest, green, FIXED_RGB[color::Light], green, forest, accent};
    for (int i = 0; i <= BANDS; i++) pal.set(BASE + i, bands[i % BANDS]);
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    const uint32_t t = ctx.t_ms;
    colors(t, pal);

    // Angles are 256 to the turn here. The waves wander, and slowly stretch.
    const int bend = sin16(t * 3) >> 9;  // -64 to 63
    for (int x = 0; x < CW; x++) s->column[x] = int16_t(sin8(uint32_t(x * (340 + bend) >> 8) + t / 23));
    const int cx = CW / 2 + sin16(t * 5) * 60 / 32768, cy = CH / 2 + cos16(t * 4) * 45 / 32768;
    const uint32_t flow = t / 20, ring = t / 14;

    for (int y = 0; y < CH; y++) {
      canvas.row(2 * y + 1);
      uint8_t* out = canvas.px + 2 * y * W;
      const uint8_t* threshold = BAYER4[y & 3];
      const int wave = sin8(uint32_t(y * (420 - bend) >> 8) - t / 17);
      uint32_t slant = uint32_t(y * (200 + 2 * bend)) + t * 11;
      int r2 = cx * cx + (y - cy) * (y - cy), dr = 1 - 2 * cx;
      for (int x = 0; x < CW; x++, out += 2) {
        const int height = s->column[x] + wave + sin8(slant >> 8) + sin8(s->distance[r2 >> SHIFT] * 2u - ring);
        const int b = s->band[(uint32_t(height + 512) / 2 + flow) & 255];
        const uint8_t c = uint8_t(BASE + (b >> 4) + ((b & 15) > threshold[x & 3]));
        out[0] = out[1] = out[W] = out[W + 1] = c;
        slant += 260;
        r2 += dr, dr += 2;
      }
    }
  }
} plasma;

}  // namespace

Effect& fx_plasma = plasma;
