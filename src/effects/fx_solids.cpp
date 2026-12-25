// The 40C3 logo as a solid cube that tumbles through a starfield, and is cut into an icosahedron,
// a dodecahedron and an octahedron on the way.
// The solids are what 20 planes leave over, so they morph by moving the planes. Per frame, every
// face is cut by all planes, in floats. Per pixel: a row is a memset for each face, and on the
// cube's faces one bit of the logo, looked up with two additions.
#include <cmath>
#include <cstring>

#include "assets/logos.h"
#include "core/effect.h"
#include "core/sine.h"

namespace {

constexpr int BASE = color::FirstFree;
constexpr int SHADES = 12;  // of the solid's color
constexpr int HOLE = BASE + SHADES;  // between the logo's strokes, for the same shades
constexpr int STARS = HOLE + SHADES;  // far to near, 4 shades

constexpr float SCALE = 69;  // pixels for half an edge of the cube
constexpr int PLANES = 20;
constexpr int MAX_CORNERS = 12;
constexpr int MAX_FACES = 14;
constexpr int MAX_EDGES = 64;
constexpr int STAR_COUNT = 180;
constexpr int DECAL = 128;  // the logo's faces, as squares of this size

struct Vec {
  float x, y, z;
};
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator*(Vec a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

struct Face {
  int16_t top, bottom;  // its rows, the last one not included
  int8_t decal;         // which face of the logo, or -1
  uint8_t shade;
  int32_t u, v, ux, uy, vx, vy;  // 16.16 in the decal: at the top left of the screen, and per pixel
};

struct Edge {
  float x, slope, half;  // at row 0, per row, and half its width along the row
  float left, right;
  int16_t top, bottom;
};

struct Star {
  int16_t x, y;
  uint16_t z;
};

struct Dot {
  int16_t x;
  uint8_t w, c;
  uint16_t next;  // in the same row, 0 for none
};

constexpr int MAX_DOTS = 600;

struct State {
  uint8_t decals[3][DECAL * DECAL / 8];
  int16_t left[MAX_FACES][H], right[MAX_FACES][H];
  Face faces[MAX_FACES];
  Edge edges[MAX_EDGES];
  Star stars[STAR_COUNT];
  Dot dots[MAX_DOTS + 1];
  uint16_t first_dot[H];
  int face_count, edge_count, dot_count;
};

// What the planes are for each solid. Twelve have the normals (0, 1, lean) and its turns, at
// distance `roof`: a lean of 0 makes the cube, two planes to a face. Eight cut the corners.
struct Shape {
  float lean, roof, corner;
  uint8_t tint;
};
constexpr Shape SHAPES[] = {
    {0, 1, 1.7321f, color::Green},
    {0.38197f, 1.34f, 1.34f, color::Pink},
    {0.61803f, 1.34f, 1.6863f, color::Teal},
    {0, 1.76f, 1.02f, color::Green},
};
constexpr uint32_t STAY_MS = 5200, MORPH_MS = 1100;
constexpr uint32_t STEP_MS = STAY_MS + MORPH_MS;

float smooth(float k) { return k <= 0 ? 0 : k >= 1 ? 1 : k * k * (3 - 2 * k); }
float mix(float a, float b, float k) { return a + (b - a) * k; }

struct Solids final : Effect {
  State* s = nullptr;

  const char* name() const override { return "solids"; }
  Group group() const override { return Group::Solids; }
  bool races_beam() const override { return true; }
  uint32_t duration_ms() const override { return 4 * STEP_MS + 1800; }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    make_decals();
    for (Star& star : s->stars) {
      star.x = int16_t(ctx.rng.range(-1000, 1000));
      star.y = int16_t(ctx.rng.range(-750, 750));
      star.z = uint16_t(ctx.rng.next());
    }
    const uint32_t dark = FIXED_RGB[color::Dark];
    pal.set(STARS, FIXED_RGB[color::Forest]);
    pal.set(STARS + 1, mix_rgb(dark, FIXED_RGB[color::Green], 190));
    pal.set(STARS + 2, FIXED_RGB[color::Green]);
    pal.set(STARS + 3, FIXED_RGB[color::Light]);
  }

  // The logo shows its three faces from a corner. This takes that back, to three squares.
  void make_decals() {
    const assets::Piece* const pieces[] = {&assets::LOGO_200_LEFT, &assets::LOGO_200_RIGHT, &assets::LOGO_200_TOP};
    // Where the top left of the square is in the piece, and how far it is along both sides.
    static constexpr float AT[3][6] = {
        {0, 0, 70, 40, 0, 83}, {0, 40, 71, -40, 0, 83}, {0, 61.8f, 76, -43.7f, 76, 43.7f}};
    constexpr float MARGIN = 0.09f;
    for (int d = 0; d < 3; d++) {
      const assets::Bitmap& b = pieces[d]->bitmap;
      const float* at = AT[d];
      for (int y = 0; y < DECAL; y++) {
        for (int x = 0; x < DECAL; x++) {
          const float p = (float(x) + 0.5f) * (1 + 2 * MARGIN) / DECAL - MARGIN;
          const float q = (float(y) + 0.5f) * (1 + 2 * MARGIN) / DECAL - MARGIN;
          if (p < 0 || p >= 1 || q < 0 || q >= 1) continue;
          const int px = int(at[0] + p * at[2] + q * at[4]), py = int(at[1] + p * at[3] + q * at[5]);
          if (px < 0 || px >= b.w || py < 0 || py >= b.h) continue;
          if (b.bits[py * ((b.w + 7) / 8) + px / 8] & 0x80 >> px % 8) s->decals[d][y * DECAL / 8 + x / 8] |= uint8_t(0x80 >> x % 8);
        }
      }
    }
  }

  // ------------------------------------------------------------------------------- The solid

  void add_edge(Vec a, Vec b, float width) {
    if (s->edge_count >= MAX_EDGES) return;
    if (a.y > b.y) {
      const Vec c = a;
      a = b, b = c;
    }
    const float dx = b.x - a.x, dy = b.y - a.y, length = sqrtf(dx * dx + dy * dy);
    if (length < 0.7f) return;
    Edge& e = s->edges[s->edge_count++];
    const float steep = dy < 0.01f ? 0.01f : dy;
    e.slope = dx / steep;
    e.x = a.x - a.y * e.slope;
    e.half = width / 2 * length / steep;
    e.left = fminf(a.x, b.x) - width / 2, e.right = fmaxf(a.x, b.x) + width / 2;
    e.top = int16_t(ceilf(a.y - width / 2)), e.bottom = int16_t(ceilf(b.y + width / 2));
  }

  void build(const Shape& shape, const Vec turn[3], float scale, float decal, float jx, float jy) {
    s->face_count = s->edge_count = 0;
    // The planes: normals on the screen's axes, x right, y down, z towards the viewer.
    Vec normal[PLANES];
    float distance[PLANES];
    const float unit = 1 / sqrtf(1 + shape.lean * shape.lean);
    for (int i = 0; i < 12; i++) {
      const float one = i & 1 ? -unit : unit, lean = (i & 2 ? -unit : unit) * shape.lean;
      const int axis = i / 4;
      normal[i] = turn[axis] * one + turn[(axis + 1) % 3] * lean;
      distance[i] = shape.roof;
    }
    for (int i = 0; i < 8; i++) {
      constexpr float K = 0.57735f;
      normal[12 + i] = turn[0] * (i & 1 ? -K : K) + turn[1] * (i & 2 ? -K : K) + turn[2] * (i & 4 ? -K : K);
      distance[12 + i] = shape.corner;
    }
    const float cx = W / 2 + jx, cy = H / 2 + jy;

    for (int i = 0; i < PLANES && s->face_count < MAX_FACES; i++) {
      const Vec n = normal[i];
      if (n.z <= 0.001f || (i < 12 && (i & 2) && shape.lean < 0.001f)) continue;  // away, or twice the same
      // A big square on the plane, cut by all others.
      const Vec a = cross(n, fabsf(n.x) < 0.7f ? Vec{1, 0, 0} : Vec{0, 1, 0});
      const Vec side = a * (4 / sqrtf(dot(a, a))), up = cross(n, side), mid = n * distance[i];
      Vec poly[2][MAX_CORNERS + 2] = {{mid + side + up, mid + side * -1 + up, mid + side * -1 + up * -1, mid + side + up * -1}};
      int count = 4, now = 0;
      for (int k = 0; k < PLANES && count; k++) {
        const float same = dot(n, normal[k]);
        if (k == i || same > 0.9999f || same < -0.9999f) continue;
        Vec* out = poly[!now];
        int kept = 0;
        for (int j = 0; j < count && kept < MAX_CORNERS; j++) {
          const Vec p = poly[now][j], q = poly[now][j + 1 == count ? 0 : j + 1];
          const float dp = distance[k] - dot(normal[k], p), dq = distance[k] - dot(normal[k], q);
          if (dp >= 0) out[kept++] = p;
          if ((dp >= 0) != (dq >= 0)) out[kept++] = p + (q + p * -1) * (dp / (dp - dq));
        }
        count = kept;
        now = !now;
      }
      if (count < 3) continue;

      Face& f = s->faces[s->face_count];
      int16_t* left = s->left[s->face_count];
      int16_t* right = s->right[s->face_count];
      float top = H, bottom = 0;
      for (int j = 0; j < count; j++) {
        Vec& p = poly[now][j];
        p.x = cx + p.x * scale, p.y = cy + p.y * scale;
        top = fminf(top, p.y), bottom = fmaxf(bottom, p.y);
      }
      f.top = int16_t(top < 0 ? 0 : ceilf(top)), f.bottom = int16_t(bottom > H ? H : ceilf(bottom));
      if (f.bottom - f.top < 1) continue;
      for (int y = f.top; y < f.bottom; y++) left[y] = W, right[y] = 0;
      for (int j = 0; j < count; j++) {
        const Vec p = poly[now][j], q = poly[now][j + 1 == count ? 0 : j + 1];
        add_edge(p, q, 3.2f);
        const Vec hi = p.y < q.y ? p : q, lo = p.y < q.y ? q : p;
        int y = int(ceilf(hi.y));
        const int end = int(ceilf(lo.y));
        if (y < f.top) y = f.top;
        if (y >= end) continue;
        const float slope = (lo.x - hi.x) / (lo.y - hi.y);
        float x = hi.x + (float(y) - hi.y) * slope;
        for (; y < end && y < f.bottom; y++, x += slope) {
          const int16_t at = int16_t(x < 0 ? 0 : x > W ? W : ceilf(x));
          if (at < left[y]) left[y] = at;
          if (at > right[y]) right[y] = at;
        }
      }

      // Light from the top left, behind the viewer.
      const float lit = dot(n, Vec{-0.17f, -0.62f, 0.766f});
      const int shade = int(3.5f + (lit < 0 ? 0 : lit) * (SHADES - 4));
      f.shade = uint8_t(shade < SHADES ? shade : SHADES - 1);
      f.decal = -1;
      if (i < 12 && decal > 0) {
        // The two sides of the square on the screen, seen from outside: `across` and `down`.
        // Axis 1 is up, so its faces have the eye, axis 2 has "40" and axis 0 "C3".
        const int axis = i / 4;
        const Vec across = axis == 1 ? turn[2] * -1 : cross(n, turn[1]);
        const Vec down = axis == 1 ? turn[0] : turn[1] * -1;
        f.decal = int8_t(axis == 2 ? 0 : axis == 0 ? 1 : 2);
        // Solve p = mid + across * a + down * b for a and b from -1 to 1.
        const float det = across.x * down.y - across.y * down.x;
        if (fabsf(det) < 0.02f) {
          f.decal = -1;
        } else {
          const float k = DECAL / 2 * 0.999f * 65536 / det / scale;
          const float ox = cx + mid.x * scale, oy = cy + mid.y * scale;
          const float ux = down.y * k, uy = -down.x * k, vx = -across.y * k, vy = across.x * k;
          f.ux = int32_t(ux), f.uy = int32_t(uy), f.vx = int32_t(vx), f.vy = int32_t(vy);
          f.u = int32_t(DECAL * 32768.f - ux * ox - uy * oy);
          f.v = int32_t(DECAL * 32768.f - vx * ox - vy * oy);
        }
      }
      s->face_count++;
    }
  }

  // -------------------------------------------------------------------------------- The stars

  void add_dot(int x, int y, int w, uint8_t c) {
    if (y < 0 || y >= H || s->dot_count >= MAX_DOTS) return;
    if (x < 0) w += x, x = 0;
    if (x + w > W) w = W - x;
    if (w <= 0) return;
    s->dots[++s->dot_count] = Dot{int16_t(x), uint8_t(w), c, s->first_dot[y]};
    s->first_dot[y] = uint16_t(s->dot_count);
  }

  void place_stars(uint32_t way) {
    s->dot_count = 0;
    memset(s->first_dot, 0, sizeof s->first_dot);
    for (const Star& star : s->stars) {
      const int z = int((star.z - way) & 0xFFFF) / 64 + 24;  // 24 to 1047
      const int x = W / 2 + star.x * 100 / z, y = H / 2 + star.y * 100 / z;
      if (x < -4 || x > W + 4 || y < -4 || y > H + 4) continue;
      if (z > 820) {
        add_dot(x, y, 1, STARS);
      } else if (z > 560) {
        add_dot(x, y, 2, STARS + 1), add_dot(x, y + 1, 2, STARS + 1);
      } else if (z > 330) {
        for (int i = -1; i <= 1; i++) add_dot(x - (i == 0), y + i, i == 0 ? 3 : 1, STARS + 2);
      } else {
        // The style guide's star with four points.
        static constexpr int8_t HALF[] = {4, 1, 1, 0, 0};
        for (int i = -4; i <= 4; i++) {
          const int half = HALF[i < 0 ? -i : i];
          add_dot(x - half, y + i, 2 * half + 1, STARS + 3);
        }
      }
    }
  }

  // -------------------------------------------------------------------------------- The frame

  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    const uint32_t t = ctx.t_ms, step = t / STEP_MS, in = t % STEP_MS;
    const Shape &from = SHAPES[step % 4], &to = SHAPES[(step + 1) % 4];
    const float k = in < STAY_MS ? 0 : smooth(float(in - STAY_MS) / MORPH_MS);
    const Shape shape{mix(from.lean, to.lean, k), mix(from.roof, to.roof, k), mix(from.corner, to.corner, k), 0};

    // The logo's strokes stand out on the cube alone: on the way to and from it, the gaps between
    // them take the color of the strokes.
    float decal = 0;
    if (step % 4 == 0) decal = 1 - smooth((float(in) - float(STAY_MS) + 500) / 500);
    if (step % 4 == 3) decal = smooth((float(in) - float(STEP_MS) + 100) / 100);
    if (step && step % 4 == 0) decal = fminf(decal, smooth(float(in) / 500));
    // By way of a pale color, as halfway between green and pink there is mud.
    const int pale = int((1 - fabsf(2 * k - 1)) * 170);
    const uint32_t tint = mix_rgb(mix_rgb(FIXED_RGB[from.tint], FIXED_RGB[to.tint], int(k * 256)), FIXED_RGB[color::Light], pale);
    const uint32_t deep = mix_rgb(FIXED_RGB[color::Dark], tint, 76), high = mix_rgb(tint, FIXED_RGB[color::Light], 110);
    for (int i = 0; i < SHADES; i++) {
      const uint32_t c = i < 8 ? mix_rgb(deep, tint, i * 32) : mix_rgb(tint, high, (i - 7) * 64);
      pal.set(BASE + i, c);
      pal.set(HOLE + i, mix_rgb(c, FIXED_RGB[color::Dark], int(decal * 256)));
    }

    // It starts as the logo, holds that for a moment, and gets back to it when a round is over.
    const float round = float(t % (4 * STEP_MS)) / float(4 * STEP_MS);
    const float way = smooth((round - 0.045f) / 0.93f);
    const float sway = float(sin16(t * 20)) / 32768;
    const float yaw = 0.7854f + way * 6.28319f * 3 + sway * 0.07f;
    const float pitch = 0.6155f + way * 6.28319f * 2;
    const float roll = sinf(way * 6.28319f) * 0.9f;
    const float sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch), sr = sinf(roll), cr = cosf(roll);
    // Where the solid's axes point on the screen: 0 to the lower right, 1 up and 2 to the lower left.
    const Vec body[3] = {{cy, 0, sy}, {0, -1, 0}, {-sy, 0, cy}};
    Vec turn[3];
    for (int i = 0; i < 3; i++) {
      const Vec p = {body[i].x, body[i].y * cp + body[i].z * sp, body[i].z * cp - body[i].y * sp};
      turn[i] = {p.x * cr - p.y * sr, p.x * sr + p.y * cr, p.z};
    }
    const float breath = 1 + 0.03f * float(sin16(t * 26)) / 32768 - 0.12f * sinf(k * 3.14159f);
    build(shape, turn, SCALE * breath, decal, float(sin16(t * 13)) / 32768 * 10, float(sin16(t * 17)) / 32768 * 4);
    place_stars(t * 9);

    for (int y = 0; y < H; y++) {
      uint8_t* row = canvas.row(y);
      memset(row, color::Dark, W);
      for (int d = s->first_dot[y]; d; d = s->dots[d].next) memset(row + s->dots[d].x, s->dots[d].c, s->dots[d].w);

      for (int i = 0; i < s->face_count; i++) {
        const Face& f = s->faces[i];
        if (y < f.top || y >= f.bottom) continue;
        const int x0 = s->left[i][y], x1 = s->right[i][y];
        if (x1 <= x0) continue;
        const uint8_t ink = uint8_t(BASE + f.shade);
        if (f.decal < 0) {
          memset(row + x0, ink, size_t(x1 - x0));
          continue;
        }
        const uint8_t* bits = s->decals[f.decal];
        uint32_t u = uint32_t(f.u) + uint32_t(f.ux) * uint32_t(x0) + uint32_t(f.uy) * uint32_t(y);
        uint32_t v = uint32_t(f.v) + uint32_t(f.vx) * uint32_t(x0) + uint32_t(f.vy) * uint32_t(y);
        const uint32_t du = uint32_t(f.ux), dv = uint32_t(f.vx);
        for (int x = x0; x < x1; x++, u += du, v += dv) {
          const uint32_t px = u >> 16 & (DECAL - 1), py = v >> 16 & (DECAL - 1);
          row[x] = bits[py * (DECAL / 8) + (px >> 3)] & 0x80 >> (px & 7) ? ink : uint8_t(ink + SHADES);
        }
      }

      for (int i = 0; i < s->edge_count; i++) {
        const Edge& e = s->edges[i];
        if (y < e.top || y >= e.bottom) continue;
        const float x = e.x + e.slope * float(y);
        const float x0 = fmaxf(fmaxf(x - e.half, e.left), 0), x1 = fminf(fminf(x + e.half, e.right), W);
        const int a = int(x0 + 0.5f), b = int(x1 + 0.5f);
        if (b > a) memset(row + a, color::Light, size_t(b - a));
      }
    }
  }
} solids;

}  // namespace

Effect& fx_solids = solids;
