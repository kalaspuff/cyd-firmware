// The 40C3 logo at the bottom of a pool. Drops make ripples that bend it, and now and then Blahaj
// comes up and has a look.
// The water is a field of 160 x 120 heights: each becomes the mean of its neighbors, twice, minus
// what it was a step ago. Per cell, that's four additions a step. Per pixel: the slope of the water
// and a slow swell say which point of the floor one sees there, and that is looked up in a picture
// with a bit per pixel.
#include <cstring>

#include "assets/citizens.h"
#include "assets/logos.h"
#include "core/effect.h"
#include "core/sine.h"

namespace {

constexpr int CW = W / 2, CH = H / 2;
constexpr uint32_t STEP_MS = 22;

// ---- Colors: LIGHTS shades for each thing that one can see. The middle one is calm water.
constexpr int LIGHTS = 16, CALM = 6;
constexpr int FLOOR = color::FirstFree, GROUT = FLOOR + LIGHTS, LOGO = GROUT + LIGHTS;

constexpr uint32_t VISIT_MS = 9000, FIRST_VISIT_MS = 4000, STAY_MS = 4600;  // of Blahaj

struct State {
  int8_t now[CH * CW], before[CH * CW];
  uint32_t stepped;     // up to when, in steps
  uint32_t drop_at;     // ms
  uint16_t across[32];  // two pixels of the floor from each x on, without the logo and the lines across
  int8_t sway_x[CH], sway_y[CW];  // the swell: how far it moves the floor, in eighths of a pixel
  bool second;          // which field is which
};
static_assert(sizeof(State) <= ARENA_BYTES, "the state must fit the arena");

struct Water final : Effect {
  State* s = nullptr;

  const char* name() const override { return "water"; }
  bool races_beam() const override { return true; }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    s->drop_at = 600;
    for (int x = 0; x < 32; x++) s->across[x] = uint16_t((x < 2 ? GROUT : FLOOR) | ((x + 1) % 32 < 2 ? GROUT : FLOOR) << 8);
    const uint32_t dark = FIXED_RGB[color::Dark], teal = FIXED_RGB[color::Teal], light = FIXED_RGB[color::Light];
    const uint32_t colors[] = {mix_rgb(dark, teal, 105), mix_rgb(dark, teal, 180), FIXED_RGB[color::Green]};
    int first = FLOOR;
    for (const uint32_t c : colors) {
      for (int i = 0; i < LIGHTS; i++) pal.set(first + i, i <= CALM ? mix_rgb(dark, c, 112 + i * 24) : mix_rgb(c, light, (i - CALM) * 22));
      first += LIGHTS;
    }
  }

  // ---- The water

  // Pushes the water down in a circle.
  void push(int x, int y, int r, int depth) {
    int8_t* now = s->second ? s->before : s->now;
    for (int dy = -r; dy <= r; dy++) {
      for (int dx = -r; dx <= r; dx++) {
        const int d = dx * dx + dy * dy, cx = x + dx, cy = y + dy;
        if (d > r * r || cx < 1 || cy < 1 || cx >= CW - 1 || cy >= CH - 1) continue;
        int h = now[cy * CW + cx] - depth * (r * r - d) / (r * r);
        now[cy * CW + cx] = int8_t(h < -120 ? -120 : h);
      }
    }
  }

  void step() {
    const int8_t* now = s->second ? s->before : s->now;
    int8_t* next = s->second ? s->now : s->before;
    for (int y = 1; y < CH - 1; y++) {
      const int8_t* a = now + y * CW;
      int8_t* out = next + y * CW;
      for (int x = 1; x < CW - 1; x++) {
        int h = ((a[x - 1] + a[x + 1] + a[x - CW] + a[x + CW]) >> 1) - out[x];
        h -= (h + (h < 0 ? 63 : 0)) >> 6;  // loses a 64th, towards zero
        if (unsigned(h + 1) < 3) h = 0;    // and small ripples end
        out[x] = int8_t(h < -127 ? -127 : h > 127 ? 127 : h);
      }
    }
    s->second = !s->second;
  }

  // ---- What lies below

  // The colors of the floor at (x, y) and right of it, as they lie in memory.
  uint32_t look(int x, int y) const {
    constexpr int LEFT = (W - 152) / 2, UP = (H - 200) / 2;
    const uint32_t lx = uint32_t(x - LEFT), ly = uint32_t(y - UP);
    const uint32_t floor = (y & 31) < 2 ? GROUT * 0x101u : s->across[x & 31];
    if (lx >= 151 || ly >= 200) return floor;
    const uint8_t* bits = assets::LOGO_200.bits + ly * 19 + (lx >> 3);
    const uint32_t in = lx & 7, two = in < 7 ? bits[0] >> (6 - in) & 3 : (bits[0] & 1) << 1 | bits[1] >> 7;
    if (!two) return floor;
    if (two == 3) return LOGO * 0x101u;
    return two == 2 ? (floor & 0xFF00) | LOGO : (floor & 0xFF) | LOGO << 8;
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms;
    if (t >= s->drop_at) {
      const bool big = !ctx.rng.below(3);
      push(ctx.rng.range(12, CW - 12), ctx.rng.range(12, CH - 12), big ? 11 : 6, big ? 120 : 100);
      s->drop_at = t + uint32_t(ctx.rng.range(300, 1500));
    }
    // Where Blahaj is: 0 below the screen, 256 up.
    const uint32_t visit = t < FIRST_VISIT_MS ? 0 : (t - FIRST_VISIT_MS) % VISIT_MS;
    const bool right = t >= FIRST_VISIT_MS && (t - FIRST_VISIT_MS) / VISIT_MS & 1;
    const assets::Citizen& blahaj = assets::BLAHAJ_96;
    const int bx = right ? W - 6 - blahaj.body.w : 6;
    int up = 0;
    if (t >= FIRST_VISIT_MS && visit < STAY_MS) {
      const uint32_t in = visit < STAY_MS / 2 ? visit : STAY_MS - visit;
      up = in >= 700 ? 256 : 256 - int((700 - in) * (700 - in) / 1914);
    }

    uint32_t steps = t / STEP_MS - s->stepped;
    s->stepped = t / STEP_MS;
    if (steps > 3) steps = 3;
    for (; steps > 0; steps--) {
      if (up > 0 && up < 256) push((bx + blahaj.body.w / 2) / 2, CH - 8, 6, 26);
      step();
    }
    for (int y = 0; y < CH; y++) s->sway_x[y] = int8_t((sin16(t * 22 + uint32_t(y) * 900) + sin16(uint32_t(y) * 1700 - t * 31)) * 10 >> 15);
    for (int x = 0; x < CW; x++) s->sway_y[x] = int8_t((sin16(t * 27 + uint32_t(x) * 1000) + sin16(uint32_t(x) * 610 - t * 19)) * 10 >> 15);

    const int8_t* water = s->second ? s->before : s->now;
    for (int cy = 0; cy < CH; cy++) {
      const int8_t* h = water + cy * CW;
      const int8_t* above = cy ? h - CW : h;
      const int8_t* below = cy < CH - 1 ? h + CW : h;
      const int y = cy * 2, sway = s->sway_x[cy];
      canvas.row(y + 1);
      uint16_t* a = reinterpret_cast<uint16_t*>(canvas.px + y * W);
      uint16_t* b = a + CW;
      for (int cx = 0; cx < CW; cx++) {
        // The outermost cells are always 0, so h[-1] and h[CW] are too.
        const int dx = (cx ? h[cx - 1] : 0) - (cx < CW - 1 ? h[cx + 1] : 0), dy = above[cx] - below[cx];
        const int x = cx * 2 + ((dx * 4 + sway) >> 3), v = y + ((dy * 4 + s->sway_y[cx]) >> 3);
        int shine = CALM + ((dx * 2 + dy * 2 + sway + s->sway_y[cx]) >> 4);
        if (unsigned(shine) >= unsigned(LIGHTS)) shine = shine < 0 ? 0 : LIGHTS - 1;
        a[cx] = uint16_t(look(x, v) + uint32_t(shine) * 0x101);
        b[cx] = uint16_t(look(x, v + 1) + uint32_t(shine) * 0x101);
      }
    }
    if (up) {
      static constexpr uint8_t COLORS[16] = {0, 1, 2, 3, 4, 5, 6, assets::SKIP, 8, 9, 10, 11, 12, 13, 14, assets::SKIP};
      const int look_x = visit < 1300 ? 0 : sin16((visit - 1300) * 32) * 100 >> 15;
      const uint32_t blink = visit > 3500 && visit < 3700 ? 100 : 0;
      assets::draw(canvas, blahaj, bx, H + 4 - (blahaj.body.h * up >> 8), look_x, -20, int(blink), COLORS);
    }
  }
} water;

}  // namespace

Effect& fx_water = water;
