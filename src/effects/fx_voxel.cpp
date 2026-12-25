// A flight over hills in the style guide's greens, towards a sun that sets behind them.
// The hills are a map of 128 x 128 heights, which the compiler works out, so it stays in flash. From
// near to far, a line of the map as wide as the view is drawn into a buffer of 160 x 180: only what
// is higher on the screen than all before. The rows then come from the buffer or from the sky.
// Per pair of pixels in the buffer: one step of a blend between four heights, for each distance.
#include <cstring>

#include "core/effect.h"
#include "core/sine.h"
#include "effects/dither.h"

namespace {

// ---- The map

constexpr int SIZE = 128;
constexpr int LAKE = 66;  // what is lower is under water

constexpr uint32_t hash(uint32_t x, uint32_t y, uint32_t seed) {
  uint32_t h = x * 374761393u + y * 668265263u + seed * 2147483647u;
  h = (h ^ h >> 13) * 1274126177u;
  return (h ^ h >> 16) & 255;
}

// Noise of `cells` cells across the map, 0 to 255, that repeats without a seam.
constexpr int noise(int x, int y, int cells, uint32_t seed) {
  const int step = SIZE / cells;
  const uint32_t cx = uint32_t(x / step), cy = uint32_t(y / step), n = uint32_t(cells);
  const int fx = x % step * 256 / step, fy = y % step * 256 / step;
  const int sx = fx * fx / 256 * (768 - 2 * fx) / 256, sy = fy * fy / 256 * (768 - 2 * fy) / 256;
  const int a = int(hash(cx, cy, seed)), b = int(hash((cx + 1) % n, cy, seed));
  const int c = int(hash(cx, (cy + 1) % n, seed)), d = int(hash((cx + 1) % n, (cy + 1) % n, seed));
  const int top = a * 256 + (b - a) * sx, bottom = c * 256 + (d - c) * sx;
  return (top + (bottom - top) / 256 * sy) / 256;
}

struct Map {
  uint8_t height[SIZE * SIZE];
};

constexpr Map make_map() {
  Map m{};
  for (int y = 0; y < SIZE; y++) {
    for (int x = 0; x < SIZE; x++) {
      int ridge = noise(x, y, 8, 2) - 128;
      ridge = 255 - 2 * (ridge < 0 ? -ridge : ridge);
      int h = (noise(x, y, 4, 1) * 9 + ridge * 5 + noise(x, y, 16, 3) * 3 + noise(x, y, 32, 4)) / 18;
      h = (h - 128) * 7 / 4 + 118;
      m.height[y * SIZE + x] = uint8_t(h < LAKE ? LAKE : h > 255 ? 255 : h);
    }
  }
  return m;
}
constexpr Map MAP = make_map();

// ---- The view

// Land has a color for each band of height, like on a map, with a line between them, and 5 shades for how
// steep they are.
constexpr int BANDS = 12, STEEP = 5, WATER = BANDS + STEEP - 1, LINE = WATER + 1, MATERIALS = LINE + 1;
constexpr int BAND = 11 * 256;  // of height, from line to line

constexpr int COLUMNS = W / 2;
constexpr int TOP = 60, ROWS = H - TOP;  // hills reach no higher than this row
constexpr int STEPS = 100;                // distances
constexpr int FOGS = 10;
constexpr int LAND = color::FirstFree;   // MATERIALS colors for each of FOGS
constexpr int SKY = LAND + MATERIALS * FOGS, SKIES = 40;  // from the top to the horizon
constexpr int SUN = SKY + SKIES, SUNS = 14;
constexpr int STARS = 90, RADIUS = 44;

struct Star {
  uint16_t angle;
  uint8_t y, kind;
};

struct State {
  float x, y, heading, high;
  uint8_t buffer[ROWS * COLUMNS];
  int16_t top[COLUMNS];      // the highest row with land
  uint8_t band[COLUMNS];     // where the land was a step nearer
  int16_t horizon[COLUMNS];  // tilts in curves
  uint16_t glow[H];          // of the sky so far above the horizon, in sixteenths of a color
  uint16_t z[STEPS];         // distances, 256 to a cell of the map
  uint16_t scale[STEPS];     // pixels on the screen for a height of 256
  Star stars[STARS];
};
static_assert(sizeof(State) <= ARENA_BYTES, "the state must fit the arena");

// The height at a point in 16.16, blended between the four around it, times 256.
inline int height_at(uint32_t u, uint32_t v) {
  const uint32_t x = u >> 16 & (SIZE - 1), y = v >> 16 & (SIZE - 1);
  const int fx = int(u >> 8 & 255), fy = int(v >> 8 & 255);
  const uint8_t* a = MAP.height + y * SIZE;
  const uint8_t* b = MAP.height + ((y + 1) & (SIZE - 1)) * SIZE;
  const uint32_t x1 = (x + 1) & (SIZE - 1);
  const int top = a[x] * 256 + (a[x1] - a[x]) * fx, bottom = b[x] * 256 + (b[x1] - b[x]) * fx;
  return top + ((bottom - top) * fy >> 8);
}

struct Voxel final : Effect {
  State* s = nullptr;

  const char* name() const override { return "voxel"; }
  Group group() const override { return Group::Flight; }
  bool races_beam() const override { return true; }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    s->x = float(ctx.rng.below(SIZE)), s->y = float(ctx.rng.below(SIZE));
    s->heading = float(ctx.rng.below(65536));
    s->high = -1;

    float z = 2.2f;
    for (int i = 0; i < STEPS; i++) {
      s->z[i] = uint16_t(z * 256);
      s->scale[i] = uint16_t(4600 / z);
      z += 0.12f + z * 0.0325f;
    }
    const uint32_t dark = FIXED_RGB[color::Dark], light = FIXED_RGB[color::Light];
    const uint32_t forest = FIXED_RGB[color::Forest], green = FIXED_RGB[color::Green];
    const uint32_t pink = FIXED_RGB[color::Pink];
    const uint32_t orange = FIXED_RGB[color::Orange], yellow = FIXED_RGB[color::Yellow];
    constexpr uint32_t dusk = 0x2C1140;
    const uint32_t haze = mix_rgb(pink, dusk, 140);
    for (int m = 0; m < MATERIALS; m++) {
      uint32_t c;
      if (m < 6) c = mix_rgb(mix_rgb(dark, forest, 50), forest, m * 256 / 6);
      else c = mix_rgb(forest, green, (m - 5) * 256 / 10);
      if (m == WATER) c = mix_rgb(dark, FIXED_RGB[color::Teal], 150);
      if (m == LINE) c = mix_rgb(green, light, 120);
      for (int f = 0; f < FOGS; f++) pal.set(LAND + f * MATERIALS + m, mix_rgb(c, haze, f * f * 256 / (FOGS * FOGS)));
    }
    for (int i = 0; i < SKIES; i++) {
      const int k = i * 256 / (SKIES - 1);
      uint32_t c;
      if (k < 110) c = mix_rgb(dark, dusk, k * 256 / 110);
      else if (k < 190) c = mix_rgb(dusk, mix_rgb(dusk, pink, 210), (k - 110) * 256 / 80);
      else c = mix_rgb(mix_rgb(dusk, pink, 210), orange, (k - 190) * 256 / 66);
      pal.set(SKY + i, c);
    }
    for (int i = 0; i < SUNS; i++) pal.set(SUN + i, mix_rgb(mix_rgb(yellow, light, 120), i < 7 ? yellow : pink, i < 7 ? i * 36 : 70 + i * 13));
    for (int d = 0; d < H; d++) {
      const int rest = d < 170 ? 170 - d : 0;
      s->glow[d] = uint16_t((SKIES - 1) * 16 * rest / 170 * rest / 170);
    }
    for (Star& star : s->stars) star = {uint16_t(ctx.rng.next() >> 9), uint8_t(ctx.rng.below(110)), uint8_t(ctx.rng.next() >> 11)};
  }

  // Moves on, and works out the land into the buffer.
  void fly(FrameCtx& ctx) {
    const uint32_t t = ctx.t_ms;
    const float dt = float(ctx.dt_ms) / 1000;
    const float turn = float(sin16(t * 7) + sin16(t * 11 + 9000) / 2) / 32768;  // of the heading
    s->heading += turn * 3400 * dt;
    const uint32_t a = uint32_t(int(s->heading));
    const float dx = float(cos16(a)) / 32768, dy = float(sin16(a)) / 32768;
    s->x += dx * 13 * dt, s->y += dy * 13 * dt;
    if (s->x >= SIZE) s->x -= SIZE;
    if (s->x < 0) s->x += SIZE;
    if (s->y >= SIZE) s->y -= SIZE;
    if (s->y < 0) s->y += SIZE;

    // Follows the ground, looking ahead.
    const uint32_t u = uint32_t(s->x * 65536), v = uint32_t(s->y * 65536);
    int most = 0, sum = 0;
    for (int i = 0; i < 8; i++) {
      const int h = height_at(u + uint32_t(int(dx * 65536 * float(i) * 1.6f)), v + uint32_t(int(dy * 65536 * float(i) * 1.6f)));
      most = h > most ? h : most, sum += h;
    }
    const float aim = float(sum) / 16 + float(most) / 2 + 256 * (108 + float(sin16(t * 13)) / 1300);
    if (s->high < 0) s->high = aim;
    const float k = dt * 2.6f;
    s->high += (aim - s->high) * (k < 1 ? k : 1);

    const int middle = 88 + (sin16(t * 9) * 6 >> 15), tilt = int(turn * 30 * 256);
    for (int c = 0; c < COLUMNS; c++) {
      s->horizon[c] = int16_t(middle + (tilt * (c - COLUMNS / 2) / (COLUMNS / 2) >> 8));
      s->top[c] = H;
    }

    const int high = int(s->high);
    const int cx = int(dx * 65536), cy = int(dy * 65536);
    for (int i = 0; i < STEPS; i++) {
      const int z = s->z[i], scale = s->scale[i];
      // The view is 1.7 times as wide as it is far.
      const int side_x = int(int64_t(-cy) * z * 27 >> 13), side_y = int(int64_t(cx) * z * 27 >> 13);  // half of it, times 4
      const int step_x = side_x / (4 * COLUMNS / 2), step_y = side_y / (4 * COLUMNS / 2);
      uint32_t pu = u + uint32_t(int(int64_t(cx) * z >> 8)) - uint32_t(step_x * (COLUMNS / 2));
      uint32_t pv = v + uint32_t(int(int64_t(cy) * z >> 8)) - uint32_t(step_y * (COLUMNS / 2));
      const int base = LAND + i * FOGS / STEPS * MATERIALS;
      // How much a height rises from column to column says how steep it is, whatever the distance.
      const int steep = (5 << 14) / z;
      int before = height_at(pu - uint32_t(step_x), pv - uint32_t(step_y));
      for (int c = 0; c < COLUMNS; c++, pu += uint32_t(step_x), pv += uint32_t(step_y)) {
        const int h = height_at(pu, pv), rise = before - h;
        before = h;
        const int over = h - LAKE * 256;
        const uint8_t band = uint8_t(over > 0 ? 1 + over / BAND : 0);
        const bool line = band != s->band[c];
        s->band[c] = band;
        int y = s->horizon[c] + ((high - h) * scale >> 16);
        const int end = s->top[c];
        if (y >= end) continue;
        if (y < TOP) y = TOP;
        s->top[c] = int16_t(y);
        int m = WATER;
        if (band) {
          const int slope = (rise * steep >> 15) + STEEP / 2;
          m = (band < BANDS ? band - 1 : BANDS - 1) + (slope < 0 ? 0 : slope >= STEEP ? STEEP - 1 : slope);
        }
        uint8_t* p = s->buffer + (y - TOP) * COLUMNS + c;
        if (line && i) *p = uint8_t(base + LINE), y++, p += COLUMNS;
        const uint8_t color = uint8_t(base + m);
        for (; y < end; y++, p += COLUMNS) *p = color;
      }
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    fly(ctx);
    for (int y = 0; y < H; y++) {
      uint8_t* row = canvas.row(y);
      const uint8_t* land = s->buffer + (y - TOP) * COLUMNS;
      const uint8_t* threshold = BAYER4[y & 3];
      for (int c = 0; c < COLUMNS; c++, row += 2) {
        if (y >= s->top[c]) {
          row[0] = row[1] = land[c];
          continue;
        }
        const int d = s->horizon[c] - y;
        const int glow = s->glow[d < 0 ? 0 : d];
        row[0] = uint8_t(SKY + ((glow + threshold[c * 2 & 3]) >> 4));
        row[1] = uint8_t(SKY + ((glow + threshold[(c * 2 + 1) & 3]) >> 4));
      }
    }
    sky(ctx.t_ms, canvas);
  }

  bool open(int x, int y) const { return unsigned(x) < unsigned(W) && y >= 0 && y < s->top[x >> 1]; }

  // The sun and the stars, where no land is before them.
  void sky(uint32_t t, Canvas& canvas) {
    const int heading = int(s->heading);
    for (const Star& star : s->stars) {
      const int x = W / 2 + (int16_t(star.angle - heading) >> 5);
      if (unsigned(x) >= unsigned(W)) continue;
      const int y = star.y + s->horizon[x >> 1] - 88;
      if (!open(x, y)) continue;
      const bool bright = !(star.kind & 7);
      const bool dim = sin16(t * 30 + star.kind * 256u) < -20000;
      canvas.px[y * W + x] = dim ? uint8_t(color::Sage) : uint8_t(color::Light);
      if (!bright || dim) continue;
      for (int i = -1; i <= 1; i += 2) {
        if (open(x + i, y)) canvas.px[y * W + x + i] = color::Sage;
        if (open(x, y + i)) canvas.px[(y + i) * W + x] = color::Sage;
      }
    }
    // The sun stays near the middle, although the flight turns: it's more of a sun than a compass.
    const int sx = W / 2 - (sin16(uint32_t(heading) / 2 + 3000) * 90 >> 15);
    const int sy = s->horizon[(sx < 0 ? 0 : sx >= W ? W - 1 : sx) >> 1] - 16;
    for (int r = -RADIUS; r <= RADIUS; r++) {
      const int y = sy + r;
      if (y < 0 || y >= H) continue;
      // Slits, wider further down, that move down.
      const int slit = (r * 16 - int(t / 8 % 176) + 16 * 176) % 176;
      if (r > -14 && slit < (r + 14) * 2) continue;
      const int half = int(isqrt(uint32_t(RADIUS * RADIUS - r * r)));
      const uint8_t c = uint8_t(SUN + (r + RADIUS) * (SUNS - 1) / (2 * RADIUS));
      for (int x = sx - half; x <= sx + half; x++)
        if (open(x, y)) canvas.px[y * W + x] = c;
    }
  }
} voxel;

}  // namespace

Effect& fx_voxel = voxel;
