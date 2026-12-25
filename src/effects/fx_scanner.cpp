// The citizen scanner: one model citizen after the other pops up, gets locked in brackets, scanned
// into coarse blocks, and scored. None of them fits, and they spring back into shape.
#include <cmath>
#include <cstring>
#include <initializer_list>

#include "assets/citizens.h"
#include "assets/fonts.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/ease.h"

namespace {

constexpr int GLOW = color::FirstFree, GLOWS = 32;  // from dark to half of the accent color
constexpr int SIZE = 200, BLOCK = 8;                // of a citizen, and of what the scan makes of it

enum Entrance : uint8_t { FromBelow, FromLeft, FromRight, FromAbove };

struct Subject {
  const assets::Citizen* citizen;
  uint8_t accent;
  uint8_t green;  // what the citizen has instead of green
  Entrance entrance;
  const char* id;
  const char* score;
  const char* verdict[2];
};
constexpr Subject SUBJECTS[] = {
    {&assets::BEP_200, color::Pink, color::Pink, FromBelow, "0xBE", "-255", {"TOO MANY", "OPINIONS"}},
    {&assets::BARBARA_200, color::Teal, color::Teal, FromLeft, "0x2A", "NaN", {"NOT MODELABLE", nullptr}},
    {&assets::BLAHAJ_200, color::Coral, color::Green, FromBelow, "0x5A", "????", {"SHARK", nullptr}},
    {&assets::MONA_200, color::Lavender, color::Lavender, FromRight, "0x40", "404", {"404 COMPLIANCE", "NOT FOUND"}},
    {&assets::LUCKY_CAT_200, color::Green, color::Green, FromBelow, "0x07", "+1UP", {"WAVES AT", "CAMERAS"}},
    {&assets::ADAM_200, color::Yellow, color::Green, FromLeft, "0x01", "3/4", {"DOES NOT", "FIT THE BOX"}},
    {&assets::BIG_CAT_200, color::Orange, color::Green, FromAbove, "0xCA", "9/9", {"IGNORED", "THE TEST"}},
    {&assets::BIP_200, color::Yellow, color::Green, FromRight, "0x0B", "3.3V", {"RUNS ON", "A POTATO"}},
};
constexpr int SUBJECT_COUNT = sizeof SUBJECTS / sizeof SUBJECTS[0];
constexpr int PER_ROUND = 4;

// The times of one citizen.
constexpr uint32_t ENTER_MS = 520, LOCK = 480, LOCK_MS = 340, SCAN = 880, SCAN_MS = 1150, ASIDE = 2060, ASIDE_MS = 380;
constexpr uint32_t ID = 2320, NUMBER = 2500, SCORE = 2640, COUNT = 2860, SETTLED = 3420, VERDICT = 3560, GLITCH_MS = 260;
constexpr uint32_t LEAVE = 5560, STEP_MS = 5960;

struct Scanner final : Effect {
  uint8_t round = 1;  // each one goes on with other citizens

  const char* name() const override { return "scanner"; }
  Group group() const override { return Group::Citizens; }
  uint32_t duration_ms() const override { return PER_ROUND * STEP_MS - (STEP_MS - LEAVE); }

  void start(FrameCtx&, Canvas&, Palette&) override { round = !round; }

  static uint32_t hash(uint32_t v) {
    v = (v ^ v >> 15) * 0x2C1B3C6Du;
    v = (v ^ v >> 12) * 0x297A2D39u;
    return v ^ v >> 15;
  }

  // Where the citizen is, from its place in the middle of the screen.
  static void place(const Subject& s, uint32_t t, float& x, float& y) {
    const float in = progress(t, 0, ENTER_MS), out = ease_in(progress(t, LEAVE, STEP_MS - LEAVE));
    x = y = 0;
    switch (s.entrance) {
      case FromBelow: y = 230 * (1 - ease_back(in)); break;
      case FromAbove: y = -230 * (1 - ease_back(in)); break;
      case FromLeft: x = -262 * (1 - ease_out(in)); break;
      case FromRight: x = 262 * (1 - ease_out(in)); break;
    }
    if (s.entrance == FromLeft || s.entrance == FromRight) y = -22 * fabsf(sinf(in * 3.14159f * 2)) * (1 - in * 0.5f);
    const float aside = ease_both(progress(t, ASIDE, ASIDE_MS));
    x -= 56 * aside, y -= 24 * aside;
    y += 236 * out;
    // The verdict makes it jump.
    if (t > VERDICT && t < VERDICT + 320) y -= 14 * sinf(float(t - VERDICT) / 320 * 3.14159f);
  }

  static void look(uint32_t t, int& x, int& y, int& lid) {
    struct Glance {
      uint16_t at;
      int8_t x, y;
    };
    static constexpr Glance GLANCES[] = {{0, 0, 0},      {500, -100, -30}, {680, 100, -30}, {840, 0, -100}, {2080, 100, -60},
                                         {3580, 40, 100}, {4300, 0, 0},     {4760, -100, 0}, {5060, 100, 0}, {5340, 0, 0}};
    static constexpr uint16_t BLINKS[] = {330, 2060, 3500, 4260, 4420, 5300};
    float fx = 0, fy = 0;
    for (const Glance& g : GLANCES) {
      const float k = ease_out(progress(t, g.at, 130));
      fx = mix(fx, g.x, k), fy = mix(fy, g.y, k);
    }
    // The eyes follow the line of the scan.
    if (t >= SCAN && t < ASIDE) fy = mix(-100, 100, progress(t, SCAN, SCAN_MS));
    x = iround(fx), y = iround(fy), lid = 0;
    for (const uint32_t at : BLINKS)
      if (t > at && t < at + 180) lid = iround((t < at + 70 ? progress(t, at, 70) : 1 - progress(t, at + 70, 110)) * 100);
  }

  // What the scan sees: blocks, and dots where nothing is.
  static void coarsen(Canvas& canvas, int x0, int y0, int height) {
    for (int by = 0; by < SIZE; by += BLOCK) {
      const int y = y0 + by;
      if (by + BLOCK > height || y < 0 || y + BLOCK > H) continue;
      uint8_t* row = canvas.px + y * W;
      for (int bx = 0; bx < SIZE; bx += BLOCK) {
        const int x = x0 + bx;
        if (x < 0 || x + BLOCK > W) continue;
        const uint8_t c = row[BLOCK / 2 * W + x + BLOCK / 2];
        const bool empty = c == color::Dark || c >= GLOW;
        for (int j = 0; j < BLOCK; j++) {
          uint8_t* p = row + j * W + x;
          if (!empty) {
            memset(p, j < BLOCK - 1 ? c : uint8_t(color::Dark), BLOCK - 1);
            p[BLOCK - 1] = color::Dark;
          } else if (c == color::Dark) {
            memset(p, color::Dark, BLOCK);
            if (j == 3 || j == 4) p[3] = p[4] = color::Forest;
          }
        }
      }
    }
  }

  // Shifts bands of rows sideways.
  static void glitch(Canvas& canvas, int y0, int y1, int most, uint32_t seed) {
    for (int y = y0; y < y1; y++) {
      const uint32_t h = hash(seed * 977 + uint32_t(y / 11));
      if (h & 3 && most < 30) continue;
      const int by = int((h >> 8) % uint32_t(2 * most + 1)) - most;
      uint8_t* row = canvas.px + y * W;
      if (by > 0) memmove(row + by, row, size_t(W - by));
      if (by < 0) memmove(row, row - by, size_t(W + by));
    }
  }

  static void bracket(Canvas& canvas, int x0, int y0, int x1, int y1, uint8_t c) {
    constexpr int LONG = 34, PEN = 6;
    for (const int x : {x0, x1 - LONG})
      for (const int y : {y0, y1 - PEN}) canvas.rect(x, y, LONG, PEN, c);
    for (const int x : {x0, x1 - PEN})
      for (const int y : {y0, y1 - LONG}) canvas.rect(x, y, PEN, LONG, c);
  }

  // A line that types itself, with a block as the cursor.
  static void type(Canvas& canvas, const Font& font, int x, int y, const char* text, uint32_t t, uint32_t from, uint8_t c) {
    if (t < from) return;
    char part[16];
    const size_t length = strlen(text), shown = size_t(t - from) / 28;
    const size_t n = shown < length ? shown : length;
    memcpy(part, text, n);
    part[n] = 0;
    x = canvas.text(x, y, font, part, c);
    if (shown < length) canvas.rect(x + 2, y + font.ascent - 18, 9, 18, c);
  }

  static void draw_verdict(Canvas& canvas, const Subject& s, uint32_t t) {
    if (t < VERDICT) return;
    const bool two = s.verdict[1];
    const Font& font = text_width(assets::JERSEY_60, s.verdict[0]) < 300 && !two ? assets::JERSEY_60 : assets::JERSEY_30;
    const bool large = &font == &assets::JERSEY_60;
    const int capitals = large ? 60 : 30, pitch = 37, height = large ? 82 : two ? 82 : 54;
    const int out = iround(ease_in(progress(t, LEAVE, 300)) * W);
    // It slams in from the front: too high at first.
    const float slam = progress(t, VERDICT, 130);
    const int h = iround(float(height) * mix(1.5f, 1, slam)), y = H - height / 2 - h / 2;
    canvas.rect(out, y - 4, W, h + 8, color::Dark);
    canvas.rect(out, y, W, h, slam < 1 ? uint8_t(color::Light) : s.accent);
    for (int i = 0; i < 1 + two; i++) {
      const int top = H - height + (height - capitals - (two ? pitch : 0)) / 2 + i * pitch;
      canvas.text(out + (W - text_width(font, s.verdict[i])) / 2, top - font.ascent + capitals, font, s.verdict[i], color::Dark);
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    const uint32_t step = ctx.t_ms / STEP_MS, t = ctx.t_ms % STEP_MS;
    const Subject& s = SUBJECTS[(round * PER_ROUND + step) % SUBJECT_COUNT];
    pal.gradient(GLOW, GLOW + GLOWS - 1, FIXED_RGB[color::Dark], mix_rgb(FIXED_RGB[color::Dark], FIXED_RGB[s.accent], 150));

    canvas.fill(color::Dark);
    float px, py;
    place(s, t, px, py);
    const assets::Image& body = s.citizen->body;
    const int box_x = (W - SIZE) / 2 + iround(px), box_y = (H - SIZE) / 2 + iround(py);
    const int x = box_x + (SIZE - body.w) / 2, y = box_y + SIZE - body.h;
    const float scan = progress(t, SCAN, SCAN_MS);
    const bool scanning = t >= SCAN && scan < 1;
    const int line = box_y - 8 + iround(scan * (SIZE + 16));

    // The ruler at both sides, and the light that the line leaves behind it.
    const int ruler = iround(ease_out(progress(t, LOCK, LOCK_MS)) * (1 - ease_in(progress(t, ASIDE - 200, 250))) * 24);
    if (ruler)
      for (int i = 0; i < 21; i++) {
        const int w = i % 5 ? ruler / 2 : ruler;
        const bool near = scanning && line >= 14 + i * 10 && line < 44 + i * 10;
        const uint8_t c = near ? s.accent : uint8_t(color::Forest);
        canvas.rect(0, 18 + i * 10, w, 3, c), canvas.rect(W - w, 18 + i * 10, w, 3, c);
      }
    if (scanning)
      for (int i = 1; i < 2 * GLOWS; i++) canvas.rect(box_x - 6, line - i, SIZE + 12, 1, uint8_t(GLOW + GLOWS - 1 - i / 2));

    int look_x, look_y, lid;
    look(t, look_x, look_y, lid);
    uint8_t colors[16];
    for (int i = 0; i < 16; i++) colors[i] = uint8_t(i);
    colors[color::Green] = s.green;
    assets::draw(canvas, *s.citizen, x, y, look_x, look_y, lid, s.green == color::Green ? nullptr : colors);

    if (t >= SCAN && t < VERDICT + 90) coarsen(canvas, box_x, box_y, t < VERDICT ? line - box_y : SIZE);
    if (scanning) canvas.rect(box_x - 14, line - 2, SIZE + 28, 5, color::Light);

    if (t >= LOCK) {
      const float shut = ease_out(progress(t, LOCK, LOCK_MS)), open = ease_in(progress(t, VERDICT, 300));
      const int gap = iround(mix(80, 6, shut) + open * 130);
      const bool flash = t >= LOCK + LOCK_MS && t < LOCK + LOCK_MS + 90;
      if (open < 1) bracket(canvas, box_x - gap, box_y - gap, box_x + SIZE + gap, box_y + SIZE + gap, flash ? uint8_t(color::Light) : s.accent);
    }
    if (t >= VERDICT && t < VERDICT + GLITCH_MS) {
      const int most = iround(30 * (1 - progress(t, VERDICT, GLITCH_MS)));
      glitch(canvas, 0, H, most, t / 45);
    }

    if (t < LEAVE) {
      constexpr int X = 214;
      type(canvas, assets::JERSEY_20, X, 4, "CITIZEN", t, ID, color::Light);
      type(canvas, assets::JERSEY_30, X, 26, s.id, t, NUMBER, s.accent);
      type(canvas, assets::JERSEY_20, X, 72, "SCORE", t, SCORE, color::Light);
      if (t >= COUNT) {
        char number[5] = {};
        for (int i = 0; i < 3; i++) number[i] = char('0' + hash(ctx.t_ms / 50 * 3 + uint32_t(i)) % 10);
        canvas.text(X, 94, assets::JERSEY_30, t < SETTLED ? number : s.score, s.accent);
      }
    }
    draw_verdict(canvas, s, t);
  }
} scanner;

}  // namespace

Effect& fx_scanner = scanner;
