// The style guide's four line patterns, drawn stroke by stroke like on a plotter, up close. Then
// the view pulls back: they were wallpaper all along, which dissolves for the next one.
#include <cmath>
#include <cstring>

#include "assets/outlines.h"
#include "core/effect.h"
#include "effects/dither.h"
#include "effects/ease.h"

namespace {

constexpr int ROWS = 3, TRAILS = 4;
// Each row has its color, and shades of it up to light for where the pen has just been.
enum Ink : uint8_t { Line = 16, SHADES = 1 + TRAILS, Gantry = Line + ROWS * SHADES };

constexpr uint32_t DRAW_MS = 3500, PULL_MS = 850, HOLD_MS = 900, FADE_MS = 550;
constexpr uint32_t STEP_MS = DRAW_MS + PULL_MS + HOLD_MS + FADE_MS;

struct Pattern {
  const assets::Outline* outline;
  uint8_t from, to;  // the color changes as it is drawn
};
// The wallpaper has three rows of them: one in the middle, and the next two below and above it.
constexpr Pattern PATTERNS[] = {
    {&assets::OUTLINE_PATTERN_2, color::Coral, color::Pink},
    {&assets::OUTLINE_PATTERN_0, color::Teal, color::Green},
    {&assets::OUTLINE_PATTERN_1, color::Orange, color::Yellow},
    {&assets::OUTLINE_PATTERN_3, color::Teal, color::Lavender},
};
constexpr int PATTERN_COUNT = 4;
constexpr float CLOSE = 1.45f, FAR = 1.1f;  // the scales
constexpr int VIEWS = 48;  // where the camera is, over the time of the drawing

struct State {
  int views_of;  // the pattern that they are for
  float views[VIEWS + 1];
};

struct Lines final : Effect {
  State* s = nullptr;

  const char* name() const override { return "lines"; }
  uint32_t duration_ms() const override { return PATTERN_COUNT * STEP_MS - FADE_MS; }

  void start(FrameCtx& ctx, Canvas&, Palette&) override {
    s = ctx.arena.make<State>();
    s->views_of = -1;
  }

  // The point at a length along the outline, in pixels at the nominal size.
  static void along(const assets::Outline& o, float length, float& x, float& y) {
    int i = 0;
    while (i + 1 < o.stroke_count && length >= float(o.strokes[i].length)) length -= float(o.strokes[i++].length);
    const assets::Stroke& st = o.strokes[i];
    const assets::Point* p = o.points + st.first;
    x = float(p[0].x), y = float(p[0].y);
    length *= 16;
    for (int k = 1; k < st.count + st.closed; k++) {
      const assets::Point& q = p[k % st.count];
      const float dx = float(q.x) - x, dy = float(q.y) - y, d = sqrtf(dx * dx + dy * dy);
      if (length <= d) {
        if (d > 0) x += dx * length / d, y += dy * length / d;
        break;
      }
      length -= d, x += dx, y += dy;
    }
    x /= 16, y /= 16;
  }

  // The camera follows the pen, but calmly, and shows more of what is drawn than of what is to come.
  void plan(int pattern) {
    if (s->views_of == pattern) return;
    s->views_of = pattern;
    const assets::Outline& o = *PATTERNS[pattern].outline;
    const float most = float(o.w) / 2 - W / 2 / CLOSE + 6;
    for (int i = 0; i <= VIEWS; i++) {
      float y;
      along(o, float(o.length) * float(i) / VIEWS, s->views[i], y);
      s->views[i] = fmaxf(-most, fminf(most, s->views[i] - 30));
    }
    for (int round = 0; round < 24; round++) {
      float before = s->views[0];
      for (int i = 1; i < VIEWS; i++) {
        const float now = s->views[i];
        s->views[i] = (before + 2 * now + s->views[i + 1]) / 4;
        before = now;
      }
    }
  }

  // The same as assets::draw for all of an outline, but in half the time, as most of its lines are
  // level or upright: one rectangle each.
  static void draw_all(Canvas& canvas, const assets::Outline& o, int cx, int cy, int zoom, uint8_t c, int pen) {
    const int off = (pen - 1) / 2;
    for (int i = 0; i < o.stroke_count; i++) {
      const assets::Stroke& st = o.strokes[i];
      const assets::Point* p = o.points + st.first;
      int x0 = 0, y0 = 0;
      for (int k = 0; k < st.count + st.closed; k++) {
        const assets::Point& q = p[k < st.count ? k : 0];
        const int x1 = cx + ((q.x * zoom + 2048) >> 12), y1 = cy + ((q.y * zoom + 2048) >> 12);
        if (k && (x0 == x1 || y0 == y1)) {
          const int left = x0 < x1 ? x0 : x1, top = y0 < y1 ? y0 : y1;
          canvas.rect(left - off, top - off, x0 + x1 - 2 * left + pen, y0 + y1 - 2 * top + pen, c);
        } else if (k) {
          assets::draw_line(canvas, x0, y0, x1, y1, c, pen);
        }
        x0 = x1, y0 = y1;
      }
    }
  }

  // A row with everything up to a length, and the pen there.
  static void draw_row(Canvas& canvas, const assets::Outline& o, int x, int y, int zoom, int pen, uint8_t c, uint32_t length) {
    constexpr uint32_t PART = 32;
    const uint32_t tail = length > TRAILS * PART ? length - TRAILS * PART : 0;
    assets::draw(canvas, o, x, y, zoom, c, 0, tail, pen);
    for (uint32_t i = 0; i < TRAILS; i++) {
      const uint32_t from = tail + i * PART < length ? tail + i * PART : length, to = from + PART < length ? from + PART : length;
      assets::draw(canvas, o, x, y, zoom, uint8_t(c + 1 + i), from, to, pen + int(i) / 2);
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    const uint32_t t = ctx.t_ms % STEP_MS;
    const int number = int(ctx.t_ms / STEP_MS) % PATTERN_COUNT;
    plan(number);

    const float drawn = progress(t, 0, DRAW_MS), pull = ease_both(progress(t, DRAW_MS, PULL_MS));
    const uint32_t dark = FIXED_RGB[color::Dark], light = FIXED_RGB[color::Light];
    // As the last line is done, all of it lights up once.
    const float glow = t < DRAW_MS ? 0 : 1 - progress(t, DRAW_MS, 500);
    for (int row = 0; row < ROWS; row++) {
      const Pattern& p = PATTERNS[(number + row) % PATTERN_COUNT];
      const uint32_t ink = mix_rgb(FIXED_RGB[p.from], FIXED_RGB[p.to], iround(drawn * 256));
      pal.set(Line + row * SHADES, mix_rgb(ink, light, iround(glow * 180)));
      for (int i = 0; i < TRAILS; i++) pal.set(Line + row * SHADES + 1 + i, mix_rgb(ink, light, (i + 1) * 64));
    }
    pal.set(Gantry, mix_rgb(dark, FIXED_RGB[color::Forest], 170));

    const float scale = mix(CLOSE, FAR, pull);
    const int zoom = iround(scale * 256), pen = iround(mix(4, 3, pull));
    const float at = drawn * VIEWS;
    const int view = at < VIEWS ? int(at) : VIEWS - 1;
    const float eye = mix(s->views[view], s->views[view + 1], at - float(view)) * (1 - pull);
    const int cx = W / 2 - iround(eye * scale);
    const uint32_t since = t < DRAW_MS + PULL_MS / 2 ? 0 : t - DRAW_MS - PULL_MS / 2;
    const float slide = float(since) * 0.05f;

    canvas.fill(color::Dark);
    for (int row = ROWS - 1; row >= 0; row--) {
      const assets::Outline& o = *PATTERNS[(number + row) % PATTERN_COUNT].outline;
      const float apart = float(PATTERNS[number].outline->h + o.h) / 2 + 9;
      const int y = H / 2 + (row == 0 ? 0 : iround((row == 1 ? apart : -apart) * scale));
      const int x = cx + iround(row ? slide : -slide);
      const uint8_t c = uint8_t(Line + row * SHADES);
      if (t >= DRAW_MS) {
        // Now it goes on to both sides, and the rows slide apart.
        const int width = iround(float(o.w + 18) * scale);
        for (int copy = -1; copy <= 1; copy++) {
          const int mid = x + copy * width;
          if (mid + width / 2 > 0 && mid - width / 2 < W) draw_all(canvas, o, mid, y, zoom, c, pen);
        }
        continue;
      }
      const uint32_t length = uint32_t(drawn * float(o.length));
      float hx, hy;
      along(o, float(length), hx, hy);
      const int px = x + iround(hx * scale), py = y + iround(hy * scale);
      if (!row) canvas.rect(px - 1, 0, 3, H, Gantry), canvas.rect(0, py - 1, W, 3, Gantry);
      draw_row(canvas, o, x, y, zoom, pen, c, length);
      canvas.disc(px, py, 10, uint8_t(c + 2));
      canvas.disc(px, py, 6, color::White);
    }

    const float gone = progress(t, STEP_MS - FADE_MS, FADE_MS);
    if (gone > 0) {
      // Big pixels go out from left to right, in the order of a dither.
      constexpr int BLOCK = 10;
      for (int by = 0; by < H / BLOCK; by++) {
        for (int bx = 0; bx < W / BLOCK; bx++) {
          const int wait = BAYER4[by & 3][bx & 3] * 2 + bx;
          if (gone * 66 > float(wait)) canvas.rect(bx * BLOCK, by * BLOCK, BLOCK, BLOCK, color::Dark);
        }
      }
    }
  }
} lines;

}  // namespace

Effect& fx_lines = lines;
