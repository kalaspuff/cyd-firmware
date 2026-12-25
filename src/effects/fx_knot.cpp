// The Chaosknoten, the knot in the logo of the Chaos Computer Club: a flat cable of four wires ties
// itself into it, is pulled tight, turns once around, and ends as the logo, with its plug.
// The cable's middle is a curve through a few points, for the loose knot and for the tight one, with
// the way that its flat side is wide. Every wire is a chain of short thick lines in three layers: a
// dark edge, the wire, and the light on it. All of them are painted from back to front, and an edge
// counts as a bit further back than its wire, so that wires cover each other where they cross, but not
// their own next piece.
#include <cmath>
#include <cstring>

#include "assets/fonts.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/ease.h"

namespace {

struct Vec {
  float x, y, z;
};
constexpr Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec operator*(Vec a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec unit(Vec a) { return a * (1 / sqrtf(dot(a, a) + 1e-6f)); }

// Where the cable goes: x to the right, y down, z towards the viewer, in pixels of the logo as it fills
// the screen. `side` is the way from the first wire to the last.
struct Knob {
  Vec at, side;
};
// The logo, which is an overhand knot. The cable comes from the plug and goes down into the middle
// (1). It turns up in front of itself and leaves over the top (2), comes down behind (3), and crosses
// the front as the band that holds everything (4). Then its end goes through between the first way
// down and what is behind (5).
constexpr Knob TIGHT[] = {
    {{128, 57, 0}, {0, 1, 0}},
    {{155, 57, 0}, {0, 1, 0}},
    {{182, 58, 0}, {-0.1f, 1, 0}},
    {{203, 68, 0}, {-0.5f, 0.8f, 0}},  // 1
    {{218, 84, -2}, {-0.7f, 0.6f, 0}},
    {{233, 99, 4}, {-0.8f, 0.55f, 0}},
    {{249, 107, 10}, {-0.9f, 0.3f, 0}},
    {{252, 91, 15}, {-0.95f, 0.3f, 0}},  // 2
    {{239, 69, 15}, {-0.9f, 0.4f, 0}},
    {{223, 46, 12}, {-0.9f, 0.4f, 0}},
    {{213, 38, 0}, {-0.95f, 0.3f, 0}},
    {{211, 50, -14}, {-0.95f, 0.2f, 0}},
    {{212, 76, -24}, {-0.9f, -0.1f, 0}},  // 3
    {{205, 92, -10}, {-0.3f, -0.9f, 0}},
    {{207, 97, 19}, {-0.2f, -0.95f, 0}},
    {{232, 90, 37}, {-0.35f, -0.9f, 0}},  // 4
    {{258, 75, 36}, {-0.6f, -0.8f, 0}},
    {{264, 86, 25}, {-0.9f, -0.4f, 0}},
    {{241, 91, 9}, {-1, -0.1f, 0}},  // 5
    {{229, 103, -17}, {-1, 0.1f, 0}},
    {{241, 120, -14}, {-1, 0, 0}},
    {{243, 150, 0}, {-1, 0, 0}},
    {{243, 180, 0}, {-1, 0, 0}},
    {{243, 205, 0}, {-1, 0, 0}},
};
constexpr int KNOBS = sizeof TIGHT / sizeof TIGHT[0];
// The same way with room to see it, to the right of the plug.
constexpr Knob LOOSE[KNOBS] = {
    {{128, 57, 0}, {0, 1, 0}},
    {{160, 60, 0}, {-0.2f, 1, 0}},
    {{196, 76, 0}, {-0.45f, 0.9f, 0}},
    {{232, 102, 0}, {-0.6f, 0.75f, 0}},  // 1
    {{268, 126, 0}, {-0.5f, 0.85f, 0}},
    {{305, 143, 0}, {-0.3f, 0.95f, 0}},
    {{345, 143, 4}, {0.4f, 0.9f, 0}},
    {{374, 100, 10}, {1, 0.1f, 0}},  // 2
    {{350, 44, 10}, {0.7f, -0.6f, 0}},
    {{300, 18, 6}, {0.2f, -1, 0}},
    {{244, 18, -4}, {-0.3f, -0.9f, 0}},
    {{206, 44, -18}, {-0.9f, -0.5f, 0}},
    {{190, 90, -30}, {-1, 0, 0}},  // 3
    {{202, 134, -22}, {-0.9f, 0.2f, 0}},
    {{226, 152, 4}, {-0.7f, -0.6f, 0}},
    {{254, 132, 30}, {-0.7f, -0.7f, 0}},  // 4
    {{290, 100, 42}, {-0.1f, -1, 0}},
    {{320, 102, 32}, {-0.7f, -0.7f, 0}},
    {{322, 126, 6}, {-1, -0.2f, 0}},  // 5
    {{314, 156, -20}, {-1, -0.2f, 0}},
    {{304, 186, -22}, {-1, 0, 0}},
    {{296, 215, -10}, {-1, 0, 0}},
    {{290, 245, 0}, {-1, 0, 0}},
    {{285, 275, 0}, {-1, 0, 0}},
};
constexpr int TAIL = KNOBS - 4;  // from here on every wire of the tight knot has its own way

constexpr int WIRES = 4;
constexpr float GAP = 10.4f;  // between two wires
constexpr int SAMPLES = 160;
constexpr int LEAD = 14, PLUG = 60;  // points of each wire inside the plug, and of its housing
constexpr int POINTS = (SAMPLES + LEAD) * WIRES + PLUG;
constexpr Vec TAILS[WIRES][4] = {
    {{258, 117, -10}, {265, 124, 0}, {277, 131, 2}, {296, 131, 2}},
    {{253, 120, -11}, {264, 146, -4}, {250, 173, -8}, {216, 178, -8}},
    {{243, 122, -11}, {248, 150, 3}, {240, 184, 6}, {250, 213, 4}},
    {{233, 122, -10}, {228, 138, 2}, {223, 151, 4}, {222, 164, 4}},
};
// Inside the plug, up to where the cable begins.
constexpr Vec LEADS[WIRES][4] = {
    {{101, 16, 0}, {102, 36, 0}, {112, 41.4f, 0}, {128, 41.4f, 0}},
    {{66, 17, 0}, {82, 37, 0}, {97, 51.8f, 0}, {128, 51.8f, 0}},
    {{63, 101, 0}, {79, 78, 0}, {95, 62.2f, 0}, {128, 62.2f, 0}},
    {{101, 101, 0}, {102, 80, 0}, {112, 72.6f, 0}, {128, 72.6f, 0}},
};
constexpr Vec HOUSING[] = {{140, 31, 0}, {137, 14, 0}, {124, 9, 0}, {78, 6.5f, 0}, {20, 9, 0}, {11, 18, 0}, {7, 57, 0}, {11, 98, 0}, {20, 108, 0}, {78, 109, 0}, {124, 108, 0}, {135, 102, 0}, {140, 85, 0}};
constexpr int CORNERS = sizeof HOUSING / sizeof HOUSING[0];
constexpr int BAND = 16;
constexpr int SHADES = 22, PLAIN = 15;  // of each color; the first are for the wires, all for their light
constexpr int BASE = color::FirstFree;  // a ramp for each wire, then the plug's

struct Point {
  int16_t x, y;   // sixteenths of a pixel
  int16_t z;      // quarters
  uint8_t half;   // half the width of a wire, in sixteenths
  uint8_t color;  // of the wire; 0 ends a chain
};

// The way from a point to the next one, turned so that it never goes up.
struct Way {
  float x, y, end_x, end_y;  // pixels; it's a bit longer than the way itself, so that no gap shows in a bend
  float right, down;         // the direction, of length 1
  int32_t lean, tilt;        // 16.16: how far x moves with each row along its sides, and along its ends
  int16_t top, bottom;       // the rows it may touch
};

constexpr uint32_t LOGO_MS = 18500;  // when it is the logo

enum Layer : uint8_t { Edge, Body, Shine, LAYERS };

typedef uint32_t __attribute__((may_alias)) Four;  // pixels at once

struct State {
  Point points[POINTS];
  Way ways[POINTS];
  uint16_t order[POINTS * LAYERS];
  uint16_t first[513];
  int count, pieces;
};

struct Knot final : Effect {
  State* s = nullptr;

  const char* name() const override { return "knot"; }
  Group group() const override { return Group::Solids; }
  bool races_beam() const override { return true; }
  uint32_t duration_ms() const override { return LOGO_MS + 6500; }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    static constexpr uint8_t COLORS[WIRES + 1] = {color::Green, color::Teal, color::Yellow, color::Pink, color::Light};
    const uint32_t dark = FIXED_RGB[color::Dark], light = FIXED_RGB[color::Light];
    for (int w = 0; w <= WIRES; w++) {
      const uint32_t c = FIXED_RGB[COLORS[w]];
      const int first = BASE + w * SHADES;
      pal.gradient(first, first + PLAIN - 1, mix_rgb(dark, c, 80), c);
      pal.gradient(first + PLAIN - 1, first + SHADES - 1, c, mix_rgb(c, light, 220));
    }
  }

  // Catmull-Rom.
  static Vec curve(Vec a, Vec b, Vec c, Vec d, float k) {
    return b + ((c - a) * k + (a * 2 - b * 5 + c * 4 - d) * (k * k) + ((b - c) * 3 + d - a) * (k * k * k)) * 0.5f;
  }

  struct Camera {
    Vec turn[3];  // what is right, down and near on the screen
    Vec middle;
    float zoom;
  };

  // Adds a point to a chain. `glow` is 0 to 1.
  void add(const Camera& cam, Vec p, Vec dir, float half, int color, float glow) {
    if (s->count >= POINTS) return;
    const Vec q = p - cam.middle;
    const Vec v = {dot(cam.turn[0], q), dot(cam.turn[1], q), dot(cam.turn[2], q)};
    const float scale = 900 / (900 - v.z) * cam.zoom;
    // A wire is brightest where it lies across the light, which comes from the upper left. What is
    // further away is darker.
    const float along = dot(unit({dot(cam.turn[0], dir), dot(cam.turn[1], dir), dot(cam.turn[2], dir)}), Vec{-0.45f, -0.65f, 0.61f});
    float shade = (0.45f + 0.55f * (1 - along * along)) * clamp01(0.8f + v.z / 110) * (PLAIN - 1);
    shade += glow * (SHADES - 5 - shade);
    auto fit = [](float a) { return int16_t(a < -8000 ? -8000 : a > 16000 ? 16000 : a); };
    const Point next = {fit((W / 2 + v.x * scale) * 16), fit((H / 2 + v.y * scale) * 16), int16_t(v.z * 4), uint8_t(half * scale * 16),
                        uint8_t(BASE + color * SHADES + int(shade))};
    // Where the chain is as good as straight, the point before isn't needed.
    if (s->count >= 2 && s->points[s->count - 2].color && s->points[s->count - 1].color) {
      Point& last = s->points[s->count - 1];
      const Point& first = s->points[s->count - 2];
      const int dx = next.x - first.x, dy = next.y - first.y, dz = next.z - first.z, ex = last.x - first.x, ey = last.y - first.y;
      const int across = dx * ey - dy * ex, length = dx * dx + dy * dy, shades = next.color - first.color;
      if (length < 256 * 26 * 26 && int64_t(across) * across < int64_t(length) * 36 && dz < 24 && dz > -24 && shades <= 1 && shades >= -1) {
        last = next;
        return;
      }
    }
    s->points[s->count++] = next;
  }
  void end_chain() { s->points[s->count - 1].color = 0; }

  // Where the light is that runs through the cable, and turns everything green: 0 is at the plug, 1 at
  // the end.
  static float glow(float at, float pulse) {
    const float d = (at - pulse) * 9;
    return d > 1 || d < -1 ? 0 : 1 - d * d;
  }

  void plug(const Camera& cam, float shown, float pulse) {
    if (shown <= 0) return;
    const float from = -0.3f;
    for (int i = 0; i < PLUG; i++) {
      const float along = float(i) / (PLUG - 1) * shown * (CORNERS - 1) * 0.9999f;
      const int k = int(along);
      const Vec a = HOUSING[k ? k - 1 : 0], b = HOUSING[k], c = HOUSING[k + 1], d = HOUSING[k + 2 < CORNERS ? k + 2 : CORNERS - 1];
      add(cam, curve(a, b, c, d, along - float(k)), c - b, 4.6f, pulse > from ? 0 : WIRES, glow(from + 0.1f, pulse));
    }
    end_chain();
  }

  void cable(const Camera& cam, float tight, float length, float leads, float pulse) {
    const float flip = tight * (1 - tight) * 4;
    for (int w = 0; w < WIRES; w++) {
      const float off = (float(w) - (WIRES - 1) / 2.0f) * GAP;
      // The wires inside the plug.
      Vec last = LEADS[w][0] - (LEADS[w][1] - LEADS[w][0]);
      for (int i = 0; i < LEAD && leads > 0; i++) {
        const float along = float(i) / (LEAD - 1) * leads * 2.9999f;
        const int k = int(along);
        const Vec* const p = LEADS[w];
        const Vec at = curve(p[k ? k - 1 : 0], p[k], p[k + 1], p[k + 2 < 4 ? k + 2 : 3], along - float(k));
        const float place = (float(i) / LEAD - 1) * 0.2f;
        add(cam, at, at - last, 4.3f, pulse > place ? 0 : w, glow(place, pulse));
        last = at;
      }
      if (leads > 0 && length <= 0) end_chain();
      for (int i = 0; i < SAMPLES && length > 0; i++) {
        const float at = float(i) / (SAMPLES - 1);
        const bool end = at >= length || i == SAMPLES - 1;
        const float along = (end ? length : at) * (KNOBS - 1) * 0.9999f;
        const int k = int(along);
        Vec way[4], side[4];
        for (int j = 0; j < 4; j++) {
          int n = k - 1 + j;
          n = n < 0 ? 0 : n >= KNOBS ? KNOBS - 1 : n;
          const Knob &a = LOOSE[n], &b = TIGHT[n];
          // Where the cable's sides change places on the way, it turns rather than getting thin.
          side[j] = unit(a.side + (b.side - a.side) * tight + Vec{0, 0, flip}) * off;
          const Vec loose = a.at, firm = n >= TAIL ? TAILS[w][n - TAIL] - side[j] : b.at;
          way[j] = loose + (firm - loose) * tight + side[j];
        }
        const Vec p = curve(way[0], way[1], way[2], way[3], along - float(k));
        add(cam, p, p - last, 4.3f, pulse > at ? 0 : w, glow(at, pulse));
        last = p;
        if (!end) continue;
        end_chain();
        break;
      }
    }
  }

  // By depth, in steps of half a pixel.
  int bucket(int i, int layer) const {
    static constexpr int8_t FORWARD[LAYERS] = {-22, 0, 9};
    const int b = ((s->points[i].z + s->points[i + 1].z) / 2 + FORWARD[layer]) / 2 + 256;
    return b < 0 ? 0 : b > 511 ? 511 : b;
  }

  void find_ways() {
    for (int i = 0; i + 1 < s->count; i++) {
      const Point *a = &s->points[i], *b = a + 1;
      if (!a->color) continue;
      const float over = float(a->half) / 80 + 0.4f;
      if (a->y > b->y) a = b, b = &s->points[i];
      float dx = float(b->x - a->x) / 16, dy = float(b->y - a->y) / 16;
      const float length = sqrtf(dx * dx + dy * dy);
      dx = length < 0.2f ? 1 : dx / length, dy = length < 0.2f ? 0 : dy / length;
      Way& way = s->ways[i];
      way = {float(a->x) / 16 - dx * over, float(a->y) / 16 - dy * over, float(b->x) / 16 + dx * over, float(b->y) / 16 + dy * over, dx, dy, 0, 0, 0, 0};
      const float room = float(a->half) / 16 + 3;
      way.top = int16_t(way.y - room), way.bottom = int16_t(way.end_y + room);
      // Close to level or upright counts as that.
      if (dy > 0.04f && fabsf(dx) > 0.04f) way.lean = int32_t(dx / dy * 65536), way.tilt = int32_t(dy / dx * 65536);
    }
  }

  void sort() {
    memset(s->first, 0, sizeof s->first);
    for (int i = 0; i + 1 < s->count; i++)
      if (s->points[i].color)
        for (int l = 0; l < LAYERS; l++) s->first[bucket(i, l) + 1]++;
    for (int b = 0; b < 512; b++) s->first[b + 1] = uint16_t(s->first[b + 1] + s->first[b]);
    s->pieces = s->first[512];
    for (int i = 0; i + 1 < s->count; i++)
      if (s->points[i].color)
        for (int l = 0; l < LAYERS; l++) s->order[s->first[bucket(i, l)]++] = uint16_t(i * 4 + l);
  }

  // Paints a way `half` pixels thick to both sides, moved by `move` pixels to the right and down, as
  // far as it is in the band from row y0.
  // With a rim, only that much along both sides: the rest is about to be covered.
  // The compiler would call memset for each of its short rows, which takes longer than they do.
  __attribute__((optimize("no-tree-loop-distribute-patterns"), noinline))
  static void piece(uint8_t* px, int y0, const Way& way, float half, float move, uint8_t c, float rim = 0) {
    const float x = way.x + move, y = way.y + move, end_x = way.end_x + move, end_y = way.end_y + move;
    const float high = half * fabsf(way.right);
    // Rows whose middle it covers.
    int from = int(y - high + 0.5f), to = int(end_y + high + 0.5f);
    if (from < y0) from = y0;
    if (to > y0 + BAND) to = y0 + BAND;
    if (from >= to) return;
    // It lies between two lines along it and two across it. a and b are its left, c and d its right.
    int32_t la, lb, ra, rb, da = way.lean, db = -way.tilt;
    if (!way.lean) {
      const float wide = way.down > 0.5f ? half : 0;
      const float x0 = x < end_x ? x : end_x, x1 = x < end_x ? end_x : x;
      la = lb = int32_t((x0 - wide) * 65536), ra = rb = int32_t((x1 + wide) * 65536), db = 0;
    } else {
      const float row = float(from) + 0.5f, wide = half / way.down;
      const float side = (row - y) * float(way.lean) + x * 65536;
      la = int32_t(side - wide * 65536), ra = int32_t(side + wide * 65536);
      const int32_t begin = int32_t(x * 65536 - (row - y) * float(way.tilt)), end = int32_t(end_x * 65536 - (row - end_y) * float(way.tilt));
      lb = way.right > 0 ? begin : end, rb = way.right > 0 ? end : begin;
    }
    const int32_t hole = way.lean && rim > 0 ? int32_t(rim / way.down * 65536) + 32768 : 1 << 28;
    const uint32_t four = c * 0x01010101u;
    uint8_t* row = px + from * W;
    for (int n = to - from; n > 0; n--, row += W, la += da, lb += db, ra += da, rb += db) {
      int x0 = ((la > lb ? la : lb) + 32768) >> 16, x1 = ((ra < rb ? ra : rb) + 32768) >> 16;
      if (x0 < 0) x0 = 0;
      if (x1 > W) x1 = W;
      uint8_t *p = row + x0, *stop = row + x1;
      const int in = (la + hole) >> 16, out = (ra - hole) >> 16;
      if (in < out && in < x1 && out > x0) {
        for (uint8_t* end = row + in; p < end;) *p++ = c;
        if (p < row + out) p = row + out;
      }
      if (stop - p > 7) {
        while (uintptr_t(p) & 3) *p++ = c;
        for (; p + 4 <= stop; p += 4) *reinterpret_cast<Four*>(p) = four;
      }
      while (p < stop) *p++ = c;
    }
  }

  // The first letters of a word, as far as they are in the band from row y0.
  static void text(Canvas& canvas, int x, int y, const char* word, int letters, int y0) {
    const Font& font = assets::JERSEY_20;
    for (; *word && letters > 0; word++, letters--) {
      const Glyph& g = *font.find(uint8_t(*word));
      const int stride = (g.w + 7) / 8;
      for (int gy = 0; gy < g.h; gy++) {
        const int row = y + g.dy + gy;
        if (row >= y0 && row < y0 + BAND) canvas.blit1(x + g.dx, row, font.bits + g.offset + gy * stride, g.w, 1, color::Light);
      }
      x += g.advance;
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms;
    const float length = ease_both(progress(t, 1700, 6300)), tight = ease_both(progress(t, 8300, 2400));
    const float pulse = t < LOGO_MS ? -1 : -0.35f + 1.5f * progress(t, LOGO_MS, 1800);

    // First the plug, then along with the cable, near to the knot when it's tight, and back.
    const float follow = ease_both(progress(t, 1700, 2600)), near = ease_both(progress(t, 9000, 2400));
    const float back = ease_both(progress(t, LOGO_MS - 2000, 2000));
    auto stage = [&](float a, float b, float c, float d) { return mix(mix(mix(a, b, follow), c, near), d, back); };
    Camera cam;
    cam.middle = {stage(74, 262, 236, 160), stage(57, 106, 92, 109), 0};
    cam.zoom = stage(1.7f, 1, 1.9f, 1);
    // The knot rolls over once, about as the cable lies. Before that it sways a little.
    const float sway = (1 - back) * progress(t, 1700, 2500);
    const float yaw = sway * mix(0.22f, 0.5f, near) * sinf(float(t) * 0.0009f + 2.4f);
    const float pitch = 6.28319f * ease_both(progress(t, 11000, LOGO_MS - 12000)) + sway * 0.16f * sinf(float(t) * 0.0012f);
    const float sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch);
    cam.turn[0] = {cy, 0, sy};
    cam.turn[1] = {sy * sp, cp, -cy * sp};
    cam.turn[2] = {-sy * cp, sp, cy * cp};

    s->count = 0;
    plug(cam, ease_both(progress(t, 0, 1200)), pulse);
    cable(cam, tight, length, ease_both(progress(t, 900, 900)), pulse);
    find_ways();
    sort();

    for (int y0 = 0; y0 < H; y0 += BAND) {
      canvas.row(y0 + BAND - 1);
      memset(canvas.px + y0 * W, color::Dark, size_t(W * BAND));
      for (int n = 0; n < s->pieces; n++) {
        const int i = s->order[n] >> 2, layer = s->order[n] & 3;
        const Way& way = s->ways[i];
        if (way.bottom < y0 || way.top >= y0 + BAND) continue;
        const float half = float(s->points[i].half) / 16;
        const uint8_t c = s->points[i].color;
        if (layer == Edge) piece(canvas.px, y0, way, half + 1.6f, 0, color::Dark, 2.6f);
        else if (layer == Body) piece(canvas.px, y0, way, half, 0, c);
        else piece(canvas.px, y0, way, half * 0.33f, half * -0.25f, uint8_t(c + 4));
      }
      // It says who it is.
      static constexpr const char* WORDS[] = {"CHAOS", "COMPUTER", "CLUB"};
      for (int i = 0; i < 3; i++) {
        const uint32_t from = LOGO_MS + 1500 + uint32_t(i) * 350;
        const int y = 130 + i * 34;
        if (t < from || y >= y0 + BAND || y + 32 <= y0) continue;
        text(canvas, 16, y, WORDS[i], int((t - from) / 45), y0);
      }
    }
  }
} knot;

}  // namespace

Effect& fx_knot = knot;
