// Vector balls: 112 shaded balls make a citizen, a cube, a heart, the rocket and "40C3", and fly
// from one to the next.
// Per frame, each ball is turned and put in order of distance once, in floats. Then the screen is
// drawn in bands of 16 rows behind the beam, from the furthest ball to the nearest. Per pixel: one
// shade from a small picture of the ball, plus its color.
#include <cmath>
#include <cstring>

#include "core/effect.h"
#include "core/sine.h"
#include "effects/ease.h"

namespace {

constexpr int COUNT = 112;
constexpr int BAND = 16;
constexpr int SMALLEST = 3, LARGEST = 14;  // radius in pixels
constexpr int SHADES = 8, FOGS = 3;        // of a color, and how far away it is
constexpr int BASE = color::FirstFree;
enum Tint : uint8_t { Green, Light, Black, Pink, Teal, Orange, Yellow, Lavender, TINTS };
constexpr uint8_t COLORS[TINTS] = {color::Green, color::Light, color::Brown, color::Pink, color::Teal, color::Orange, color::Yellow, color::Lavender};
static_assert(BASE + TINTS * FOGS * SHADES <= 256, "the colors must fit the palette");

enum Shape { Citizen, Cube, Heart, Rocket, Text, SHAPES };
constexpr uint32_t STAY_MS = 4100, FLY_MS = 1300, STEP_MS = STAY_MS + FLY_MS;

constexpr float EYE = 260, SCALE = 0.98f;  // how far the viewer is from the middle, in pixels

struct Vec {
  float x, y, z;  // right, down, towards the viewer
};

struct Ball {
  int16_t x, y;
  uint8_t r, c;
  float z;
};

struct Point {
  int8_t x, y, z;
  uint8_t tint;
};

struct State {
  Point points[SHAPES][COUNT];
  Ball balls[COUNT];
  uint8_t order[COUNT];
  uint16_t sprite[LARGEST + 1];                // where each one starts
  uint8_t half[LARGEST + 1][2 * LARGEST + 1];  // half the width of each of its rows
  uint8_t pixels[4600];
};
static_assert(sizeof(State) <= ARENA_BYTES, "the state must fit the arena");

constexpr const char* HEART[] = {".XX...XX.", "XXXX.XXXX", "XXXXXXXXX", "XXXXXXXXX", ".XXXXXXX.", "..XXXXX..", "...XXX...", "....X...."};
constexpr const char* TEXT[] = {
    "X..X..XXX...XXX..XXX.",
    "X..X.X...X.X...X....X",
    "X..X.X...X.X........X",
    "XXXX.X...X.X.....XXX.",
    "...X.X...X.X........X",
    "...X.X...X.X...X....X",
    "...X..XXX...XXX..XXX.",
};

struct Balls final : Effect {
  State* s = nullptr;
  int filled = 0;  // of the shape that is being made

  const char* name() const override { return "balls"; }
  Group group() const override { return Group::Solids; }
  bool races_beam() const override { return true; }
  uint32_t duration_ms() const override { return SHAPES * STEP_MS + 900; }

  void add(Shape shape, float x, float y, float z, Tint tint) {
    if (filled < COUNT) s->points[shape][filled++] = {int8_t(iround(x)), int8_t(iround(y)), int8_t(iround(z)), tint};
  }
  // A shape with fewer points has some of them twice, one ball inside the other.
  void finish(Shape shape) {
    for (int i = filled; i < COUNT; i++) s->points[shape][i] = s->points[shape][i - filled];
    filled = 0;
  }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    make_sprites();
    filled = 0;

    // The citizen is Barbara: a ring with two big eyes.
    for (int layer = 0; layer < 2; layer++) {
      const int count = layer ? 36 : 40;
      for (int i = 0; i < count; i++) {
        const float a = 6.28319f * float(i) / float(count);
        add(Citizen, cosf(a) * (layer ? 81 : 88), sinf(a) * (layer ? 81 : 88), layer ? -12 : 4, Green);
      }
    }
    for (int k = -1; k <= 1; k += 2) {
      for (int i = 0; i < 17; i++) {  // one in the middle, six around it, and ten around those
        const float a = 6.28319f * (i < 7 ? float(i) / 6 : float(i) / 10), r = i == 0 ? 0 : i < 7 ? 11 : 22;
        add(Citizen, float(k * 36) + cosf(a) * r, sinf(a) * r - 6, 4, Light);
      }
      add(Citizen, float(k * 36), -6, 22, Black);
    }
    finish(Citizen);

    // A cube of twelve edges, with a small one inside.
    for (int axis = 0; axis < 3; axis++) {
      for (int i = 0; i < 4; i++) {
        for (int k = axis ? 1 : 0; k < (axis ? 9 : 10); k++) {
          const float along = float(k) * 116 / 9 - 58, u = i & 1 ? 58 : -58, v = i & 2 ? 58 : -58;
          const Tint tint = k == 0 || k == 9 ? Light : Teal;
          if (axis == 0) add(Cube, along, u, v, tint);
          else if (axis == 1) add(Cube, u, along, v, tint);
          else add(Cube, u, v, along, tint);
        }
      }
    }
    for (int i = 0; i < 8; i++) add(Cube, i & 1 ? 15 : -15, i & 2 ? 15 : -15, i & 4 ? 15 : -15, Yellow);
    finish(Cube);

    // A heart, thicker in its middle.
    for (int layer = -1; layer <= 1; layer++) {
      for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 9; x++) {
          auto is = [&](int px, int py) { return px >= 0 && px < 9 && py >= 0 && py < 8 && HEART[py][px] == 'X'; };
          if (is(x, y) && (!layer || (is(x - 1, y) && is(x + 1, y) && is(x, y - 1) && is(x, y + 1))))
            add(Heart, float(x - 4) * 17, (float(y) - 3.6f) * 17, float(layer) * 17, Pink);
        }
      }
    }
    finish(Heart);

    // Fairydust: rings around an axis, three fins and a flame.
    static constexpr struct {
      int8_t y, r;
      uint8_t count;
      Tint tint;
    } RINGS[] = {{-94, 0, 1, Orange}, {-81, 10, 4, Orange}, {-66, 18, 7, Light}, {-51, 23, 9, Light}, {-36, 26, 10, Light}, {-21, 27, 10, Orange},
                 {-6, 26, 10, Light}, {9, 24, 9, Light},   {24, 20, 8, Light},  {39, 14, 6, Light}};
    for (const auto& ring : RINGS)
      for (int i = 0; i < ring.count; i++) {
        const float a = 6.28319f * (float(i) + (ring.y & 1 ? 0.5f : 0)) / float(ring.count);
        add(Rocket, cosf(a) * float(ring.r), ring.y, sinf(a) * float(ring.r), ring.tint);
      }
    for (int i = 0; i < 3; i++) {
      const float a = 6.28319f * float(i) / 3, x = cosf(a), z = sinf(a);
      add(Rocket, x * 34, 14, z * 34, Orange), add(Rocket, x * 40, 28, z * 40, Orange), add(Rocket, x * 48, 42, z * 48, Orange);
      add(Rocket, x * 50, 56, z * 50, Orange), add(Rocket, x * 30, 34, z * 30, Orange);
    }
    while (filled < COUNT) {
      const float a = float(filled) * 2.4f, down = float(ctx.rng.range(0, 100)) / 100;
      add(Rocket, cosf(a) * 11 * (1 - down), 56 + down * 40, sinf(a) * 11 * (1 - down), Yellow);
    }
    finish(Rocket);

    for (int layer = 0; layer < 2; layer++)
      for (int y = 0; y < 7; y++)
        for (int x = 0; x < 21; x++)
          if (TEXT[y][x] == 'X') add(Text, (float(x) - 10) * 12.4f, float(y - 3) * 13, layer ? -7 : 7, x < 5 ? Green : x < 11 ? Teal : x < 17 ? Lavender : Pink);
    finish(Text);

    const uint32_t dark = FIXED_RGB[color::Dark];
    for (int i = 0; i < TINTS; i++) {
      const uint32_t c = i == Black ? 0x262A24 : FIXED_RGB[COLORS[i]];
      for (int f = 0; f < FOGS; f++) {
        for (int k = 0; k < SHADES; k++) {
          const uint32_t full = k < 5 ? mix_rgb(dark, c, 60 + k * 49) : mix_rgb(c, 0xFFFFFF, (k - 4) * 62);
          pal.set(BASE + (i * FOGS + f) * SHADES + k, mix_rgb(dark, full, 256 - f * 72));
        }
      }
    }
  }

  // The ball in every size, lit from the top left.
  void make_sprites() {
    int at = 0;
    for (int r = SMALLEST; r <= LARGEST; r++) {
      s->sprite[r] = uint16_t(at);
      const float size = float(r) + 0.35f;
      for (int y = -r; y <= r; y++) {
        const int half = int(sqrtf(size * size - float(y * y)));
        s->half[r][y + r] = uint8_t(half > r ? r : half);
        for (int x = -r; x <= r; x++) {
          const float nx = float(x) / size, ny = float(y) / size, left = 1 - nx * nx - ny * ny;
          const float nz = left > 0 ? sqrtf(left) : 0;
          const float lit = nx * -0.48f + ny * -0.6f + nz * 0.64f;
          float k = 1.1f + (lit < 0 ? 0 : lit) * 4.1f + (lit > 0.88f ? (lit - 0.88f) * 24 : 0);
          if (left < 0.16f) k -= 1.2f;  // a dark rim, to tell them apart
          s->pixels[at++] = uint8_t(k < 0 ? 0 : k > SHADES - 1 ? SHADES - 1 : k);
        }
      }
    }
  }

  // Where a point of a shape is by now, turned.
  static Vec place(const Point& p, Shape shape, uint32_t t, uint32_t since) {
    const float wave = float(sin16(t * 20)) / 32768, slow = float(sin16(t * 13 + 9000)) / 32768;
    const float in = float(since) / 1000;
    Vec v{float(p.x), float(p.y), float(p.z)};
    float yaw = 0, pitch = 0, roll = 0, size = 1;
    switch (shape) {
      case Citizen: {
        yaw = wave * 0.6f, pitch = slow * 0.25f, v.y += 4 * slow;
        if (p.tint == Black) {  // it looks around
          const uint32_t look = since / 850 % 5;
          static constexpr int8_t TO[5][2] = {{8, 6}, {-9, 0}, {9, -4}, {0, 9}, {-7, -7}};
          const float k = ease_out(progress(since % 850, 0, 160));
          const int8_t* const from = TO[(look + 4) % 5];
          v.x += mix(from[0], TO[look][0], k), v.y += mix(from[1], TO[look][1], k);
        }
        break;
      }
      case Cube: yaw = in * 1.35f, pitch = 0.55f + in * 0.5f; break;
      case Heart: {
        yaw = wave * 0.95f, pitch = slow * 0.15f;
        const uint32_t beat = since % 900;
        size = 1 + 0.13f * (beat < 120 ? float(beat) / 120 : beat < 500 ? 1 - float(beat - 120) / 380 : 0);
        break;
      }
      case Rocket:
        if (p.y > 50 && p.tint == Yellow) {  // the flame
          const uint32_t k = t * 40 + uint32_t(p.x * 9000 + p.z * 7000);
          v.y += float(k & 0xFFFF) / 65536 * 30 - 10;
        }
        yaw = in * 2.1f, roll = 0.42f + wave * 0.2f, pitch = -0.35f + slow * 0.25f;
        break;
      case Text: default:
        yaw = wave * 0.42f, pitch = slow * 0.32f;
        v.z += 13 * float(sin16(t * 45 + uint32_t(p.x * 330))) / 32768;
        break;
    }
    const float sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch), sr = sinf(roll), cr = cosf(roll);
    const Vec a{v.x * cy + v.z * sy, v.y, v.z * cy - v.x * sy};
    const Vec b{a.x, a.y * cp - a.z * sp, a.z * cp + a.y * sp};
    return {(b.x * cr - b.y * sr) * size, (b.x * sr + b.y * cr) * size, b.z * size};
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms, step = t / STEP_MS;
    const bool over = step >= SHAPES;
    const Shape now = Shape(over ? SHAPES - 1 : step), next = Shape(now + 1 < SHAPES ? now + 1 : now);
    const uint32_t in = over ? t - (SHAPES - 1) * STEP_MS : t % STEP_MS;

    for (int i = 0; i < COUNT; i++) {
      const Point& p = s->points[now][i];
      Vec v = place(p, now, t, in + FLY_MS);
      uint8_t tint = p.tint;
      // One after the other they leave, and swing around the middle on their way.
      const uint32_t late = uint32_t(i * 37 % COUNT) * 6;
      if (now != next && in > STAY_MS) {
        const float k = ease_both(progress(in, STAY_MS + late, FLY_MS - 672));
        if (k > 0) {
          const Point& q = s->points[next][i];
          const Vec w = place(q, next, t, in - STAY_MS);
          const float arc = 4 * k * (1 - k), a = float(i) * 2.4f;
          v = {mix(v.x, w.x, k) + arc * 55 * cosf(a), mix(v.y, w.y, k) + arc * 40 * sinf(a), mix(v.z, w.z, k) + arc * 30};
          if (k > 0.5f) tint = q.tint;
        }
      }
      if (t < 1500) {  // they rain in
        const float k = 1 - ease_out(progress(t, late, 800));
        v.y -= k * 260;
      }
      const float near = EYE / (EYE - v.z) * SCALE;
      Ball& b = s->balls[i];
      const int r = int(near * 8.2f + 0.5f);
      b.r = uint8_t(r < SMALLEST ? SMALLEST : r > LARGEST ? LARGEST : r);
      b.x = int16_t(W / 2 + iround(v.x * near)), b.y = int16_t(H / 2 + iround(v.y * near));
      b.z = v.z;
      const int fog = v.z > -12 || tint == Yellow ? 0 : v.z > -48 ? 1 : 2;
      b.c = uint8_t(BASE + (tint * FOGS + fog) * SHADES);
      // The furthest comes first.
      int k = i;
      for (; k > 0 && s->balls[s->order[k - 1]].z > b.z; k--) s->order[k] = s->order[k - 1];
      s->order[k] = uint8_t(i);
    }

    for (int top = 0; top < H; top += BAND) {
      canvas.row(top + BAND - 1);
      memset(canvas.px + top * W, color::Dark, size_t(W * BAND));
      for (const uint8_t i : s->order) {
        const Ball& b = s->balls[i];
        const int r = b.r;
        if (b.y + r < top || b.y - r >= top + BAND || b.x + r < 0 || b.x - r >= W) continue;
        const int y0 = b.y - r > top ? b.y - r : top, y1 = b.y + r < top + BAND - 1 ? b.y + r : top + BAND - 1;
        const uint8_t* picture = s->pixels + s->sprite[r] + (y0 - b.y + r) * (2 * r + 1);
        for (int y = y0; y <= y1; y++, picture += 2 * r + 1) {
          const int half = s->half[r][y - b.y + r];
          const int x0 = b.x - half < 0 ? 0 : b.x - half, x1 = b.x + half >= W ? W - 1 : b.x + half;
          const uint8_t* from = picture + (x0 - b.x + r);
          uint8_t* to = canvas.px + y * W + x0;
          for (int n = x1 - x0; n >= 0; n--) *to++ = uint8_t(b.c + *from++);
        }
      }
    }
  }
} balls;

}  // namespace

Effect& fx_balls = balls;
