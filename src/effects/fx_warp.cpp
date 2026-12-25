// A flight through the stars that speeds up until they are streaks. Forty years of congress come
// towards the viewer and past them.
// Per frame, every star becomes a line from where it is to where it was a moment ago. The screen is
// drawn in bands of 16 rows behind the beam: each line goes on where the band before it stopped.
// What flies past is a picture with a bit per pixel, which is looked up with one addition per pixel.
#include <cstring>

#include "assets/fonts.h"
#include "assets/icons.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/ease.h"

namespace {

struct Thing {
  const char* text;  // lines end at a newline
  const assets::Bitmap* icon;
  uint8_t color;
  uint16_t stay_ms;  // near the viewer
};
// The congress moved four times: 1C3 to 14C3 were in Hamburg, 15C3 to 28C3 in Berlin, 29C3 to 33C3
// in Hamburg, 34C3 to 36C3 in Leipzig, and the ones since in Hamburg.
constexpr Thing THINGS[] = {
    {"40", nullptr, color::Light, 450},
    {"YEARS\nOF", nullptr, color::Light, 450},
    {"CONGRESS", nullptr, color::Light, 700},
    {nullptr, &assets::CHAOSKNOTEN_200, color::Green, 450},
    {"1C3\nHAMBURG", nullptr, color::Teal, 600},
    {"15C3\nBERLIN", nullptr, color::Pink, 600},
    {nullptr, &assets::MATE_200, color::Yellow, 350},
    {"34C3\nLEIPZIG", nullptr, color::Orange, 600},
    {nullptr, &assets::PHONE_132, color::Coral, 350},
    {"40C3\nHAMBURG", nullptr, color::Green, 700},
    {"40 YEARS\nOF\nCONGRESS", nullptr, color::Light, 2600},
};
constexpr int THING_COUNT = sizeof THINGS / sizeof THINGS[0];
constexpr uint32_t FIRST_MS = 1500, COME_MS = 520, PASS_MS = 480;

constexpr int STARS = 420;
constexpr int BAND = 16;
constexpr int SHADES = 24;  // of a streak, from its tail to its head
constexpr int CALM = color::FirstFree, FAST = CALM + SHADES, INK = FAST + SHADES;  // the thing's color, which fades
constexpr float DEEP = 4;   // how far away the stars begin

constexpr int TEXT_W = 128, TEXT_H = 48;

struct Star {
  float x, y, z;
};

// The part of a star's line that is still to draw, from top to bottom.
struct Streak {
  int32_t x, y, dx, dy;  // 16.16
  int16_t left;          // pixels
  uint8_t ramp, wide;
  int32_t shade, fade;   // 16.16
};

struct State {
  Star stars[STARS];
  Streak streaks[STARS];
  int count;
  int thing;  // whose text is in bits
  uint8_t bits[TEXT_H * TEXT_W / 8];
  assets::Bitmap text;
};
static_assert(sizeof(State) <= ARENA_BYTES, "the state must fit the arena");

struct Warp final : Effect {
  State* s = nullptr;

  const char* name() const override { return "warp"; }
  Group group() const override { return Group::Flight; }
  bool races_beam() const override { return true; }
  static uint32_t length(const Thing& thing) { return COME_MS + thing.stay_ms + PASS_MS; }
  uint32_t duration_ms() const override {
    uint32_t t = FIRST_MS + 500;
    for (const Thing& thing : THINGS) t += length(thing);
    return t;
  }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    s->thing = -1;
    for (Star& star : s->stars) {
      star.x = float(ctx.rng.range(-3000, 3000)) / 1000, star.y = float(ctx.rng.range(-2400, 2400)) / 1000;
      star.z = float(ctx.rng.range(1, 4000)) / 1000;
    }
    const uint32_t dark = FIXED_RGB[color::Dark], light = FIXED_RGB[color::Light];
    const uint32_t teal = FIXED_RGB[color::Teal], lavender = FIXED_RGB[color::Lavender];
    pal.gradient(CALM, CALM + SHADES - 1, mix_rgb(dark, light, 20), light);
    pal.gradient(FAST, FAST + SHADES * 2 / 3, mix_rgb(dark, teal, 40), mix_rgb(teal, lavender, 60));
    pal.gradient(FAST + SHADES * 2 / 3, FAST + SHADES - 1, mix_rgb(teal, lavender, 60), light);
  }

  // How fast it goes, in depths a second: slow at first, then faster until the last thing comes.
  float speed(uint32_t t) const {
    const uint32_t end = duration_ms() - 500 - length(THINGS[THING_COUNT - 1]);
    const float up = ease_both(progress(t, 1000, 7000)), down = ease_both(progress(t, end - 700, 1400));
    // And away it goes.
    const float off = ease_in(progress(t, duration_ms() - 500 - PASS_MS, PASS_MS + 300));
    return 0.45f + 4.6f * up * (1 - down * 0.9f) + 4 * off;
  }

  void add_streak(float x0, float y0, float x1, float y1, float bright, int ramp) {
    const int wide = bright > 19 ? 3 : bright > 13 ? 2 : 1;
    const float dim = ramp == CALM ? 0.6f : 0.15f;  // its tail
    // Cuts the line off at the edges.
    float from = 0, to = 1;
    const float dx = x1 - x0, dy = y1 - y0;
    auto cut = [&](float d, float room) {  // keeps where d * k <= room
      if (d > 0) to = room / d < to ? room / d : to;
      else if (d < 0) from = room / d > from ? room / d : from;
      else if (room < 0) from = 2;
    };
    cut(-dx, x0), cut(dx, float(W - wide) - x0), cut(-dy, y0), cut(dy, H - 1 - y0);
    if (from >= to) return;
    float ax = x0 + dx * from, ay = y0 + dy * from, bx = x0 + dx * to, by = y0 + dy * to;
    float a = (dim + (1 - dim) * from) * bright, b = (dim + (1 - dim) * to) * bright;
    if (ay > by) {
      float swap = ax;
      ax = bx, bx = swap;
      swap = ay, ay = by, by = swap;
      swap = a, a = b, b = swap;
    }
    // Near ones are dots at least as high as they are wide.
    if (by < ay + float(wide - 1)) by = ay + float(wide - 1) < H - 1 ? ay + float(wide - 1) : H - 1;
    const float across = bx > ax ? bx - ax : ax - bx, down = by - ay;
    const int n = 1 + int(across > down ? across : down);
    const float each = 65536.0f / float(n);
    s->streaks[s->count++] = {int32_t(ax * 65536), int32_t(ay * 65536), int32_t((bx - ax) * each), int32_t((by - ay) * each), int16_t(n),
                              uint8_t(ramp), uint8_t(wide), int32_t(a * 65536), int32_t((b - a) * each)};
  }

  void move_stars(FrameCtx& ctx, float cx, float cy) {
    const float v = speed(ctx.t_ms), step = v * float(ctx.dt_ms) / 1000, tail = 0.012f + v * v * 0.034f;
    s->count = 0;
    for (int i = 0; i < STARS; i++) {
      Star& star = s->stars[i];
      star.z -= step;
      while (star.z < 0.05f) star.z += DEEP;
      const float near = 150 / star.z, far = 150 / (star.z + tail);
      const float bright = float(SHADES - 1) * (1 - star.z / DEEP * 0.8f);
      const float x = star.x * near, y = star.y * near;
      if (x < -900 || x > 900 || y < -900 || y > 900) continue;
      add_streak(cx + star.x * far, cy + star.y * far, cx + x, cy + y, bright, v > 1.4f && i % 3 ? FAST : CALM);
    }
  }

  // Writes a text into bits, its lines centered. Letters are one bit per pixel of the font's drawing.
  void set_text(const char* c) {
    const Font& font = assets::JERSEY_10;
    memset(s->bits, 0, sizeof s->bits);
    int width = 0, y = 0;
    for (const char* line = c;; line = strchr(line, '\n') + 1) {
      int w = 0;
      for (const char* p = line; *p && *p != '\n'; p++) w += font.find(uint8_t(*p))->advance;
      if (w > width) width = w;
      if (!strchr(line, '\n')) break;
    }
    if (width > TEXT_W) width = TEXT_W;
    constexpr int LINE = 13, TOP = 3;
    for (; *c; y += LINE) {
      int w = 0;
      for (const char* p = c; *p && *p != '\n'; p++) w += font.find(uint8_t(*p))->advance;
      int pen = (width - w + 1) / 2;
      for (; *c && *c != '\n'; c++) {
        const Glyph& g = *font.find(uint8_t(*c));
        for (int gy = 0; gy < g.h; gy++) {
          const int row = y + g.dy - TOP + gy;
          for (int gx = 0; gx < g.w; gx++) {
            const int x = pen + g.dx + gx;
            if (unsigned(row) < TEXT_H && unsigned(x) < TEXT_W && font.bits[g.offset + uint32_t(gy * ((g.w + 7) / 8) + gx / 8)] & 0x80 >> gx % 8)
              s->bits[row * (TEXT_W / 8) + x / 8] |= uint8_t(0x80 >> x % 8);
          }
        }
        pen += g.advance;
      }
      if (*c) c++;
    }
    s->text = {uint16_t(width), uint16_t(y - 3), s->bits};
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    const uint32_t t = ctx.t_ms;
    const float cx = W / 2 + float(sin16(t * 9)) / 32768 * 26, cy = H / 2 + float(sin16(t * 13)) / 32768 * 16;
    move_stars(ctx, cx, cy);

    // What flies past now, and how large it is.
    const assets::Bitmap* picture = nullptr;
    int stride = 0, left = 0, top = 0, right = 0, bottom = 0, step_u = 0, step_v = 0;
    uint32_t since = t - FIRST_MS;
    for (int i = 0; t >= FIRST_MS && i < THING_COUNT; since -= length(THINGS[i++])) {
      const Thing& thing = THINGS[i];
      if (since >= length(thing)) continue;
      if (thing.text && s->thing != i) set_text(thing.text);
      s->thing = i;
      picture = thing.text ? &s->text : thing.icon;
      stride = thing.text ? TEXT_W / 8 : (picture->w + 7) / 8;
      const float come = progress(since, 0, COME_MS), stay = progress(since, COME_MS, thing.stay_ms);
      const float pass = progress(since, COME_MS + thing.stay_ms, PASS_MS);
      const float size = come < 1 ? 0.03f + 0.87f * ease_in(come) : pass > 0 ? 1 + 7 * pass * pass : 0.9f + 0.1f * stay;
      // The letters are half as high again as they are wide.
      const float tall = thing.text ? 1.5f : 1;
      float fit = 300.0f / float(picture->w);
      const float high = 196.0f / (float(picture->h) * tall);
      if (high < fit) fit = high;
      if (thing.text && fit > 11) fit = 11;
      const float sx = fit * size, sy = sx * tall;
      const float w = float(picture->w) * sx, h = float(picture->h) * sy;
      // It comes from where the stars come from, and stays in the middle.
      const float mx = mix(cx, W / 2, ease_out(come)), my = mix(cy, H / 2, ease_out(come));
      left = iround(mx - w / 2), top = iround(my - h / 2), right = iround(mx + w / 2), bottom = iround(my + h / 2);
      step_u = int(65536 / sx), step_v = int(65536 / sy);
      const float shown = pass > 0 ? 1 - pass : 0.25f + 0.75f * come;
      pal.set(INK, mix_rgb(FIXED_RGB[color::Dark], FIXED_RGB[thing.color], int(256 * shown)));
      break;
    }

    for (int y0 = 0; y0 < H; y0 += BAND) {
      canvas.row(y0 + BAND - 1);
      uint8_t* band = canvas.px + y0 * W;
      memset(band, color::Dark, size_t(W * BAND));
      const int32_t end = (y0 + BAND) << 16;
      for (int i = 0; i < s->count; i++) {
        Streak& k = s->streaks[i];
        while (k.left > 0 && k.y < end) {
          uint8_t* p = canvas.px + (k.y >> 16) * W + (k.x >> 16);
          p[0] = uint8_t(k.ramp + (k.shade >> 16));
          if (k.wide > 1) p[1] = p[0], p[k.wide - 1] = p[0];
          k.x += k.dx, k.y += k.dy, k.shade += k.fade, k.left--;
        }
      }
      if (!picture || top >= y0 + BAND || bottom <= y0) continue;
      const int x0 = left < 0 ? 0 : left, x1 = right > W ? W : right;
      for (int y = top > y0 ? top : y0; y < y0 + BAND && y < bottom; y++) {
        const uint32_t v = uint32_t((y - top) * step_v) >> 16;
        if (v >= picture->h) break;
        const uint8_t* bits = picture->bits + v * uint32_t(stride);
        uint32_t u = uint32_t((x0 - left) * step_u);
        const uint32_t most = uint32_t(picture->w) << 16;
        for (uint8_t *p = canvas.px + y * W + x0, *stop = canvas.px + y * W + x1; p < stop && u < most; p++, u += uint32_t(step_u))
          if (bits[u >> 19] & 0x80 >> (u >> 16 & 7)) *p = INK;
      }
    }
  }
} warp;

}  // namespace

Effect& fx_warp = warp;
