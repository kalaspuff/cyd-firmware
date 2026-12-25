// Colored sand trickles down and piles up, and the layers turn out to be a picture with words, as in
// a bottle of sand art. Then somebody pulls the plug, all of it runs out, and one sees who it was.
// A grain is 2x2 pixels. While it piles up, a grain rolls downhill to where it stays, and takes the
// color that the picture has there. When it runs out, every grain falls by itself: straight down, or
// else to a side.
#include <cstring>

#include "assets/citizens.h"
#include "assets/fonts.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/ease.h"

namespace {

constexpr int GRAIN = 2, GW = W / GRAIN, GH = H / GRAIN;
constexpr int BASE = color::FirstFree, SHADES = 4;  // every color of sand in four shades
constexpr int LAYERS = 5, INK = LAYERS;             // the rainbow, and the words' dark sand
constexpr uint8_t COLORS[LAYERS] = {color::Pink, color::Orange, color::Yellow, color::Green, color::Teal};

constexpr uint32_t FULL_MS = 11500;   // all of it has been poured
constexpr uint32_t PLUG_MS = 14500;   // the plug is pulled
constexpr uint32_t WIDE_MS = 5200;    // and until the whole floor has given way
constexpr uint32_t GONE_MS = 21000;   // the last grain is gone by then
constexpr uint32_t END_MS = 24500;
constexpr int TOP = 5;                // how high it is piled up, in rows from the top
constexpr int STEP_MS = 10;           // between two moves of the sand that runs out

constexpr int FALLING = 640;
struct Grain {
  int16_t y;  // eighths of a row
  uint8_t x, speed, color;
};

struct State {
  uint8_t cells[GH][GW];  // the palette index of the sand there, or 0
  uint8_t culprit[200][86];  // two pixels to a byte
  uint8_t height[GW];
  Grain falling[FALLING];
  int falling_count, poured;
  uint32_t moved_ms;
};
static_assert(sizeof(State) <= ARENA_BYTES, "the state must fit the arena");

constexpr const char* WORDS[] = {"ALL", "CREATURES", "WELCOME"};
constexpr int WORD_TOP = 15, WORD_LINE = 33;  // rows

struct Sand final : Effect {
  State* s = nullptr;

  const char* name() const override { return "sand"; }
  Group group() const override { return Group::Text; }
  bool races_beam() const override { return true; }
  uint32_t duration_ms() const override { return END_MS; }

  static constexpr const assets::Citizen& CULPRIT = assets::BEP_200;
  static constexpr int LEFT = 76, HEAD = H - 200;

  void start(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    s = ctx.arena.make<State>();
    const uint32_t dark = FIXED_RGB[color::Dark], light = FIXED_RGB[color::Light];
    for (int l = 0; l < LAYERS; l++) {
      const uint32_t c = FIXED_RGB[COLORS[l]];
      pal.set(BASE + l * SHADES, c), pal.set(BASE + l * SHADES + 1, mix_rgb(c, dark, 28));
      pal.set(BASE + l * SHADES + 2, mix_rgb(c, light, 45)), pal.set(BASE + l * SHADES + 3, mix_rgb(c, dark, 60));
    }
    for (int i = 0; i < SHADES; i++) pal.set(BASE + INK * SHADES + i, mix_rgb(dark, FIXED_RGB[color::Brown], 20 + i * 22));

    // Who it was, with the eyes on the plug.
    canvas.fill(color::Dark);
    assets::draw(canvas, CULPRIT, LEFT, HEAD, 0, 60);
    for (int y = 0; y < 200; y++)
      for (int x = 0; x < 170; x++) s->culprit[y][x / 2] |= uint8_t((canvas.px[(HEAD + y) * W + LEFT + x] & 15) << (x & 1 ? 0 : 4));
    canvas.fill(color::Dark);
  }

  // The color that the picture has at a grain's place.
  static uint8_t picture(int x, int y, uint32_t random) {
    const Font& font = assets::JERSEY_20;
    int layer = (y + (sin16(uint32_t(x) * 700) * 3 >> 15)) * LAYERS / GH;
    layer = layer < 0 ? 0 : layer >= LAYERS ? LAYERS - 1 : layer;
    const int line = (y - WORD_TOP) / WORD_LINE;
    if (y >= WORD_TOP && line < 3) {
      int pen = (GW - text_width(font, WORDS[line])) / 2 + 1;
      for (const char* c = WORDS[line]; *c; c++) {
        const Glyph& g = *font.find(uint8_t(*c));
        const int gx = x - pen - g.dx, gy = y - WORD_TOP - line * WORD_LINE + font.ascent - 20 - g.dy;
        if (gx >= 0 && gx < g.w && gy >= 0 && gy < g.h && font.bits[g.offset + uint32_t(gy * ((g.w + 7) / 8) + gx / 8)] & 0x80 >> gx % 8) layer = INK;
        pen += g.advance;
      }
    }
    return uint8_t(BASE + layer * SHADES + (random & 3));
  }

  void land(FrameCtx& ctx, int x) {
    // It rolls down where it's steep.
    for (;;) {
      const int here = s->height[x], left = x ? s->height[x - 1] : 255, right = x < GW - 1 ? s->height[x + 1] : 255;
      if (left < here - 1 && (left < right || (left == right && ctx.rng.next() & 1))) x--;
      else if (right < here - 1) x++;
      else break;
    }
    // Where it's full, it goes to the nearest place that isn't.
    for (int d = 0; s->height[x] >= GH - TOP; d++) {
      if (d == GW) return;
      if (x - d >= 0 && s->height[x - d] < GH - TOP) x -= d;
      else if (x + d < GW && s->height[x + d] < GH - TOP) x += d;
    }
    const int y = GH - 1 - s->height[x]++;
    s->cells[y][x] = picture(x, y, ctx.rng.next());
  }

  void pour(FrameCtx& ctx) {
    const uint32_t t = ctx.t_ms;
    // Two spouts go from side to side.
    const int target = int(float(GW * (GH - TOP)) * progress(t, 200, FULL_MS - 1300));
    while (s->poured < target && s->falling_count < FALLING) {
      const int spout = s->poured++ & 1;
      const int way = int((t / 14 + uint32_t(spout) * 130) % (2 * GW));
      int x = (way < GW ? way : 2 * GW - 1 - way) + ctx.rng.range(-4, 4) + ctx.rng.range(-4, 4);
      x = x < 0 ? 0 : x >= GW ? GW - 1 : x;
      const int y = GH - 1 - s->height[x];
      s->falling[s->falling_count++] = {int16_t(-int(ctx.rng.below(64))), uint8_t(x), uint8_t(20 + ctx.rng.below(12)), picture(x, y < 0 ? 0 : y, ctx.rng.next())};
    }
    int kept = 0;
    for (int i = 0; i < s->falling_count; i++) {
      Grain g = s->falling[i];
      g.y = int16_t(g.y + int(g.speed) * int(ctx.dt_ms) / 16);
      if (g.speed < 80) g.speed = uint8_t(g.speed + ctx.dt_ms / 8);
      if (g.y / 8 >= GH - 1 - s->height[g.x]) land(ctx, g.x);
      else s->falling[kept++] = g;
    }
    s->falling_count = kept;
  }

  // Every grain falls by a row, where it can.
  void run_out(FrameCtx& ctx, int hole) {
    uint32_t random = ctx.rng.next();
    uint8_t* floor = s->cells[GH - 1];
    memset(floor + GW / 2 - hole, 0, size_t(2 * hole));
    for (int y = GH - 2; y >= 0; y--) {
      uint8_t* row = s->cells[y];
      uint8_t* below = row + GW;
      random = random * 1664525 + 1013904223;
      const int way = random >> 31 ? 1 : -1;
      for (int i = 0; i < GW; i++) {
        const int x = way > 0 ? i : GW - 1 - i;
        if (!row[x]) continue;
        if (!below[x]) below[x] = row[x], row[x] = 0;
        else if (x - way >= 0 && x - way < GW && !below[x - way] && !row[x - way]) below[x - way] = row[x], row[x] = 0;
        else if (x + way >= 0 && x + way < GW && !below[x + way] && !row[x + way]) below[x + way] = row[x], row[x] = 0;
      }
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms;
    if (t < PLUG_MS) {
      pour(ctx);
      s->moved_ms = t;
    } else {
      const float k = progress(t, PLUG_MS, WIDE_MS);
      const int hole = 6 + int(float(GW / 2 - 6) * k * (0.35f + 0.65f * k));
      for (int i = 0; i < 12 && s->moved_ms + STEP_MS <= t; i++, s->moved_ms += STEP_MS) run_out(ctx, hole);
    }

    const bool seen = t >= PLUG_MS;
    for (int gy = 0; gy < GH; gy++) {
      const uint8_t* cells = s->cells[gy];
      canvas.row(gy * GRAIN + 1);
      uint8_t* row = canvas.px + gy * GRAIN * W;
      for (int x = 0; x < GW; x++) row[2 * x] = row[2 * x + 1] = cells[x];
      memcpy(row + W, row, W);
      if (!seen || gy * GRAIN < HEAD) continue;
      for (int line = 0; line < GRAIN; line++, row += W) {
        const uint8_t* who = s->culprit[gy * GRAIN + line - HEAD];
        for (int x = LEFT / 2; x < LEFT / 2 + 85; x++, who++)
          if (!cells[x]) row[2 * x] = *who >> 4, row[2 * x + 1] = *who & 15;
      }
    }
    for (int i = 0; i < s->falling_count && !seen; i++) {
      const Grain& g = s->falling[i];
      canvas.rect(g.x * GRAIN, g.y / 8 * GRAIN, GRAIN, GRAIN, g.color);
    }
    if (t < GONE_MS) return;
    // Who, me?
    const uint32_t in = t - GONE_MS;
    const int side = in < 400 ? 0 : in < 1100 ? -100 : in < 1900 ? 100 : 0, blink = in > 2300 && in < 2450 ? 100 : 0;
    assets::draw_eyes(canvas, CULPRIT, LEFT, HEAD, side, in < 1900 ? 40 : 0, blink);
  }
} sand;

}  // namespace

Effect& fx_sand = sand;
