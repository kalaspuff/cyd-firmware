// Conway's Game of Life. A citizen loses two of three cells, and what is left lives on by the rules.
// Then a wave leaves nothing but one glider, which grows until it is the hacker emblem.
// A cell that is born takes the color of most of its three parents. Cells that die leave a dark
// trace. The field joins at its edges. Only cells that changed are painted; the glider at the end is
// painted whole, at any size.
#include <cmath>

#include "assets/citizens.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/ease.h"

namespace {

constexpr int CELL = 5, GW = W / CELL, GH = H / CELL;
constexpr int BASE = color::FirstFree;
constexpr int HUES = 6;
constexpr uint8_t COLORS[HUES] = {color::Light, color::Green, color::Pink, color::Orange, color::Yellow, color::Teal};
// Each hue: its color, just born, and FADE steps of the trace it leaves.
constexpr int FADE = 6, LOOKS = 2 + FADE;
constexpr int GRID = BASE + HUES * LOOKS, FRAME = GRID + 1;  // the lines around the emblem, and its own

constexpr uint32_t STILL_MS = 2400;    // the citizen, before it starts to live
constexpr uint32_t CLEAR_MS = 13500;   // the wave that leaves one glider
constexpr uint32_t ZOOM_MS = 15200, ZOOM_LENGTH = 4200;
constexpr uint32_t END_MS = 23500;
constexpr float EMBLEM = 68;  // the size of its cells

// The four steps of a glider. Then it's the first again, one cell further to the right and down.
constexpr uint8_t GLIDER[4][5][2] = {
    {{1, 0}, {2, 1}, {0, 2}, {1, 2}, {2, 2}},
    {{0, 1}, {2, 1}, {1, 2}, {2, 2}, {1, 3}},
    {{2, 1}, {0, 2}, {2, 2}, {1, 3}, {2, 3}},
    {{1, 1}, {2, 2}, {3, 2}, {1, 3}, {2, 3}},
};
constexpr int GLIDER_X = GW / 2 - 6, GLIDER_Y = GH / 2 - 6;  // where it starts
constexpr int LAST_AGE = 40;  // a multiple of 4, as the emblem is the first step

struct State {
  uint8_t cells[GW * GH];  // 0 is empty, 1 to HUES a living cell's color
  uint8_t next[GW * GH];
  uint8_t look[GW * GH];   // the palette index that is on the screen
  uint8_t fade[GW * GH];   // how old the trace is, and its hue
  uint32_t due;            // when the next generation comes
  int generation;
  int age;                 // of the glider, in generations
};

struct Life final : Effect {
  State* s = nullptr;

  const char* name() const override { return "life"; }
  Group group() const override { return Group::Citizens; }
  uint32_t duration_ms() const override { return END_MS; }

  void start(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    s = ctx.arena.make<State>();
    const uint32_t dark = FIXED_RGB[color::Dark], light = FIXED_RGB[color::Light];
    for (int h = 0; h < HUES; h++) {
      const uint32_t c = FIXED_RGB[COLORS[h]];
      const int first = BASE + h * LOOKS;
      pal.set(first, c);
      pal.set(first + 1, mix_rgb(c, light, 130));
      for (int f = 0; f < FADE; f++) pal.set(first + 2 + f, mix_rgb(dark, c, 90 - f * 14));
    }

    // The big cat, one cell for each of its pixels.
    canvas.fill(color::Dark);
    const assets::Citizen& cat = assets::BIG_CAT_48;
    assets::draw(canvas, cat, (GW - cat.body.w) / 2, 0);
    for (int y = 0; y < GH; y++)
      for (int x = 0; x < GW; x++) {
        const uint8_t c = canvas.px[y * W + x];
        uint8_t hue = 0;
        for (int h = 0; h < HUES; h++)
          if (COLORS[h] == c) hue = uint8_t(h + 1);
        s->next[y * GW + x] = hue;
      }
    canvas.fill(color::Dark);
    s->due = STILL_MS;
  }

  void paint(Canvas& canvas, int i, uint8_t c) {
    if (s->look[i] == c) return;
    s->look[i] = c;
    canvas.rect(i % GW * CELL, i / GW * CELL, CELL - 1, CELL - 1, c);
  }

  void step() {
    for (int y = 0; y < GH; y++) {
      const uint8_t* up = s->cells + (y ? y - 1 : GH - 1) * GW;
      const uint8_t* here = s->cells + y * GW;
      const uint8_t* down = s->cells + (y < GH - 1 ? y + 1 : 0) * GW;
      uint8_t* out = s->next + y * GW;
      for (int x = 0; x < GW; x++) {
        const int l = x ? x - 1 : GW - 1, r = x < GW - 1 ? x + 1 : 0;
        const uint8_t around[8] = {up[l], up[x], up[r], here[l], here[r], down[l], down[x], down[r]};
        int count = 0;
        for (uint8_t a : around) count += a != 0;
        if (here[x]) {
          out[x] = count == 2 || count == 3 ? here[x] : 0;
        } else if (count == 3) {
          uint8_t p[3] = {};
          int n = 0;
          for (uint8_t a : around)
            if (a) p[n++] = a;
          out[x] = p[1] == p[2] ? p[1] : p[0];
        } else {
          out[x] = 0;
        }
      }
    }
    s->generation++;
  }

  void show(Canvas& canvas) {
    for (int i = 0; i < GW * GH; i++) {
      const uint8_t was = s->cells[i], is = s->next[i];
      if (is) {
        paint(canvas, i, uint8_t(BASE + (is - 1) * LOOKS + (was ? 0 : 1)));
        s->fade[i] = 0;
      } else if (was) {
        s->fade[i] = uint8_t((was - 1) * LOOKS + 2);
        paint(canvas, i, uint8_t(BASE + s->fade[i]));
      } else if (s->fade[i]) {
        if (++s->fade[i] % LOOKS == 0) s->fade[i] = 0;
        paint(canvas, i, s->fade[i] ? uint8_t(BASE + s->fade[i]) : uint8_t(color::Dark));
      }
      s->cells[i] = is;
    }
  }

  // Everything within r cells of the middle dies, and the glider moves on.
  void clear(int r) {
    for (int y = 0; y < GH; y++)
      for (int x = 0; x < GW; x++) {
        const int dx = x - GW / 2, dy = y - GH / 2;
        if (dx * dx + dy * dy < r * r) s->next[y * GW + x] = 0;
      }
    for (const auto& at : GLIDER[s->age & 3]) s->next[(GLIDER_Y + s->age / 4 + at[1]) * GW + GLIDER_X + s->age / 4 + at[0]] = 1;
  }

  // The glider alone, with cells of any size.
  void emblem(Canvas& canvas, Palette& pal, float k, float done) {
    const float size = CELL * powf(EMBLEM / CELL, k);
    const uint32_t dark = FIXED_RGB[color::Dark], green = FIXED_RGB[color::Green];
    const int seen = int(256 * clamp01(k * 4));
    pal.set(GRID, mix_rgb(dark, green, int(float(seen) * 0.36f * (1 - done))));
    pal.set(FRAME, mix_rgb(dark, green, int(float(seen) * (0.36f + 0.64f * done))));
    canvas.fill(color::Dark);

    // The screen's middle is where the glider's is, which moves evenly.
    const float moved = float(s->age / 4) + (s->age >= LAST_AGE ? 0 : float(s->age & 3) / 4);
    const float far = 1.5f + mix(moved, float(LAST_AGE / 4), k);
    const float left = W / 2 - far * size, top = H / 2 - far * size;  // of the glider's first cell
    const int pen = size > 30 ? 4 : size > 16 ? 2 : 1;
    if (size > 8) {
      for (int i = int(-left / size) - 1; left + float(i) * size < W + 4; i++) canvas.rect(iround(left + float(i) * size) - pen / 2, 0, pen, H, GRID);
      for (int i = int(-top / size) - 1; top + float(i) * size < H + 4; i++) canvas.rect(0, iround(top + float(i) * size) - pen / 2, W, pen, GRID);
      const int first = LAST_AGE / 4;
      const int x0 = iround(left + float(first) * size), y0 = iround(top + float(first) * size), wide = iround(size * 3);
      for (int i = 0; i <= 3 && done > 0; i++) {
        const int at = iround(size * float(i)) - pen / 2;
        canvas.rect(x0 + at, y0 - pen / 2, pen, wide + pen, FRAME), canvas.rect(x0 - pen / 2, y0 + at, wide + pen, pen, FRAME);
      }
    }
    for (const auto& at : GLIDER[s->age & 3]) {
      const float x = left + float(s->age / 4 + at[0]) * size, y = top + float(s->age / 4 + at[1]) * size;
      if (size < 12) canvas.rect(iround(x), iround(y), iround(size) - 1, iround(size) - 1, color::Light);
      else canvas.disc(iround(x + size / 2), iround(y + size / 2), iround(size * 0.37f), color::Light);
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    const uint32_t t = ctx.t_ms;
    if (t < STILL_MS) {
      // It appears cell by cell.
      const int shown = int(257 * progress(t, 0, 800));
      for (int i = 0; i < GW * GH; i++)
        if (s->next[i] && !s->cells[i] && int(uint32_t(i) * 2654435761u >> 24) < shown) s->cells[i] = s->next[i], paint(canvas, i, uint8_t(BASE + (s->next[i] - 1) * LOOKS));
      return;
    }
    if (!s->generation) {
      // A full field would die at once, but for its edge.
      for (int i = 0; i < GW * GH; i++)
        if (ctx.rng.below(100) < 62) s->next[i] = 0;
      show(canvas);
      s->generation = 1;
      s->due = t + 700;
    }
    if (t < ZOOM_MS) {
      while (t >= s->due) {
        step();
        if (t >= CLEAR_MS) s->age++, clear(int((t - CLEAR_MS) / 22));
        show(canvas);
        // Slowly at first, so that one can see how it falls apart.
        s->due += s->generation < 10 ? 380 - uint32_t(s->generation) * 30 : 80;
        if (t > s->due + 200) s->due = t;
      }
      return;
    }
    // It walks slower as it gets larger, and stops as the emblem.
    if (s->age < LAST_AGE && t >= s->due) s->age++, s->due = t + 80 + (t - ZOOM_MS) / 14;
    emblem(canvas, pal, ease_both(progress(t, ZOOM_MS, ZOOM_LENGTH)), s->age < LAST_AGE ? 0 : progress(t, ZOOM_MS + ZOOM_LENGTH, 700));
  }
} life;

}  // namespace

Effect& fx_life = life;
