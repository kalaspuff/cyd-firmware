// Metaballs as the style guide's blobs: green and pink ones with a thick outline, which merge and
// split, contour lines around them like on a map, and faces on the big ones.
// The field is smooth, so it's summed for one pixel in four (a table lookup and three additions
// for each ball in reach) and blended for the others, but edges and outlines have full resolution.
// The outline comes from masks with a bit per pixel, 32 pixels at a time. Where green and pink
// meet, a multiplication for each pair of pixels decides which of them it gets.
#include <cstring>

#include "core/effect.h"
#include "core/sine.h"
#include "effects/dither.h"

namespace {

constexpr int BASE = color::FirstFree;
constexpr int HALO = BASE;       // colors for contour lines, from far to near
constexpr int BALLS = 7;
constexpr int FACES = 3;         // the first balls are the largest, and have faces
constexpr int INSIDE = 96;       // the field at the edge of a blob, 256 in the middle of a ball
constexpr int BANDS = INSIDE / 16;
constexpr int PEN = 4;           // the outline's thickness
constexpr int WORDS = W / 32;

struct Ball {
  int x, y;    // in pixels
  int reach;   // where its field ends
  int scale;   // makes (distance / reach)^2 a table index, 16.16
};

constexpr int RING = 2 * PEN + 1;     // rows around the one that is drawn
constexpr int REACHES = 3;            // half widths of the pen's rows: 1, 3 and 4

struct Row {
  uint32_t mask[WORDS];               // which pixels are inside
  uint32_t worn[REACHES][WORDS];      // the same without what is within 1, 3 or 4 of the edge
  bool empty[WORDS];                  // no ball reaches these pixels
  uint8_t bands[W];                   // outside: which contour band. Inside: the color
};

struct State {
  uint8_t falloff[257];               // of the squared distance
  uint32_t field[2][W / 2 + 1];       // every other pixel of two even rows, the pink balls' << 16
  Row rows[RING];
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
  Group group() const override { return Group::Citizens; }
  bool races_beam() const override { return true; }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    for (int i = 0; i < 256; i++) s->falloff[i] = uint8_t((255 - i) * (255 - i) / 255);  // (1 - d^2 / R^2)^2
    const uint32_t dark = FIXED_RGB[color::Dark], forest = FIXED_RGB[color::Forest];
    pal.gradient(HALO, HALO + BANDS - 1, mix_rgb(dark, forest, 110), mix_rgb(forest, FIXED_RGB[color::Green], 160));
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

  // Sums the field for an even row, at every other pixel.
  void sum(int y, uint32_t* field) {
    memset(field, 0, sizeof s->field[0]);
    for (int n = 0; n < BALLS; n++) {
      const Ball& b = s->balls[n];
      const int shift = ORBITS[n].pink ? 16 : 0;
      const int dy = y - b.y;
      const int rest = b.reach * b.reach - dy * dy;
      if (rest <= 0) continue;
      const int half = int(isqrt(uint32_t(rest)));
      const int x0 = b.x - half < 0 ? 0 : (b.x - half + 1) / 2, x1 = b.x + half > W ? W / 2 : (b.x + half) / 2;
      const int from = 2 * x0 - b.x;
      int d = (from * from + dy * dy) * b.scale, step = 4 * (from + 1) * b.scale;
      const int more = 8 * b.scale;
      for (int x = x0; x <= x1; x++) {
        field[x] += uint32_t(s->falloff[d >> 16]) << shift;
        d += step, step += more;
      }
    }
  }

  // Works out row y, for y = 0, 1, 2 and so on. The outline of the last rows needs some below them.
  void sample(int y) {
    if (y == 0) sum(0, s->field[1]);
    if (y % 2 == 0) {
      memcpy(s->field[0], s->field[1], sizeof s->field[0]);
      sum(y + 2, s->field[1]);
    }
    const uint32_t* here = s->field[0];
    const uint32_t* next = s->field[y & 1];
    auto at = [&](int i) { return (here[i] + next[i]) >> 1 & 0x7FFF7FFF; };
    Row& row = s->rows[y % RING];
    const uint8_t* threshold = BAYER4[y >> 1 & 3];
    uint32_t v = at(0);
    for (int w = 0; w < WORDS; w++) {
      uint32_t bits = 0;
      uint8_t* band = row.bands + w * 32;
      uint32_t any = v;
      for (int i = 1; i <= 16; i++) any |= here[w * 16 + i] | next[w * 16 + i];
      row.empty[w] = !any;
      if (!any) {
        memset(band, 0, 32);
        row.mask[w] = 0;
        continue;
      }
      for (int i = 0; i < 16; i++, band += 2) {
        const uint32_t to = at(w * 16 + i + 1);
        const uint32_t f = (v & 0xFFFF) + (v >> 16), g = (f + (to & 0xFFFF) + (to >> 16)) >> 1;  // two pixels
        bits <<= 2;
        band[0] = uint8_t(f >> 4), band[1] = uint8_t(g >> 4);
        if (f >= INSIDE || g >= INSIDE) {
          // Dithered where pink is 3/8 to 5/8 of the field.
          const uint8_t c = (v >> 16) * 64 > f * (25u + threshold[i & 3]) ? color::Pink : color::Green;
          if (f >= INSIDE) bits |= 2, band[0] = c;
          if (g >= INSIDE) bits |= 1, band[1] = c;
        }
        v = to;
      }
      row.mask[w] = bits;
    }
    for (int w = 0; w < WORDS; w++) {
      const uint32_t* m = row.mask;
      const uint32_t before = w ? m[w - 1] : ~0u, bits = m[w], after = w + 1 < WORDS ? m[w + 1] : ~0u;
      uint32_t all = bits;
      for (int i = 1; i <= 4; i++) {
        if (all) all &= (bits >> i | before << (32 - i)) & (bits << i | after >> (32 - i));
        if (i != 2) row.worn[i == 1 ? 0 : i - 2][w] = all;
      }
    }
  }

  // The pixels of row y that are inside, and more than the pen's radius away from the edge.
  void wear(int y, uint32_t* out) const {
    static constexpr uint8_t REACH[PEN + 1] = {2, 2, 1, 1, 0};  // of the rows of a disc
    for (int w = 0; w < WORDS; w++) out[w] = ~0u;
    for (int k = y < PEN ? -y : -PEN; k <= PEN; k++) {
      const uint32_t* worn = s->rows[(y + k) % RING].worn[REACH[k < 0 ? -k : k]];
      for (int w = 0; w < WORDS; w++) out[w] &= worn[w];
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms;
    place(t);
    for (int y = 0; y < PEN; y++) sample(y);
    uint32_t inner[WORDS];
    for (int y = 0; y < H; y++) {
      sample(y + PEN);
      wear(y, inner);
      const Row& here = s->rows[y % RING];
      const Row& below = s->rows[(y + 1) % RING];
      uint8_t* row = canvas.row(y);
      for (int w = 0; w < WORDS; w++) {
        const uint32_t in = here.mask[w], deep = inner[w];
        const uint8_t* band = here.bands + w * 32;
        const uint8_t* under = below.bands + w * 32;
        uint8_t* out = row + w * 32;
        if (deep == ~0u) {
          memcpy(out, band, 32);
          continue;
        }
        if (here.empty[w] && below.empty[w]) {
          memset(out, color::Dark, 32);
          continue;
        }
        int before = w ? band[-1] : band[0];
        uint32_t bit = 0x80000000u;
        for (int i = 0; i < 32; i++, bit >>= 1) {
          const int b = band[i];
          if (deep & bit) out[i] = uint8_t(b);
          else if (in & bit) out[i] = color::Light;
          else out[i] = (b == under[i] && (b == before || !b)) ? uint8_t(color::Dark) : uint8_t(HALO + b);
          before = b;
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
