// Metaballs as the style guide's blobs: green and pink ones with a thick outline, which merge and
// split, contour lines around them like on a map, and faces on the big ones.
// Per pixel inside a ball's reach: one table lookup and three additions, for one to three balls.
// The outline comes from masks with a bit per pixel, 32 pixels at a time. Where green and pink
// meet, a multiplication decides which of them a pixel gets.
#include <cstring>

#include "core/effect.h"
#include "core/sine.h"
#include "effects/dither.h"

namespace {

constexpr int BASE = color::FirstFree;
constexpr int HALO = BASE;       // 8 colors for contour lines, from far to near
constexpr int BALLS = 7;
constexpr int FACES = 3;         // the first balls are the largest, and have faces
constexpr int INSIDE = 96;       // the field at the edge of a blob, 256 in the middle of a ball
constexpr int PEN = 4;           // the outline's thickness
constexpr int WORDS = W / 32;

struct Ball {
  int x, y;    // in pixels
  int reach;   // where its field ends
  int scale;   // makes (distance / reach)^2 a table index, 16.16
};

struct State {
  uint8_t falloff[257];          // of the squared distance
  uint16_t field[2][W];          // of the green balls and the pink ones
  uint32_t mask[2 * PEN + 1][WORDS];  // a ring of rows: which pixels are inside
  uint8_t bands[2 * PEN + 1][W];      // outside: which contour band. Inside: the color
  Ball balls[BALLS];
};

// Reach, the size of the path, and how fast it goes around it.
struct Orbit {
  uint8_t reach, width, height, speed_x, speed_y;
  uint8_t phase;
  uint8_t pink;
};
constexpr Orbit ORBITS[BALLS] = {
    {104, 96, 52, 5, 7, 0, 0},    {92, 106, 62, 4, 6, 130, 1}, {76, 116, 76, 6, 5, 60, 0}, {58, 134, 92, 9, 7, 200, 0},
    {54, 124, 96, 7, 11, 20, 1}, {46, 140, 90, 8, 13, 90, 1}, {42, 120, 100, 13, 9, 170, 0},
};

struct Blobs final : Effect {
  State* s = nullptr;

  const char* name() const override { return "blobs"; }
  bool races_beam() const override { return true; }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    for (int i = 0; i < 256; i++) s->falloff[i] = uint8_t((255 - i) * (255 - i) / 255);  // (1 - d^2 / R^2)^2
    const uint32_t dark = FIXED_RGB[color::Dark], forest = FIXED_RGB[color::Forest];
    pal.gradient(HALO, HALO + 7, mix_rgb(dark, forest, 110), mix_rgb(forest, FIXED_RGB[color::Green], 160));
  }

  void place(uint32_t t) {
    for (int i = 0; i < BALLS; i++) {
      const Orbit& o = ORBITS[i];
      const uint32_t phase = uint32_t(o.phase) << 8;
      Ball& b = s->balls[i];
      b.x = W / 2 + (sin16(t * o.speed_x + phase) * o.width >> 15);
      b.y = H / 2 + (sin16(t * o.speed_y + phase * 3) * o.height >> 15);
      b.reach = o.reach + (sin16(t * 40 + phase) * 4 >> 15);
      b.scale = (256 << 16) / (b.reach * b.reach);
    }
  }

  // The field of a row below the canvas is needed too, for the outline of the last rows.
  void sample(int y) {
    memset(s->field, 0, sizeof s->field);
    for (int n = 0; n < BALLS; n++) {
      const Ball& b = s->balls[n];
      uint16_t* field = s->field[ORBITS[n].pink];
      const int dy = y - b.y;
      const int rest = b.reach * b.reach - dy * dy;
      if (rest <= 0) continue;
      const int half = int(isqrt(uint32_t(rest)));
      const int x0 = b.x - half < 0 ? 0 : b.x - half, x1 = b.x + half >= W ? W - 1 : b.x + half;
      int d = ((x0 - b.x) * (x0 - b.x) + dy * dy) * b.scale, step = (2 * (x0 - b.x) + 1) * b.scale;
      for (int x = x0; x <= x1; x++) {
        field[x] = uint16_t(field[x] + s->falloff[d >> 16]);
        d += step, step += 2 * b.scale;
      }
    }
    uint32_t* mask = s->mask[y % (2 * PEN + 1)];
    uint8_t* bands = s->bands[y % (2 * PEN + 1)];
    const uint8_t* threshold = BAYER4[y >> 1 & 3];
    for (int w = 0; w < WORDS; w++) {
      uint32_t bits = 0;
      for (int i = 0; i < 32; i++) {
        const int x = w * 32 + i;
        const int green = s->field[0][x], pink = s->field[1][x], f = green + pink;
        const bool in = f >= INSIDE;
        bits = bits << 1 | in;
        // Dithered where pink is 3/8 to 5/8 of the field.
        if (in) bands[x] = pink * 64 > f * (25 + threshold[x >> 1 & 3]) ? color::Pink : color::Green;
        else bands[x] = uint8_t(f >> 4);
      }
      mask[w] = bits;
    }
  }

  // The pixels of row y that are inside, and more than the pen's radius away from the edge.
  void erode(int y, uint32_t* out) const {
    static constexpr uint8_t HALF[PEN + 1] = {4, 4, 3, 3, 1};  // of a disc's rows
    for (int w = 0; w < WORDS; w++) out[w] = ~0u;
    for (int k = -PEN; k <= PEN; k++) {
      if (y + k < 0) continue;
      const uint32_t* m = s->mask[(y + k) % (2 * PEN + 1)];
      const int half = HALF[k < 0 ? -k : k];
      for (int w = 0; w < WORDS; w++) {
        const uint32_t before = w ? m[w - 1] : ~0u, here = m[w], after = w + 1 < WORDS ? m[w + 1] : ~0u;
        uint32_t all = here;
        for (int i = 1; i <= half; i++) all &= (here >> i | before << (32 - i)) & (here << i | after >> (32 - i));
        out[w] &= all;
      }
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms;
    place(t);
    for (int y = 0; y < PEN; y++) sample(y);
    uint32_t inner[WORDS];
    for (int y = 0; y < H; y++) {
      sample(y + PEN);
      erode(y, inner);
      const uint32_t* mask = s->mask[y % (2 * PEN + 1)];
      const uint8_t* bands = s->bands[y % (2 * PEN + 1)];
      const uint8_t* below = s->bands[(y + 1) % (2 * PEN + 1)];
      uint8_t* row = canvas.row(y);
      for (int w = 0; w < WORDS; w++) {
        const uint32_t in = mask[w], deep = inner[w];
        uint8_t* out = row + w * 32;
        if (deep == ~0u) {
          memcpy(out, bands + w * 32, 32);
          continue;
        }
        for (int i = 0; i < 32; i++) {
          const uint32_t bit = 0x80000000u >> i;
          const int x = w * 32 + i, b = bands[x];
          if (deep & bit) out[i] = uint8_t(b);
          else if (in & bit) out[i] = color::Light;
          else out[i] = b != below[x] || (x && b != bands[x - 1]) ? uint8_t(HALO + (b > 7 ? 7 : b)) : uint8_t(color::Dark);
        }
      }
    }
    for (int i = 0; i < FACES; i++) face(canvas, i, t);
  }

  void face(Canvas& canvas, int i, uint32_t t) {
    const Ball& b = s->balls[i];
    // Two faces don't fit in one blob: the smaller one goes when they come together.
    int room = 256;
    for (int k = 0; k < i; k++) {
      const Ball& o = s->balls[k];
      const int away = int(isqrt(uint32_t((o.x - b.x) * (o.x - b.x) + (o.y - b.y) * (o.y - b.y))));
      const int r = (away - 52) * 16;
      if (r < room) room = r;
    }
    if (room < 90) return;
    // The nearest other ball is what it looks at.
    int lx = 0, ly = 0, best = 1 << 30;
    for (int k = 0; k < BALLS; k++) {
      const int dx = s->balls[k].x - b.x, dy = s->balls[k].y - b.y, d = dx * dx + dy * dy;
      if (k != i && d < best && d > 900) best = d, lx = dx, ly = dy;
    }
    const int far = int(isqrt(uint32_t(best))) + 1;
    const int size = b.reach * room / 256;
    const int eye = size / 8, gap = size / 6, pupil = eye * 5 / 9;
    const int cx = b.x, cy = b.y - size / 10;
    const int px = lx * (eye - pupil) / far, py = ly * (eye - pupil) / far;
    const uint32_t blink = (t + uint32_t(i) * 1300) % 3700;
    for (int side = -1; side <= 1; side += 2) {
      const int ex = cx + side * gap;
      if (blink < 130) {
        canvas.rect(ex - eye, cy - 1, 2 * eye + 1, 3, color::Dark);
        continue;
      }
      canvas.disc(ex, cy, eye, color::Light);
      canvas.disc(ex + px, cy + py, pupil, color::Dark);
    }
    // The smile: an arc of thick dots.
    const int r = size / 7, pen = size / 45 + 1;
    for (int a = 14; a <= 114; a += 4)
      canvas.disc(cx + r * cos8(uint32_t(a)) / 127, cy + size / 7 + r * sin8(uint32_t(a)) / 127, pen, color::Dark);
  }
} blobs;

}  // namespace

Effect& fx_blobs = blobs;
