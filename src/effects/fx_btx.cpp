// The BTX hack, on BTX, the online service of the Deutsche Bundespost. In the night from November
// 16th to 17th, 1984, the CCC had the Hamburger Sparkasse's account call the club's own donation page
// again and again, at 9.97 DM a call: 13,510 calls in 13 hours, 134,694.70 DM. The club gave it back.
// Facts and the quote: https://www.wauland.de/en/btx-hack-30-jahrestag/ and
// https://de.wikipedia.org/wiki/Btx-Hack. The board member of the bank said: "Die Post hat
// versichert, das Btx sicher ist - das war falsch." When it began isn't certain, so the clock counts
// the hours. (Other sources say 14 hours, and 134,634.88 DM.)
//
// Each page is drawn once and kept with four bits per pixel. Its characters then come in one by one,
// as over a slow line. After that, a frame only draws what has changed: at most the sky and the sum.
#include <cstdio>
#include <cstring>

#include "assets/fonts.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/ease.h"

namespace {

using assets::JERSEY_20;
using assets::JERSEY_30;
using assets::JERSEY_40;

constexpr int CHAR_W = 8, CHAR_H = 10, COLUMNS = W / CHAR_W, ROWS = H / CHAR_H, CELLS = COLUMNS * ROWS;

// The effect's own colors. In the kept page they are 10 to 13, which it doesn't use otherwise.
enum Ink : uint8_t { SkyHigh = color::FirstFree, SkyMiddle, SkyLow, Star };
constexpr int OWN = color::Sage;

constexpr int CALLS = 13510, CENTS = 997;
static_assert(CALLS * CENTS == 13469470, "the sum is known to the pfennig");
constexpr int HOURS = 13;

constexpr uint32_t COUNT_FROM = 7000, COUNT_MS = 12500;
struct PageTimes {
  uint32_t at;
  uint16_t speed;             // characters a second
  uint8_t pause_row;          // it waits before this row
  uint16_t pause_ms;
};
constexpr PageTimes PAGES[] = {{200, 330, ROWS, 0}, {4400, 420, ROWS, 0}, {22300, 190, 11, 700}};
constexpr int PAGE_COUNT = sizeof PAGES / sizeof PAGES[0];
constexpr uint32_t LENGTH = 29000;

// The telephone of the style guide's BTX box.
constexpr int PHONE_W = 35, PHONE_H = 21;
constexpr char PHONE[PHONE_H][PHONE_W + 1] = {
    ".......#####################.......",
    "....###########################....",
    "..###############################..",
    ".#################################.",
    "##########...............##########",
    "###########.............###########",
    "###########...#######...###########",
    "##########...#########...##########",
    ".######.....###########.....######.",
    "..####..###.###########.###..####..",
    "......#####.###########.#####......",
    "....#######.###########.#######....",
    "...########.###########.########...",
    "...########.###########.########...",
    "...########.###########.########...",
    "...#########.#########.#########...",
    "...##########.#######.##########...",
    "...###########.......###########...",
    "...#############################...",
    "...#############################...",
    "...#############################...",
};

// The sky over Hamburg, in blocks of 5 x 5 pixels.
constexpr int BLOCK = 5, SKY_TOP = 30, SKY_W = W / BLOCK, SKY_H = 18;
constexpr int MOON_SIZE = 7;
constexpr char MOON[MOON_SIZE][MOON_SIZE + 1] = {"..###..", ".#####.", "##.####", "#######", "####.##", ".#####.", "..###.."};
struct House {
  uint8_t x, w, h;
};
constexpr House HOUSES[] = {{0, 5, 5},  {5, 4, 7},  {9, 6, 4},  {20, 5, 5}, {25, 3, 7}, {28, 7, 6},
                            {41, 4, 5}, {45, 6, 7}, {51, 3, 4}, {54, 6, 6}, {60, 4, 8}};
// St. Michael's church, and the television tower.
constexpr int CHURCH_X = 15, TOWER_X = 35;
constexpr uint8_t CHURCH[] = {1, 1, 1, 3, 3, 3, 1, 3, 5, 5, 5, 5, 5};
constexpr uint8_t TOWER[] = {1, 1, 1, 1, 3, 5, 5, 1, 1, 3, 1, 1, 1, 1, 1, 3};

struct State {
  uint8_t page[W * H / 2];
  int which;            // the page that is kept, -1 for none
  int cell, shown;      // the character that comes next, and how many weren't blank
  int calls;            // on the screen, and so on
  int moon, windows;
};
static_assert(sizeof(State) <= ARENA_BYTES, "the state must fit the arena");

// Text by the top of its capitals.
int put(Canvas& canvas, const Font& font, int caps, int x, int y, const char* text, uint8_t c) {
  return canvas.text(x, y - font.ascent + caps, font, text, c);
}
void centered(Canvas& canvas, const Font& font, int caps, int y, const char* text, uint8_t c) {
  put(canvas, font, caps, (W - text_width(font, text)) / 2, y, text, c);
}
void right(Canvas& canvas, const Font& font, int caps, int y, const char* text, uint8_t c) {
  put(canvas, font, caps, W - 10 - text_width(font, text), y, text, c);
}

struct Btx final : Effect {
  State* s = nullptr;

  const char* name() const override { return "btx"; }
  Group group() const override { return Group::Text; }
  uint32_t duration_ms() const override { return LENGTH; }

  void start(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    s = ctx.arena.make<State>();
    s->which = -1;
    canvas.fill(color::Dark);
    dawn(0, pal);
  }

  // How many calls were made by then.
  static int calls(uint32_t t) {
    if (t < COUNT_FROM + 1900) return t < COUNT_FROM + 600 ? 1 : t < COUNT_FROM + 1100 ? 2 : t < COUNT_FROM + 1500 ? 3 : 4;
    const float k = progress(t, COUNT_FROM + 1900, COUNT_MS - 1900);
    return k >= 1 ? CALLS : 5 + int(float(CALLS - 5) * k * k * k);
  }

  // The night's colors: the morning comes in the last quarter.
  static void dawn(int n, Palette& pal) {
    const uint32_t dark = FIXED_RGB[color::Dark];
    const int k = n < CALLS * 5 / 8 ? 0 : (n - CALLS * 5 / 8) * 256 / (CALLS * 3 / 8);
    pal.set(SkyHigh, mix_rgb(mix_rgb(dark, FIXED_RGB[color::Lavender], 30), FIXED_RGB[color::Lavender], k * 5 / 8));
    pal.set(SkyMiddle, mix_rgb(mix_rgb(dark, FIXED_RGB[color::Lavender], 56), FIXED_RGB[color::Pink], k * 7 / 8));
    pal.set(SkyLow, mix_rgb(mix_rgb(dark, FIXED_RGB[color::Lavender], 84), FIXED_RGB[color::Orange], k));
    pal.set(Star, mix_rgb(FIXED_RGB[color::Light], mix_rgb(dark, FIXED_RGB[color::Lavender], 100), k));
  }

  static uint32_t noise(uint32_t v) {
    v *= 0x9E3779B1u;
    v ^= v >> 15;
    v *= 0x85EBCA77u;
    return v ^ v >> 13;
  }

  static void block(Canvas& canvas, int x, int y, int w, int h, uint8_t c) {
    if (y + h > SKY_H) h = SKY_H - y;
    canvas.rect(x * BLOCK, SKY_TOP + y * BLOCK, w * BLOCK, h * BLOCK, c);
  }

  // Where the moon stands, in blocks: it goes from left to right.
  static int moon(int n) { return 2 + n * SKY_W / CALLS; }
  static int windows(int n) { return n * 24 / CALLS; }

  static void draw_sky(Canvas& canvas, int moon_x, int hour) {
    static constexpr int MIDDLE = 7, LOW = 12;
    canvas.rect(0, SKY_TOP, W, MIDDLE * BLOCK, SkyHigh);
    canvas.rect(0, SKY_TOP + MIDDLE * BLOCK, W, (LOW - MIDDLE) * BLOCK, SkyMiddle);
    canvas.rect(0, SKY_TOP + LOW * BLOCK, W, (SKY_H - LOW) * BLOCK, SkyLow);
    // A row of every other block between two colors.
    for (int x = 0; x < SKY_W; x += 2) {
      block(canvas, x, MIDDLE, 1, 1, SkyHigh);
      block(canvas, x + 1, LOW, 1, 1, SkyMiddle);
    }
    for (uint32_t i = 0; i < 26; i++) {
      const uint32_t r = noise(i + 3);
      canvas.rect(int(r % W), SKY_TOP + int((r >> 12) % 60), 2, 2, Star);
    }
    const int away = moon_x + MOON_SIZE / 2 - SKY_W / 2, moon_y = 1 + away * away / 90;
    for (int y = 0; y < MOON_SIZE; y++)
      for (int x = 0; x < MOON_SIZE; x++)
        if (MOON[y][x] == '#') block(canvas, moon_x + x, moon_y + y, 1, 1, color::Yellow);

    auto tower = [&](int x, const uint8_t* widths, int h) {
      for (int y = 0; y < h; y++) block(canvas, x - widths[y] / 2, SKY_H - h + y, widths[y], 1, color::Black);
    };
    tower(CHURCH_X + 2, CHURCH, sizeof CHURCH);
    tower(TOWER_X + 2, TOWER, sizeof TOWER);
    for (const House& h : HOUSES) {
      block(canvas, h.x, SKY_H - h.h, h.w, h.h, color::Black);
      // The lights go out by and by, and some come on again in the morning.
      for (int y = SKY_H - h.h + 1; y < SKY_H - 1; y += 2) {
        for (int x = h.x + 1; x < h.x + h.w - 1; x += 2) {
          const int off = int(noise(uint32_t(y * 64 + x)) % 16);
          if (off > hour || off + 14 < hour) canvas.rect(x * BLOCK, SKY_TOP + y * BLOCK, BLOCK - 1, BLOCK - 1, color::Orange);
        }
      }
    }
  }

  // The sum with German points and commas. All digits are equally wide, so nothing jumps.
  static void draw_sum(Canvas& canvas, int n, uint8_t c) {
    constexpr int TOP = 130, CAPS = 40, RIGHT = 262;
    canvas.rect(0, TOP - 2, W, CAPS + 12, color::Dark);
    char digits[16];
    const int count = snprintf(digits, sizeof digits, "%03d", n * CENTS);
    int x = RIGHT;
    for (int i = 0; i < count; i++) {
      if (i == 2 || i == 5) put(canvas, JERSEY_40, CAPS, x -= 14, TOP, i == 2 ? "," : ".", c);
      const char one[2] = {digits[count - 1 - i], 0};
      x -= 28;
      put(canvas, JERSEY_40, CAPS, x + (28 - text_width(JERSEY_40, one)) / 2, TOP, one, c);
    }
    put(canvas, JERSEY_20, 20, RIGHT + 14, TOP + 20, "DM", c);
  }

  static void draw_count(Canvas& canvas, int n) {
    canvas.rect(0, 180, W, 22, color::Dark);
    char text[32];
    if (n >= 1000) snprintf(text, sizeof text, "%d %03d CALLS", n / 1000, n % 1000);
    else snprintf(text, sizeof text, "%d CALL%s", n, n == 1 ? "" : "S");
    put(canvas, JERSEY_20, 20, 10, 180, text, color::Teal);
    const int minutes = n == 1 ? 0 : int(int64_t(n) * HOURS * 60 / CALLS);
    snprintf(text, sizeof text, "%02d:%02d H", minutes / 60, minutes % 60);
    right(canvas, JERSEY_20, 20, 180, text, color::Lavender);
  }

  static void draw_page(Canvas& canvas, int which) {
    canvas.fill(color::Dark);
    if (which < 2) canvas.rect(0, 0, W, 30, color::Yellow);
    if (which == 0) {
      put(canvas, JERSEY_20, 20, 10, 5, "BTX", color::Black);
      right(canvas, JERSEY_20, 20, 5, "BUNDESPOST", color::Black);
      constexpr int DOT_W = 6, DOT_H = 5, X = (W - PHONE_W * DOT_W) / 2, Y = 44;
      for (int i = 0; i < 4; i++) canvas.frame(X - 18 + i, Y - 8 + i, PHONE_W * DOT_W + 36 - 2 * i, PHONE_H * DOT_H + 16 - 2 * i, color::Green);
      for (int y = 0; y < PHONE_H; y++)
        for (int x = 0; x < PHONE_W; x++)
          if (PHONE[y][x] == '#') canvas.rect(X + x * DOT_W, Y + y * DOT_H, DOT_W, DOT_H, color::Green);
      centered(canvas, JERSEY_30, 30, 170, "NOVEMBER 1984", color::Light);
      centered(canvas, JERSEY_20, 20, 212, "GERMANY GOES ONLINE", color::Pink);
    } else if (which == 1) {
      put(canvas, JERSEY_20, 20, 10, 5, "CCC DONATIONS", color::Black);
      right(canvas, JERSEY_20, 20, 5, "9,97 DM", color::Black);
      draw_sky(canvas, moon(1), windows(1));
      draw_sum(canvas, 1, color::Light);
      draw_count(canvas, 1);
      canvas.rect(0, 210, W, 30, color::Pink);
      centered(canvas, JERSEY_20, 20, 215, "PAID BY HASPA BANK", color::Black);
    } else {
      put(canvas, JERSEY_20, 20, 22, 20, "THE POST ASSURED US", color::Light);
      put(canvas, JERSEY_30, 30, 22, 55, "BTX WAS SAFE.", color::Green);
      canvas.rect(0, 110, W, 40, color::Pink);
      put(canvas, JERSEY_20, 20, 22, 120, "THAT WAS WRONG.", color::Black);
      put(canvas, JERSEY_20, 20, 22, 165, "- HASPA BANK, 1984", color::Yellow);
      put(canvas, JERSEY_20, 20, 22, 210, "CCC PAID IT ALL BACK", color::Teal);
    }
  }

  void keep(const Canvas& canvas) {
    auto four = [](uint8_t c) { return uint8_t(c < color::FirstFree ? c : c - color::FirstFree + OWN); };
    for (int i = 0; i < W * H / 2; i++) s->page[i] = uint8_t(four(canvas.px[2 * i]) << 4 | four(canvas.px[2 * i + 1]));
  }

  static uint8_t* corner(Canvas& canvas, int cell) { return canvas.px + cell / COLUMNS * CHAR_H * W + cell % COLUMNS * CHAR_W; }

  // Brings in one character, and says whether there was anything.
  bool show(Canvas& canvas, int cell) {
    const uint8_t* from = s->page + (cell / COLUMNS * CHAR_H * W + cell % COLUMNS * CHAR_W) / 2;
    uint8_t* to = corner(canvas, cell);
    uint8_t any = 0;
    for (int y = 0; y < CHAR_H; y++, from += W / 2, to += W) {
      for (int x = 0; x < CHAR_W / 2; x++) {
        const int a = from[x] >> 4, b = from[x] & 15;
        any |= from[x];
        to[2 * x] = uint8_t(a >= OWN && a < OWN + 4 ? a - OWN + color::FirstFree : a);
        to[2 * x + 1] = uint8_t(b >= OWN && b < OWN + 4 ? b - OWN + color::FirstFree : b);
      }
    }
    return any;
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    const uint32_t t = ctx.t_ms;
    int which = -1;
    while (which + 1 < PAGE_COUNT && t >= PAGES[which + 1].at) which++;
    if (which < 0) return;
    if (which != s->which) {
      s->which = which, s->cell = s->shown = 0;
      s->calls = 1, s->moon = moon(1), s->windows = windows(1);
      dawn(1, pal);
      draw_page(canvas, which);
      keep(canvas);
      canvas.fill(color::Dark);
    }

    if (s->cell < CELLS) {
      const PageTimes& p = PAGES[which];
      const auto due = [&](int cell) {
        const uint32_t since = t - p.at, wait = cell >= p.pause_row * COLUMNS ? p.pause_ms : 0;
        return since > wait ? int((since - wait) * p.speed / 1000) : 0;
      };
      while (s->cell < CELLS && s->shown <= due(s->cell)) s->shown += show(canvas, s->cell++);
      if (s->cell < CELLS) {
        uint8_t* cursor = corner(canvas, s->cell);
        for (int y = 0; y < CHAR_H; y++) memset(cursor + y * W, color::Light, CHAR_W);
      }
      return;
    }
    if (which != 1) return;

    const int n = calls(t);
    if (n == s->calls) return;
    s->calls = n;
    const int moon_x = moon(n), hour = windows(n);
    if (moon_x != s->moon || hour != s->windows) draw_sky(canvas, s->moon = moon_x, s->windows = hour);
    dawn(n, pal);
    draw_sum(canvas, n, n == CALLS ? color::Yellow : color::Light);
    draw_count(canvas, n);
  }
} btx;

}  // namespace

Effect& fx_btx = btx;
