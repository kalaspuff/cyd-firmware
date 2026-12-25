// Fairydust, the CCC's rocket. It begins as the style guide's emblem, black on an orange oval. The
// flames start to flicker, it shakes, breaks out of the oval and flies past planets and the
// Chaosknoten, with a loop, until the oval closes around it again.
//
// The whole flight is worked out in start(): where the rocket is, where it points and how far it has
// come, every 50 ms. So everything it passes can be placed on its way, and each frame depends on
// the time alone.
#include <cmath>
#include <cstring>

#include "assets/citizens.h"
#include "assets/icons.h"
#include "assets/outlines.h"
#include "assets/tiles.h"
#include "core/effect.h"
#include "effects/ease.h"

namespace {

enum Ink : uint8_t { Hull = 16, Rim, Window, Far, Middle, Near };

constexpr uint32_t LENGTH = 24000, FLICKERS = 700, SHAKES = 1300, BREAKS = 2500, RETURNS = 20600, WHOLE = 21700;
constexpr uint32_t LOOP = 11300, LOOP_MS = 2300;
constexpr float PI = 3.14159265f, UPRIGHT = 0.433f;  // how far Fairydust leans to the right in the art

// The emblem: the oval's half axes, how it leans, and where the middle of the rocket is in it, all
// for a rocket 200 px high. In it the rocket leans 17 degrees more than in its own picture.
constexpr float OVAL_A = 115.9f, OVAL_B = 75.2f, OVAL_COS = 0.6691f, OVAL_SIN = -0.7431f, EMBLEM_LEAN = 0.302f;
constexpr float EMBLEM_SCALE = 1.1f, FLIGHT_SCALE = 0.92f;
constexpr float HULL_X = 67.5f, HULL_Y = 82.8f, IN_OVAL_X = 8.9f, IN_OVAL_Y = -12.7f;
constexpr float NOZZLE_X = 47, NOZZLE_Y = 133;  // where the flames come from
constexpr float WINDOW_X = 72.5f, WINDOW_Y = 42.5f;

constexpr int CELL = 12;  // of the pieces that the oval breaks into

struct Pose {
  float x, y;    // the middle of the hull on the screen
  float lean;    // clockwise, in radians, from how the picture has it
  float squash;  // how wide it is as it banks
  float scale;
  float way_x, way_y;  // how far it has come, in pixels
  float speed;         // pixels per second
};
constexpr uint32_t POSE_MS = 50;
constexpr int POSES = LENGTH / POSE_MS + 4;

struct Star {
  int16_t x, y;
};
constexpr int STARS = 78;
constexpr int FLAME_Y = 125, FLAME_W = 62, FLAME_H = 75;
constexpr int CROSSINGS = 8;

struct State {
  Pose poses[POSES];
  Star stars[STARS];
  uint8_t bulge[257];  // the arcsine, so that planets look round
  uint8_t flame[FLAME_H * FLAME_W];  // that part of the rocket's picture: 1 where the flames are
  int16_t crossing[H][CROSSINGS];    // where the hull's outline crosses each row
  uint8_t crossings[H];
};

// The picture's points on the screen: x = a * u + b * v + x0, y = c * u + d * v + y0.
struct Affine {
  float a, b, c, d, x0, y0;
  float x(float u, float v) const { return a * u + b * v + x0; }
  float y(float u, float v) const { return c * u + d * v + y0; }
};

enum Kind : uint8_t { Ball, Ringed, Barbara, Knot };
struct Thing {
  uint16_t at;    // when it is closest to the rocket
  int16_t aside;  // how far to the side it is then
  uint8_t kind, r, color, ink;
  const assets::Tile* tile;
  uint8_t near;  // 100 moves with the way, less is farther away
};
constexpr Thing THINGS[] = {
    {4500, 92, Ball, 46, color::Teal, color::Dark, &assets::TILE_CROSSES, 62},
    {6300, -96, Ringed, 44, color::Pink, color::Light, &assets::TILE_STARS, 62},
    {8300, 98, Barbara, 48, color::Dark, color::Light, nullptr, 56},
    {10100, -104, Ball, 60, color::Lavender, color::Dark, &assets::TILE_SQUARES, 66},
    {15100, 40, Knot, 0, color::Green, 0, nullptr, 50},
    {17300, -92, Ball, 50, color::Coral, color::Light, &assets::TILE_HEART, 62},
    {19200, 96, Ringed, 46, color::Green, color::Dark, &assets::TILE_DIAMONDS, 66},
};

uint32_t hash(uint32_t v) {
  v = (v ^ v >> 15) * 0x2C1B3C6Du;
  v = (v ^ v >> 12) * 0x297A2D39u;
  return v ^ v >> 15;
}
// From -1 to 1, a different one for each `which` of the same v.
float noise(uint32_t v, uint32_t which) { return float(hash(v * 8 + which) & 0xFFFF) / 32768 - 1; }

struct Rocket final : Effect {
  State* s = nullptr;

  const char* name() const override { return "rocket"; }
  Group group() const override { return Group::Flight; }
  uint32_t duration_ms() const override { return LENGTH - 500; }

  void start(FrameCtx& ctx, Canvas&, Palette&) override {
    s = ctx.arena.make<State>();
    for (int i = 0; i <= 256; i++) s->bulge[i] = uint8_t(iround(asinf(float(i) / 256) * 2 / PI * 64));
    for (Star& star : s->stars) star = {int16_t(ctx.rng.below(W + 32)), int16_t(ctx.rng.below(H + 32))};
    for (int y = 0; y < FLAME_H; y++)
      for (int x = 0; x < FLAME_W; x++) s->flame[y * FLAME_W + x] = nibble(x, FLAME_Y + y) == color::Orange;
    float way_x = 0, way_y = 0;
    for (int i = 0; i < POSES; i++) {
      Pose& p = s->poses[i];
      p = course(uint32_t(i) * POSE_MS);
      const float heading = p.lean + UPRIGHT;
      p.way_x = way_x, p.way_y = way_y;
      way_x += sinf(heading) * p.speed * POSE_MS / 1000, way_y -= cosf(heading) * p.speed * POSE_MS / 1000;
    }
  }

  static int nibble(int x, int y) {
    const assets::Image& image = assets::ROCKET_200;
    const uint8_t two = image.px[y * ((image.w + 1) / 2) + (x >> 1)];
    return x & 1 ? two & 15 : two >> 4;
  }

  // ------------------------------------------------------------------------------- The course

  static Pose course(uint32_t t) {
    const float flying = ease_both(progress(t, BREAKS, 1100)) * (1 - ease_both(progress(t, RETURNS - 300, WHOLE - RETURNS + 300)));
    const float f = float(t - (t < BREAKS ? t : BREAKS)) / 1000;
    Pose p = {};
    const float turn = progress(t, LOOP, LOOP_MS), loop = ease_both(turn);
    const float sway = 0.62f * sinf(f * 1.05f) + 0.2f * sinf(f * 2.3f);
    p.lean = EMBLEM_LEAN + flying * (sway - 0.35f) - 2 * PI * loop;
    // It leans into its turns, which makes it narrower.
    p.squash = 1 - 0.28f * flying * fabsf(cosf(f * 1.05f)) * (1 - sinf(turn * PI));
    p.scale = mix(EMBLEM_SCALE, FLIGHT_SCALE + 0.06f * sinf(f * 0.9f), flying);
    // In the loop it flies a circle, whose middle is to its left.
    const float around = p.lean + UPRIGHT, wide = 44 * sinf(turn * PI);
    p.x = mix(W / 2.f + IN_OVAL_X * EMBLEM_SCALE, W / 2.f + 34 * sinf(f * 0.8f), flying) + cosf(around) * wide;
    p.y = mix(H / 2.f + IN_OVAL_Y * EMBLEM_SCALE, H / 2.f - 14 + 14 * sinf(f * 1.7f), flying) + sinf(around) * wide;
    // The start throws it up and out, before it settles.
    const float leap = progress(t, BREAKS, 1300), up = sinf(leap * PI) * (1 - leap);
    p.x += sinf(around) * 90 * up, p.y -= cosf(around) * 90 * up;
    p.speed = flying * (300 + 420 * sinf(leap * PI) + 160 * sinf(turn * PI));
    return p;
  }

  Pose pose(uint32_t t) const {
    const uint32_t i = t / POSE_MS < POSES - 2 ? t / POSE_MS : POSES - 2;
    const Pose &a = s->poses[i], &b = s->poses[i + 1];
    const float k = clamp01(float(t - i * POSE_MS) / POSE_MS);
    return {mix(a.x, b.x, k),         mix(a.y, b.y, k),         mix(a.lean, b.lean, k),   mix(a.squash, b.squash, k),
            mix(a.scale, b.scale, k), mix(a.way_x, b.way_x, k), mix(a.way_y, b.way_y, k), mix(a.speed, b.speed, k)};
  }

  // The picture turned, squashed across the rocket's axis, and with (u0, v0) stretched along it.
  static Affine map(const Pose& p, float stretch, float u0, float v0) {
    const float ax = sinf(UPRIGHT), ay = -cosf(UPRIGHT);  // the axis in the picture
    const float bx = -ay, by = ax;                        // and across it
    const float h = p.lean + UPRIGHT, sx = sinf(h) * p.scale, sy = -cosf(h) * p.scale;
    const float cx = -sy * p.squash, cy = sx * p.squash;
    Affine m = {sx * ax + cx * bx, sx * ay + cx * by, sy * ax + cy * bx, sy * ay + cy * by, 0, 0};
    m.x0 = p.x - m.a * HULL_X - m.b * HULL_Y, m.y0 = p.y - m.c * HULL_X - m.d * HULL_Y;
    if (stretch != 1) {
      const float px = m.x(u0, v0), py = m.y(u0, v0);
      m.a = sx * stretch * ax + cx * bx, m.b = sx * stretch * ay + cx * by;
      m.c = sy * stretch * ax + cy * bx, m.d = sy * stretch * ay + cy * by;
      m.x0 = px - m.a * u0 - m.b * v0, m.y0 = py - m.c * u0 - m.d * v0;
    }
    return m;
  }

  // -------------------------------------------------------------------------------- Drawing

  // Calls put(row, x, u, v) for the pixels that show the part of the rocket's picture from (u0, v0)
  // to (u1, v1), with u and v in 1/65536 from there.
  template <typename Put>
  static void sample(Canvas& canvas, const Affine& m, int u0, int v0, int u1, int v1, Put put) {
    const float det = m.a * m.d - m.b * m.c;
    if (fabsf(det) < 0.01f) return;
    const float ua = m.d / det, ub = -m.b / det, va = -m.c / det, vb = m.a / det;
    float left = W, right = 0, top = H, bottom = 0;
    for (int i = 0; i < 4; i++) {
      const float u = float(i & 1 ? u1 : u0), v = float(i & 2 ? v1 : v0), x = m.x(u, v), y = m.y(u, v);
      left = fminf(left, x), right = fmaxf(right, x), top = fminf(top, y), bottom = fmaxf(bottom, y);
    }
    const int y0 = int(fmaxf(top, 0)), y1 = int(fminf(bottom + 1, H));
    const int32_t du = int32_t(ua * 65536), dv = int32_t(va * 65536);
    const float w = float(u1 - u0), h = float(v1 - v0);
    for (int y = y0; y < y1; y++) {
      const float dy = float(y) + 0.5f - m.y0, base_u = ub * dy - float(u0), base_v = vb * dy - float(v0);
      // The part of the row in which u and v are in the picture, with some room for rounding.
      float x0 = left, x1 = right;
      clip(ua, base_u, 0.02f, w - 0.02f, m.x0, x0, x1);
      clip(va, base_v, 0.02f, h - 0.02f, m.x0, x0, x1);
      const int a = int(ceilf(fmaxf(x0 - 0.5f, 0))), b = int(floorf(fminf(x1 - 0.5f, W - 1)));
      const float dx = float(a) + 0.5f - m.x0;
      int32_t u = int32_t((ua * dx + base_u) * 65536), v = int32_t((va * dx + base_v) * 65536);
      uint8_t* row = canvas.px + y * W;
      for (int x = a; x <= b; x++, u += du, v += dv) put(row, x, u, v);
    }
  }

  static void clip(float slope, float base, float lo, float hi, float x0, float& left, float& right) {
    if (fabsf(slope) < 0.0005f) {
      if (base < lo || base >= hi) right = left;
      return;
    }
    const float p = x0 + (lo - base) / slope, q = x0 + (hi - base) / slope;
    left = fmaxf(left, fminf(p, q)), right = fminf(right, fmaxf(p, q));
  }

  // The flames, in layers, each shorter and lighter than the one below it.
  void draw_flames(Canvas& canvas, const Pose& p, uint32_t t, float power, float flicker) const {
    const uint32_t beat = t / 70;
    for (int i = power > 0.3f ? 0 : 2; i < 3; i++) {
      static constexpr uint8_t COLORS[] = {color::Orange, color::Yellow, color::Light};
      const float stretch = 1 + power * (0.9f - 0.4f * float(i)) + flicker * (0.3f * noise(beat, uint32_t(i)) + 0.05f);
      Pose q = p;
      q.lean += flicker * 0.07f * noise(beat, 3 + uint32_t(i));
      Affine m = map(q, stretch, NOZZLE_X, NOZZLE_Y);
      const Affine fixed = map(p, 1, 0, 0);
      m.x0 += fixed.x(NOZZLE_X, NOZZLE_Y) - m.x(NOZZLE_X, NOZZLE_Y), m.y0 += fixed.y(NOZZLE_X, NOZZLE_Y) - m.y(NOZZLE_X, NOZZLE_Y);
      const uint8_t c = COLORS[i];
      const uint8_t* flame = s->flame;
      sample(canvas, m, 0, FLAME_Y, FLAME_W, FLAME_Y + FLAME_H, [=](uint8_t* row, int x, int32_t u, int32_t v) {
        if (flame[(v >> 16) * FLAME_W + (u >> 16)]) row[x] = c;
      });
    }
  }

  // Black on a dark sky, so it takes a light rim along, and around that some of the oval's orange.
  void draw_rocket(Canvas& canvas, const Pose& p, bool rim) const {
    const Affine m = map(p, 1, 0, 0);
    if (!rim) {
      // On the oval, which shows through its window.
      sample(canvas, m, 0, 0, 113, 200, [](uint8_t* row, int x, int32_t u, int32_t v) {
        if (nibble(u >> 16, v >> 16) == color::Light) row[x] = Hull;
      });
      return;
    }
    draw_rim(canvas, m, 1, color::Orange, 11);
    fill_hull(canvas, m);
    const float r = 14.5f * p.scale;
    canvas.disc(iround(m.x(WINDOW_X, WINDOW_Y)), iround(m.y(WINDOW_X, WINDOW_Y)), iround(r * (0.4f + 0.6f * p.squash)), Window);
    draw_rim(canvas, m, assets::OUTLINE_ROCKET_HULL.stroke_count, Rim, 3);
  }

  // The hull without its window and lines: a polygon, far quicker than the picture.
  void fill_hull(Canvas& canvas, const Affine& m) const {
    const assets::Outline& o = assets::OUTLINE_ROCKET_HULL;
    const assets::Stroke& st = o.strokes[0];
    memset(s->crossings, 0, sizeof s->crossings);
    float x0 = 0, y0 = 0;
    for (int k = 0; k <= st.count; k++) {
      const assets::Point& q = o.points[st.first + k % st.count];
      const float u = float(q.x) / 16 + float(o.w) / 2, v = float(q.y) / 16 + float(o.h) / 2;
      const float x1 = m.x(u, v), y1 = m.y(u, v);
      if (k && y0 != y1) {
        const float slope = (x1 - x0) / (y1 - y0), top = fminf(y0, y1), bottom = fmaxf(y0, y1);
        const int from = int(ceilf(fmaxf(top - 0.5f, 0))), to = int(ceilf(fminf(bottom - 0.5f, H)));
        float x = x0 + (float(from) + 0.5f - y0) * slope;
        for (int y = from; y < to; y++, x += slope) {
          // Kept in order, as there are at most a few.
          int n = s->crossings[y];
          if (n == CROSSINGS) continue;
          s->crossings[y]++;
          const int16_t at = int16_t(iround(x));
          for (; n && s->crossing[y][n - 1] > at; n--) s->crossing[y][n] = s->crossing[y][n - 1];
          s->crossing[y][n] = at;
        }
      }
      x0 = x1, y0 = y1;
    }
    for (int y = 0; y < H; y++)
      for (int i = 0; i + 1 < s->crossings[y]; i += 2) canvas.hline(s->crossing[y][i], y, s->crossing[y][i + 1] - s->crossing[y][i], Hull);
  }

  static void draw_rim(Canvas& canvas, const Affine& m, int strokes, uint8_t c, int pen) {
    const assets::Outline& o = assets::OUTLINE_ROCKET_HULL;
    for (int i = 0; i < strokes; i++) {
      const assets::Stroke& st = o.strokes[i];
      int x0 = 0, y0 = 0;
      for (int k = 0; k <= st.count; k++) {
        const assets::Point& q = o.points[st.first + (k == st.count ? 0 : k)];
        const float u = float(q.x) / 16 + float(o.w) / 2, v = float(q.y) / 16 + float(o.h) / 2;
        const int x1 = iround(m.x(u, v)), y1 = iround(m.y(u, v));
        if (k && (k < st.count || st.closed)) {
          if (pen < 6) {
            assets::draw_line(canvas, x0, y0, x1, y1, c, pen);
          } else {
            // A wide pen need not stop at every pixel.
            const int far = x1 - x0 > y1 - y0 ? (x1 - x0 > y0 - y1 ? x1 - x0 : y0 - y1) : (y1 - y0 > x0 - x1 ? y1 - y0 : x0 - x1);
            const int stops = far / 3 + 1;
            for (int j = 0; j < stops; j++) canvas.rect(x0 + (x1 - x0) * j / stops - pen / 2, y0 + (y1 - y0) * j / stops - pen / 2, pen, pen, c);
          }
        }
        x0 = x1, y0 = y1;
      }
    }
  }

  // The oval, whole or in pieces: `broken` is how long ago it broke, in seconds.
  static void draw_oval(Canvas& canvas, float broken, float dx, float dy) {
    constexpr float A = OVAL_A * EMBLEM_SCALE, B = OVAL_B * EMBLEM_SCALE;
    int16_t left[H], right[H];
    // Each row crosses the ellipse where a quadratic says.
    constexpr float KA = OVAL_COS * OVAL_COS / (A * A) + OVAL_SIN * OVAL_SIN / (B * B);
    constexpr float KB = OVAL_COS * OVAL_SIN * (1 / (A * A) - 1 / (B * B));
    constexpr float KC = OVAL_SIN * OVAL_SIN / (A * A) + OVAL_COS * OVAL_COS / (B * B);
    for (int y = 0; y < H; y++) {
      const float v = float(y) + 0.5f - H / 2.f, root = KB * KB * v * v - KA * (KC * v * v - 1);
      if (root <= 0) {
        left[y] = right[y] = 0;
        continue;
      }
      const float half = sqrtf(root) / KA, mid = W / 2.f - KB * v / KA;
      left[y] = int16_t(iround(mid - half)), right[y] = int16_t(iround(mid + half));
      if (broken <= 0) canvas.rect(left[y] + iround(dx), y + iround(dy), right[y] - left[y], 1, color::Orange);
    }
    if (broken <= 0) return;
    for (int cy = 0; cy < H; cy += CELL) {
      for (int cx = 0; cx < W; cx += CELL) {
        const int my = cy + CELL / 2, mx = cx + CELL / 2;
        if (cx + CELL <= left[my] || cx >= right[my]) continue;
        const uint32_t id = uint32_t(cy * W + cx);
        const float rx = float(mx - W / 2), ry = float(my - H / 2);
        // It breaks from the nose to the tail.
        const float along = (rx * OVAL_COS + ry * OVAL_SIN) / A;
        const float age = broken - 0.16f * (1 - along) - 0.05f * noise(id, 0);
        if (age <= 0) {
          for (int y = cy; y < cy + CELL; y++) {
            const int a = left[y] > cx ? left[y] : cx, b = right[y] < cx + CELL ? right[y] : cx + CELL;
            if (b > a) canvas.rect(a, y, b - a, 1, color::Orange);
          }
          continue;
        }
        const float push = 150 + 110 * noise(id, 1);
        const float vx = rx / 60 * push + 60 * noise(id, 2), vy = ry / 60 * push + 60 * noise(id, 3);
        const int size = iround(CELL * (1 - age * 0.9f));
        if (size < 2) continue;
        const uint8_t c = age > 0.12f && id / CELL % 5 == 0 ? uint8_t(color::Yellow) : uint8_t(color::Orange);
        canvas.rect(mx + iround(vx * age) - size / 2, my + iround(vy * age + 160 * age * age) - size / 2, size, size, c);
      }
    }
  }

  void draw_stars(Canvas& canvas, const Pose& p) const {
    // Three layers, the near ones faster. At speed they become streaks.
    const float h = p.lean + UPRIGHT, tail = p.speed > 380 ? (p.speed - 380) / 16 : 0;
    for (int i = 0; i < STARS; i++) {
      const int layer = i % 6 == 0 ? 2 : i & 1;
      static constexpr float NEAR[] = {0.16f, 0.34f, 0.8f};
      constexpr int SPAN_X = W + 32, SPAN_Y = H + 32;
      const int x = (int(s->stars[i].x - p.way_x * NEAR[layer]) % SPAN_X + SPAN_X) % SPAN_X - 16;
      const int y = (int(s->stars[i].y - p.way_y * NEAR[layer]) % SPAN_Y + SPAN_Y) % SPAN_Y - 16;
      const uint8_t c = layer == 0 ? uint8_t(Far) : layer == 1 ? uint8_t(Middle) : uint8_t(Near);
      if (tail > 1) {
        const float l = tail * NEAR[layer];
        assets::draw_line(canvas, x, y, x - iround(sinf(h) * l), y + iround(cosf(h) * l), c, 1 + layer);
      } else if (layer < 2) {
        canvas.rect(x, y, 2, 2, c);
      } else {
        // The style guide's star with four points.
        const int r = 3 + i / 6 % 4;
        canvas.rect(x - 1, y - r, 2, 2 * r, c), canvas.rect(x - r, y - 1, 2 * r, 2, c), canvas.rect(x - 2, y - 2, 4, 4, c);
      }
    }
  }

  // A ball with one of the style guide's patterns around it, which turns.
  void draw_ball(Canvas& canvas, const Thing& thing, int cx, int cy, uint32_t t) const {
    const int r = thing.r, size = thing.tile->size(), turn = int(t / 45);
    const int stretch = 128 / (size * 2);  // a quarter turn is 64 steps
    for (int dy = -r; dy < r; dy++) {
      const int y = cy + dy;
      if (y < 0 || y >= H) continue;
      const int half = int(sqrtf(float(r * r - dy * dy)));
      if (!half) continue;
      const int step = 65536 / half, ady = dy < 0 ? -dy : dy;
      const int lat = s->bulge[ady * 256 / r];
      const int v = (dy < 0 ? -lat : lat) / stretch + size / 2;
      const int x0 = cx - half < 0 ? 0 : cx - half, x1 = cx + half > W ? W : cx + half;
      uint8_t* row = canvas.px + y * W;
      // The side away from the light is hatched, as nothing in the guide is shaded.
      const int dark = half * 6 / 10 - dy / 2;
      for (int x = x0; x < x1; x++) {
        const int dx = x - cx, lon = s->bulge[(dx < 0 ? -dx : dx) * step >> 8];
        const int u = ((dx < 0 ? -lon : lon) + turn) / stretch;
        const bool night = dx > dark && (x + y) % 4 < 2;
        row[x] = night ? uint8_t(color::Dark) : thing.tile->at(u, v) >= 8 ? thing.ink : thing.color;
      }
    }
  }

  static void draw_ring(Canvas& canvas, const Thing& thing, int cx, int cy, bool front) {
    // Half an ellipse, as a chain of short lines.
    const float a = float(thing.r) * 1.65f, b = float(thing.r) * 0.42f;
    int x0 = 0, y0 = 0;
    for (int i = 0; i <= 14; i++) {
      const float w = PI * float(i) / 14 + (front ? 0 : PI), ex = cosf(w) * a, ey = sinf(w) * b;
      const int x1 = cx + iround(ex * 0.94f + ey * 0.34f), y1 = cy + iround(ey * 0.94f - ex * 0.34f);
      if (i) assets::draw_line(canvas, x0, y0, x1, y1, color::Yellow, 5);
      x0 = x1, y0 = y1;
    }
  }

  void draw_things(Canvas& canvas, const Pose& p, uint32_t t) const {
    for (const Thing& thing : THINGS) {
      if (t + 3500 < thing.at || t > thing.at + 3500u) continue;
      const Pose then = pose(thing.at);
      const float near = float(thing.near) / 100, h = then.lean + UPRIGHT;
      const int x = iround(then.x + (then.way_x - p.way_x) * near + cosf(h) * float(thing.aside));
      const int y = iround(then.y + (then.way_y - p.way_y) * near + sinf(h) * float(thing.aside));
      const int reach = thing.kind == Knot ? 100 : thing.r * 5 / 3 + 4;
      if (x < -reach || x > W + reach || y < -reach || y > H + reach) continue;
      switch (thing.kind) {
        case Ball: draw_ball(canvas, thing, x, y, t); break;
        case Ringed:
          draw_ring(canvas, thing, x, y, false);
          draw_ball(canvas, thing, x, y, t);
          draw_ring(canvas, thing, x, y, true);
          break;
        case Barbara: {
          // The planet that watches.
          const float dx = p.x - float(x), dy = p.y - float(y), d = fmaxf(sqrtf(dx * dx + dy * dy), 1);
          canvas.disc(x, y, 47, color::Dark);
          assets::draw(canvas, assets::BARBARA_96, x - 48, y - 48, iround(dx / d * 100), iround(dy / d * 100), t % 1700 < 150 ? 100 : 0);
          break;
        }
        case Knot: assets::draw(canvas, assets::CHAOSKNOTEN_200, x - 94, y - 100, thing.color); break;
      }
    }
  }

  // Blocks that the engine leaves behind. Each is where the rocket was when it came out, and the
  // rocket's way since then has taken it along.
  void draw_exhaust(Canvas& canvas, const Pose& p, uint32_t t) const {
    constexpr uint32_t EVERY = 7, LIFE = 900;
    const uint32_t last = t / EVERY, count = LIFE / EVERY;
    for (uint32_t i = last > count ? last - count : 0; i <= last; i++) {
      const uint32_t born = i * EVERY;
      if (born < BREAKS - 500 || born > WHOLE - 250) continue;
      const float age = float(t - born) / LIFE;
      if (age < 0 || age >= 1) continue;
      const Pose then = pose(born);
      const Affine m = map(then, 1, 0, 0);
      const float h = then.lean + UPRIGHT + 0.36f * noise(i, 0), speed = 190 + 60 * noise(i, 1);
      const float out = (0.12f + age) * speed * LIFE / 1000;
      const float x = m.x(NOZZLE_X, NOZZLE_Y) - sinf(h) * out - (p.way_x - then.way_x) * 0.35f;
      const float y = m.y(NOZZLE_X, NOZZLE_Y) + cosf(h) * out - (p.way_y - then.way_y) * 0.35f;
      const float heat = age + 0.16f * noise(i, 2);
      const uint8_t c = heat < 0.17f ? color::Light : heat < 0.42f ? color::Yellow : heat < 0.72f ? color::Orange : heat < 0.86f ? color::Coral : color::Brown;
      const int size = 4 * iround((1 - age) * 3.4f + 1.1f + 0.8f * noise(i, 3));
      // On a grid, so that it looks like big pixels.
      if (size > 0) canvas.rect((iround(x) - size / 2) & ~3, (iround(y) - size / 2) & ~3, size, size, c);
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    const uint32_t t = ctx.t_ms % LENGTH;
    // The light rim and the lit window come with the flight: in the emblem both are the oval's orange.
    const float free = ease_both(progress(t, BREAKS + 80, 350)) * (1 - ease_both(progress(t, WHOLE - 250, 250)));
    pal.set(Hull, FIXED_RGB[color::Dark]);
    pal.set(Rim, mix_rgb(FIXED_RGB[color::Orange], FIXED_RGB[color::Light], iround(free * 256)));
    pal.set(Window, mix_rgb(FIXED_RGB[color::Orange], FIXED_RGB[color::Yellow], iround(free * 256)));
    const float starry = progress(t, SHAKES, 700) * (1 - progress(t, WHOLE, 700));
    const uint8_t stars[] = {color::Forest, color::Sage, color::Light};
    for (int i = 0; i < 3; i++) pal.set(Far + i, mix_rgb(FIXED_RGB[color::Dark], FIXED_RGB[stars[i]], iround(starry * 256)));

    Pose p = pose(t);
    const bool out = t >= BREAKS && t < WHOLE;
    const float shake = ease_in(progress(t, SHAKES, BREAKS - SHAKES)) * (1 - progress(t, BREAKS, 500));
    const uint32_t beat = t / 40;
    const float dx = 6 * shake * noise(beat, 5), dy = 6 * shake * noise(beat, 6);
    p.x += dx, p.y += dy;

    canvas.fill(color::Dark);
    if (starry > 0) draw_stars(canvas, p);
    if (out) draw_things(canvas, p, t);
    if (t < BREAKS + 1300) draw_oval(canvas, t < BREAKS ? 0 : float(t - BREAKS) / 1000, dx * 0.4f, dy * 0.4f);
    else if (t >= RETURNS) draw_oval(canvas, t >= WHOLE ? 0 : float(WHOLE - t) / 1000, 0, 0);

    draw_exhaust(canvas, p, t);
    const float power = ease_both(progress(t, SHAKES, BREAKS - SHAKES)) * (1 - ease_both(progress(t, WHOLE - 500, 500)));
    draw_flames(canvas, p, t, power * 0.9f, progress(t, FLICKERS, 700) * (1 - 0.6f * progress(t, WHOLE, 600)));
    draw_rocket(canvas, p, out);
  }
} rocket;

}  // namespace

Effect& fx_rocket = rocket;
