// A flight through a city at night, that turns out to be a circuit board as one rises above it: the
// blocks are chips, the streets are traces, and the traffic is what runs through them. The last chip
// is the congress building, with the logo on its roof.
// The ground is one picture of 2x2 blocks, looked up with two additions per pixel, as every row of
// the screen has the same distance all along. Buildings are flat polygons, painted from far to near.
// All of it is drawn in bands of 16 rows behind the beam. Night turns into circuit board, and traffic
// moves, in the palette alone.
#include <cmath>

#include "assets/logos.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/dither.h"
#include "effects/ease.h"

namespace {

// Everything is in units of the ground picture's pixels, y up, z ahead.
struct Vec {
  float x, y, z;
};
constexpr Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec operator*(Vec a, float k) { return {a.x * k, a.y * k, a.z * k}; }
constexpr float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

constexpr int BLOCK = 64, GROUND = 2 * BLOCK;
constexpr float FOCUS = 190, NEAR = 6;
constexpr int BAND = 16;
constexpr int AHEAD = 7, ASIDE = 5;  // blocks that are drawn
constexpr int LAST = 26;             // the row of blocks where the congress is
constexpr float HALL_Z = (LAST + 0.5f) * BLOCK, HALL_X = 0, HALL_W = 78, HALL_D = 66, HALL_H = 30;

constexpr uint32_t RISE_MS = 9500, OVER_MS = 16500, END_MS = 24500;

constexpr int FOGS = 8, FLOW = 8;  // how far away; and phases of the traffic
enum Paint : uint8_t { Board, Pad, Trace, Wall = Trace + FLOW, Side, Roof, Lamp, Label, Slab, Glass, PAINTS };
constexpr int BASE = color::FirstFree, SKY = BASE + FOGS * PAINTS, SKIES = 12, STAR = SKY + SKIES;

constexpr int POLYGONS = 460, CORNERS = 5;
struct Edge {
  int16_t top, bottom;  // rows
  int32_t x, slope;     // 16.16, at the middle of the top row
};
struct Polygon {
  int16_t top, bottom;
  uint8_t color, edges;  // SIGN as color for the one with the logo
  uint16_t first;
};
constexpr uint8_t SIGN = 255;
constexpr int EDGES = 1300;

struct Star {
  int16_t x, y;
};

struct State {
  uint8_t ground[GROUND * GROUND];
  Polygon polygons[POLYGONS];
  Edge edges[EDGES];
  Star stars[40];
  int polygon_count, edge_count;
  float fog_near;
};
static_assert(sizeof(State) <= ARENA_BYTES, "the state must fit the arena");

uint32_t hash(int x, int z) {
  uint32_t h = uint32_t(x) * 374761393u + uint32_t(z) * 668265263u;
  h = (h ^ h >> 13) * 1274126177u;
  return h ^ h >> 16;
}

struct City final : Effect {
  State* s = nullptr;

  const char* name() const override { return "city"; }
  Group group() const override { return Group::Flight; }
  bool races_beam() const override { return true; }
  uint32_t duration_ms() const override { return END_MS; }

  struct Camera {
    Vec at, right, down, ahead;
  } cam{};

  // ------------------------------------------------------------------------------ The ground

  void spot(int x, int y, uint8_t c) { s->ground[(y & (GROUND - 1)) * GROUND + (x & (GROUND - 1))] = c; }
  void box(int x, int y, int w, int h, uint8_t c) {
    for (int j = 0; j < h; j++)
      for (int i = 0; i < w; i++) spot(x + i, y + j, c);
  }

  void draw_ground() {
    auto phase = [](int along) { return uint8_t(Trace + (along >> 2 & (FLOW - 1))); };
    for (int at = 0; at < GROUND; at += BLOCK) {
      // Two lanes each way in every street.
      static constexpr int LANES[] = {-9, -4, 3, 8};
      for (int lane = 0; lane < 4; lane++)
        for (int i = 0; i < GROUND; i++) {
          const uint8_t c = phase(lane < 2 ? i : -i + 1);
          spot(at + LANES[lane], i, c), spot(at + LANES[lane] + 1, i, c);
        }
      for (int lane = 1; lane < 3; lane++)
        for (int i = 0; i < GROUND; i++) {
          if ((i + 13) % BLOCK < 26) continue;  // the crossing belongs to the others
          const uint8_t c = phase(lane < 2 ? i : -i + 1);
          spot(i, at + LANES[lane], c), spot(i, at + LANES[lane] + 1, c);
        }
    }
    for (int by = 0; by < 2; by++)
      for (int bx = 0; bx < 2; bx++) {
        const int x = bx * BLOCK + BLOCK / 2, y = by * BLOCK + BLOCK / 2;
        // Pins around the chip, some with a trace to the street.
        for (int i = -2; i <= 2; i++) {
          for (int side = -1; side <= 1; side += 2) {
            const int px = side < 0 ? x - 22 : x + 17;
            box(px, y + i * 6 - 1, 5, 3, Pad);
            if ((i + bx + by) & 1) for (int k = 0; k < 3; k++) box(side < 0 ? x - 23 - k : x + 22 + k, y + i * 6, 1, 1, phase(k));
            if (bx == by) box(x + i * 6 - 1, side < 0 ? y - 22 : y + 17, 3, 5, Pad);
          }
        }
        // Drilled holes at the corners.
        for (int k = 0; k < 4; k++) box(x + (k & 1 ? 19 : -22), y + (k & 2 ? 19 : -22), 4, 4, Pad), box(x + (k & 1 ? 20 : -21), y + (k & 2 ? 20 : -21), 2, 2, Board);
      }
  }

  // -------------------------------------------------------------------------------- Colors

  // `board` is 0 at night and 256 on the circuit board.
  static void colors(Palette& pal, int board, uint32_t t) {
    const uint32_t dark = FIXED_RGB[color::Dark], light = FIXED_RGB[color::Light], green = FIXED_RGB[color::Green];
    const uint32_t yellow = FIXED_RGB[color::Yellow], orange = FIXED_RGB[color::Orange], lavender = FIXED_RGB[color::Lavender];
    const uint32_t haze = mix_rgb(mix_rgb(dark, FIXED_RGB[color::Purple], 60), mix_rgb(dark, green, 70), board);
    uint32_t c[PAINTS];
    c[Board] = mix_rgb(mix_rgb(dark, lavender, 16), mix_rgb(dark, green, 92), board);
    c[Pad] = mix_rgb(mix_rgb(dark, lavender, 90), light, board);
    for (int i = 0; i < FLOW; i++) {
      // One bright spot in every eight, with a tail.
      const int at = (i - int(t / 45)) & (FLOW - 1), glow = at == 7 ? 256 : at == 6 ? 130 : at == 5 ? 50 : 0;
      c[Trace + i] = mix_rgb(mix_rgb(mix_rgb(dark, orange, 90), yellow, glow), mix_rgb(green, light, glow), board);
    }
    c[Wall] = mix_rgb(mix_rgb(dark, lavender, 84), mix_rgb(dark, lavender, 50), board);
    c[Side] = mix_rgb(mix_rgb(dark, lavender, 48), mix_rgb(dark, lavender, 30), board);
    c[Roof] = mix_rgb(mix_rgb(dark, lavender, 116), mix_rgb(dark, lavender, 66), board);
    c[Lamp] = mix_rgb(yellow, c[Wall], board);
    c[Label] = mix_rgb(c[Roof], light, board * 200 / 256);
    c[Slab] = light;
    c[Glass] = mix_rgb(dark, FIXED_RGB[color::Teal], 110);
    for (int f = 0; f < FOGS; f++)
      for (int i = 0; i < PAINTS; i++) pal.set(BASE + f * PAINTS + i, mix_rgb(c[i], haze, f * 256 / FOGS));
    for (int i = 0; i < SKIES; i++) pal.set(SKY + i, mix_rgb(haze, dark, 256 - (SKIES - 1 - i) * (SKIES - 1 - i) * 256 / (SKIES * SKIES)));
    pal.set(STAR, mix_rgb(light, dark, board));
  }

  // ------------------------------------------------------------------------------ Polygons

  // Adds what one sees of a polygon with up to four corners.
  void add(const Vec* corners, int count, uint8_t paint, int fog) {
    if (s->polygon_count >= POLYGONS || s->edge_count + CORNERS > EDGES) return;
    Vec seen[4];
    bool cut = false;
    for (int i = 0; i < count; i++) {
      const Vec v = corners[i] - cam.at;
      seen[i] = {dot(v, cam.right), dot(v, cam.down), dot(v, cam.ahead)};
      cut |= seen[i].z < NEAR;
    }
    float x[CORNERS], y[CORNERS];
    int kept = 0;
    auto put = [&](Vec v) {
      const float k = FOCUS / v.z;
      if (kept < CORNERS) x[kept] = W / 2 + v.x * k, y[kept++] = H / 2 + v.y * k;
    };
    for (int i = 0; i < count; i++) {
      const Vec a = seen[i], b = seen[i + 1 == count ? 0 : i + 1];
      if (a.z >= NEAR) put(a);
      if (cut && (a.z >= NEAR) != (b.z >= NEAR)) put(a + (b - a) * ((NEAR - a.z) / (b.z - a.z)));
    }
    if (kept < 3) return;
    float left = x[0], right = x[0], top = y[0], bottom = y[0];
    for (int i = 1; i < kept; i++) left = fminf(left, x[i]), right = fmaxf(right, x[i]), top = fminf(top, y[i]), bottom = fmaxf(bottom, y[i]);
    if (right < 0 || left > W || bottom < 0.5f || top > H - 0.5f || bottom - top < 0.4f) return;

    Polygon& p = s->polygons[s->polygon_count];
    p = {H, 0, paint == SIGN ? SIGN : uint8_t(BASE + fog * PAINTS + paint), 0, uint16_t(s->edge_count)};
    for (int i = 0; i < kept; i++) {
      const int j = i + 1 == kept ? 0 : i + 1, hi = y[i] < y[j] ? i : j, lo = i + j - hi;
      const int from = y[hi] < 0.5f ? 0 : int(y[hi] + 0.5f), to = y[lo] > H - 0.5f ? H : int(y[lo] + 0.5f);
      if (from >= to) continue;
      const float slope = (x[lo] - x[hi]) / (y[lo] - y[hi]);
      float at = x[hi] + (float(from) + 0.5f - y[hi]) * slope;
      // What is far outside only has to stay there.
      at = at < -8000 ? -8000 : at > 8000 ? 8000 : at;
      const float limit = slope < -120 ? -120 : slope > 120 ? 120 : slope;
      s->edges[s->edge_count++] = {int16_t(from), int16_t(to), int32_t(at * 65536), int32_t(limit * 65536)};
      p.edges++;
      if (from < p.top) p.top = int16_t(from);
      if (to > p.bottom) p.bottom = int16_t(to);
    }
    if (p.edges) s->polygon_count++;
  }

  int fog(float x, float z) const {
    const float dx = x - cam.at.x, dz = z - cam.at.z;
    const int f = int((sqrtf(dx * dx + dz * dz) - s->fog_near) / 42);
    return f < 0 ? 0 : f >= FOGS ? FOGS - 1 : f;
  }

  struct Box {
    float x0, x1, z0, z1, y0, y1;
  };
  // The faces of a box that one sees. With lamps, some of its floors are lit.
  void add_box(const Box& b, uint8_t wall, uint8_t side, uint8_t roof, uint32_t lamps) {
    const int f = fog((b.x0 + b.x1) / 2, b.z0);
    auto face = [&](Vec a, Vec c, uint8_t paint) {
      const Vec up = {0, b.y1 - b.y0, 0};
      const Vec quad[] = {a, c, c + up, a + up};
      add(quad, 4, paint, f);
      if (!lamps) return;
      uint32_t bits = lamps * (paint == wall ? 1 : 77);
      // Two rooms on a floor. From afar only every other floor counts.
      for (float y = b.y0 + 7; y + 7 < b.y1; y += f < 3 ? 11 : 22) {
        for (int room = 0; room < (f < 4 ? 2 : 1); room++) {
          bits = bits * 1664525 + 1013904223;
          if ((bits >> 20 & 7) < 3) continue;
          const float from = 0.08f + float(room) * 0.45f + float(bits >> 28) / 160, to = from + 0.14f + float(bits >> 24 & 15) / 80;
          const Vec way = c - a, high = {0, 5, 0}, p = a + way * from + Vec{0, y - b.y0, 0}, q = a + way * to + Vec{0, y - b.y0, 0};
          const Vec lamp[] = {p, q, q + high, p + high};
          add(lamp, 4, Lamp, f);
        }
      }
    };
    if (cam.at.z > b.z1) face({b.x0, b.y0, b.z1}, {b.x1, b.y0, b.z1}, wall);
    if (cam.at.x < b.x0) face({b.x0, b.y0, b.z0}, {b.x0, b.y0, b.z1}, side);
    if (cam.at.x > b.x1) face({b.x1, b.y0, b.z0}, {b.x1, b.y0, b.z1}, side);
    if (cam.at.z < b.z0) face({b.x0, b.y0, b.z0}, {b.x1, b.y0, b.z0}, wall);
    if (cam.at.y > b.y1) flat(b.x0, b.x1, b.z0, b.z1, b.y1, roof, f);
  }
  void flat(float x0, float x1, float z0, float z1, float y, uint8_t paint, int f) {
    const Vec quad[] = {{x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1}};
    add(quad, 4, paint, f);
  }

  void add_block(int bx, int bz, bool night) {
    const float x = (float(bx) + 0.5f) * BLOCK, z = (float(bz) + 0.5f) * BLOCK;
    const uint32_t h = hash(bx, bz);
    float high = 24 + float(h & 63);
    if ((h >> 6 & 7) == 0) high += 46;
    const bool square = ((bx ^ bz) & 1) == 0;
    const float half_x = 17, half_z = square ? 17 : 21;
    add_box({x - half_x, x + half_x, z - half_z, z + half_z, 0, high}, Wall, Side, Roof, night ? h | 1 : 0);
    const int f = fog(x, z);
    if (cam.at.y > high && f < 4) {
      // The dot at its first pin, and what is printed on it.
      flat(x - half_x + 4, x - half_x + 8, z + half_z - 8, z + half_z - 4, high, Label, f);
      flat(x - 9, x + 11, z + 1, z + 5, high, Label, f), flat(x - 9, x + 5, z - 7, z - 3, high, Label, f);
    }
  }

  void add_hall() {
    const float x = HALL_X, z = HALL_Z;
    const int f = fog(x, z - HALL_D);
    flat(x - HALL_W - 30, x + HALL_W + 30, z - HALL_D - 26, z + HALL_D + 26, 0, Board, f);
    // Its pins.
    for (int i = -4; i <= 4; i++) {
      const float along = float(i) * 15;
      flat(x + along - 4, x + along + 4, z + HALL_D, z + HALL_D + 18, 0, Slab, f);
      flat(x - HALL_W - 20, x - HALL_W, z + along * 0.9f - 4, z + along * 0.9f + 4, 0, Slab, f);
      flat(x + HALL_W, x + HALL_W + 20, z + along * 0.9f - 4, z + along * 0.9f + 4, 0, Slab, f);
      flat(x + along - 4, x + along + 4, z - HALL_D - 18, z - HALL_D, 0, Slab, f);
    }
    // Three floors of glass between white slabs, each a bit smaller than the one below.
    for (int i = 0; i < 3; i++) {
      const float in = float(i) * 5, y = float(i) * 10;
      add_box({x - HALL_W + in + 3, x + HALL_W - in - 3, z - HALL_D + in + 3, z + HALL_D - in - 3, y, y + 7}, Glass, Glass, Glass, 0);
      add_box({x - HALL_W + in, x + HALL_W - in, z - HALL_D + in, z + HALL_D - in, y + 7, y + 10}, Slab, Slab, i < 2 ? Slab : Roof, 0);
    }
    // The hotel beside it.
    add_box({x + HALL_W + 34, x + HALL_W + 48, z - 10, z + 44, 0, 104}, Wall, Side, Roof, 0);
    if (cam.at.y > HALL_H) flat(x - HALL_W + 14, x + HALL_W - 14, z - HALL_D + 13, z + HALL_D - 13, HALL_H, SIGN, 0);
  }

  // --------------------------------------------------------------------------------- The frame

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    draw_ground();
    for (Star& star : s->stars) star = {int16_t(ctx.rng.below(W)), int16_t(ctx.rng.below(90))};
    colors(pal, 0, 0);
  }

  void place(uint32_t t) {
    const float time = float(t) / 1000;
    const float rise = ease_both(progress(t, RISE_MS, OVER_MS - RISE_MS)), over = ease_both(progress(t, OVER_MS - 2500, 4200));
    // Fast along the street, slower above the city, and to a stop over the hall, where it goes down.
    const float left = 1 - progress(t, 0, 19500), way = (HALL_Z - 40) * (1 - powf(left, 1.8f));
    const float land = ease_both(progress(t, OVER_MS + 1500, END_MS - OVER_MS - 2500));
    const float sway = 1 - ease_both(progress(t, RISE_MS, 5000));
    cam.at = {sinf(time * 0.8f) * 7 * sway, 20 + 9 * sinf(time * 0.6f) * sway + 150 * rise + 50 * over - 72 * land, way + 18 * land};
    const float yaw = sinf(time * 0.8f + 1.2f) * 0.13f * sway, pitch = 0.05f + 0.55f * rise + 0.68f * over + 0.12f * land;
    const float sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch);
    cam.ahead = {sy * cp, -sp, cy * cp}, cam.right = {cy, 0, -sy}, cam.down = {-sy * sp, -cp, -cy * sp};
    s->fog_near = 110 + 260 * rise;
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    const uint32_t t = ctx.t_ms;
    place(t);
    const int board = int(256 * ease_both(progress(t, RISE_MS + 1200, 3800)));
    colors(pal, board, t);

    s->polygon_count = s->edge_count = 0;
    const int bx = int(floorf(cam.at.x / BLOCK)), bz = int(floorf(cam.at.z / BLOCK));
    for (int z = bz + AHEAD; z >= bz - 2; z--) {
      if (z == LAST + 1) add_hall();
      for (int i = 2 * ASIDE + 1; i >= 0; i--) {
        // From the outside to the middle.
        const int x = bx + (i & 1 ? (i + 1) / 2 : -i / 2);
        if (z >= LAST - 1 && z <= LAST + 1 && x >= -2 && x <= 1) continue;
        // Outside of what one can see ahead.
        const float dx = (float(x) + 0.5f) * BLOCK - cam.at.x, dz = float(z + 1) * BLOCK - cam.at.z;
        if (cam.at.y < 90 && (dz < 0 || fabsf(dx) > dz * 1.1f + 60)) continue;
        add_block(x, z, board < 250);
      }
    }

    const float horizon = H / 2 - FOCUS * -cam.ahead.y / -cam.down.y;
    int tops[BAND], ends[BAND];
    for (int y0 = 0; y0 < H; y0 += BAND) {
      canvas.row(y0 + BAND - 1);
      for (int y = y0; y < y0 + BAND; y++) ground(canvas.px + y * W, y, horizon);
      for (int i = 0; i < s->polygon_count; i++) {
        const Polygon& p = s->polygons[i];
        const int from = p.top > y0 ? p.top : y0, to = p.bottom < y0 + BAND ? p.bottom : y0 + BAND;
        if (from >= to) continue;
        for (int y = from; y < to; y++) tops[y - y0] = W << 16, ends[y - y0] = 0;
        for (int j = p.first; j < p.first + p.edges; j++) {
          const Edge& e = s->edges[j];
          const int a = e.top > from ? e.top : from, b = e.bottom < to ? e.bottom : to;
          int32_t x = e.x + e.slope * (a - e.top);
          for (int y = a; y < b; y++, x += e.slope) {
            if (x < tops[y - y0]) tops[y - y0] = x;
            if (x > ends[y - y0]) ends[y - y0] = x;
          }
        }
        for (int y = from; y < to; y++) {
          int x0 = (tops[y - y0] + 32768) >> 16, x1 = (ends[y - y0] + 32768) >> 16;
          if (x0 < 0) x0 = 0;
          if (x1 > W) x1 = W;
          if (x1 <= x0) continue;
          if (p.color == SIGN) sign(canvas.px + y * W, y, x0, x1);
          else __builtin_memset(canvas.px + y * W + x0, p.color, size_t(x1 - x0));
        }
      }
    }
  }

  // Where a row of the screen meets a level `high`: the place at its left, and the step per pixel.
  struct Scan {
    float x, z, dx, dz, far;
  };
  Scan scan(int y, float high) const {
    const float down = float(y) + 0.5f - H / 2;
    const float fall = -(cam.ahead.y * FOCUS + cam.down.y * down);
    const float k = (cam.at.y - high) / fall;
    const float x = cam.ahead.x * FOCUS + cam.down.x * down - cam.right.x * (W / 2 - 0.5f);
    const float z = cam.ahead.z * FOCUS + cam.down.z * down - cam.right.z * (W / 2 - 0.5f);
    return {cam.at.x + x * k, cam.at.z + z * k, cam.right.x * k, cam.right.z * k, k * FOCUS};
  }

  void ground(uint8_t* row, int y, float horizon) const {
    if (float(y) < horizon + 1.5f) {
      const float above = (horizon + 1.5f - float(y)) / 7;
      const int whole = int(above), part = int((above - float(whole)) * 16);
      const uint8_t a = uint8_t(SKY + (whole >= SKIES ? SKIES - 1 : whole)), b = uint8_t(SKY + (whole + 1 >= SKIES ? SKIES - 1 : whole + 1));
      const uint8_t* threshold = BAYER4[y & 3];
      const uint32_t four = uint32_t(part > threshold[0] ? b : a) | uint32_t(part > threshold[1] ? b : a) << 8 | uint32_t(part > threshold[2] ? b : a) << 16 |
                            uint32_t(part > threshold[3] ? b : a) << 24;
      for (int x = 0; x < W; x += 4) __builtin_memcpy(row + x, &four, 4);
      for (const Star& star : s->stars)
        if (star.y == y || star.y == y - 1) row[star.x] = STAR, row[star.x ? star.x - 1 : 0] = STAR;
      return;
    }
    const Scan at = scan(y, 0);
    const int f = int((at.far - s->fog_near) / 42);
    const uint8_t first = uint8_t(BASE + (f < 0 ? 0 : f >= FOGS ? FOGS - 1 : f) * PAINTS);
    if (f >= FOGS) {
      __builtin_memset(row, first, W);
      return;
    }
    // 16.16; the picture repeats, so it may overflow.
    uint32_t u = uint32_t(int64_t(at.x * 65536)), v = uint32_t(int64_t(at.z * 65536));
    const uint32_t du = uint32_t(int32_t(at.dx * 65536)), dv = uint32_t(int32_t(at.dz * 65536));
    for (int x = 0; x < W; x++, u += du, v += dv) row[x] = uint8_t(first + s->ground[(v >> 16 & (GROUND - 1)) * GROUND + (u >> 16 & (GROUND - 1))]);
  }

  // The logo on the roof: the same, on another level.
  void sign(uint8_t* row, int y, int x0, int x1) const {
    const assets::Bitmap& logo = assets::LOGO_200;
    const Scan at = scan(y, HALL_H);
    constexpr float SIZE = 2.0f;  // pixels of the logo to a unit
    int32_t u = int32_t(((at.x - HALL_X) * SIZE + float(logo.w) / 2) * 65536), v = int32_t(((HALL_Z - at.z) * SIZE + float(logo.h) / 2) * 65536);
    const int32_t du = int32_t(at.dx * SIZE * 65536), dv = int32_t(-at.dz * SIZE * 65536);
    u += du * x0, v += dv * x0;
    const int stride = (logo.w + 7) / 8;
    for (int x = x0; x < x1; x++, u += du, v += dv) {
      const uint32_t px = uint32_t(u >> 16), py = uint32_t(v >> 16);
      const bool ink = px < logo.w && py < logo.h && logo.bits[py * uint32_t(stride) + (px >> 3)] & 0x80 >> (px & 7);
      row[x] = ink ? color::Light : color::Dark;
    }
  }
} city;

}  // namespace

Effect& fx_city = city;
