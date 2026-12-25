// Blinkenlights: a dark house front at night, whose windows are the pixels, as the CCC did with the
// Haus des Lehrers in Berlin in 2001.
// The house is drawn once. Every window has a color of its own in the palette, so the show costs
// next to nothing: only the street is drawn again.
#include <cmath>
#include <cstring>

#include "core/effect.h"
#include "core/sine.h"
#include "effects/ease.h"

namespace {

constexpr int COLUMNS = 18, FLOORS = 10, WINDOWS = COLUMNS * FLOORS;
constexpr int PITCH_X = 16, PITCH_Y = 19, LEFT = (W - COLUMNS * PITCH_X) / 2, TOP = 22, STREET = TOP + FLOORS * PITCH_Y + 4;
enum Ink : int { Window = 16, Puddle = Window + WINDOWS, Wall = Puddle + COLUMNS, Ledge, Sky, Road, Lamp };

constexpr uint32_t NIGHT = 0x08140C, OFF = 0x0C2416;

struct State {
  uint8_t rgb[WINDOWS][3];  // what each window shows now: lamps need a moment
  uint8_t show[FLOORS][COLUMNS];  // the fixed color that each should have, 0 for off
  };

// Pictures: one character is one window, and a space is dark.
struct Picture {
  const char* rows[FLOORS];
};
constexpr Picture HEART = {{" ###   ### ", "##### #####", "###########", "###########", " ######### ", "  #######  ", "   #####   ", "    ###    ", "     #     "}};
constexpr Picture SMALL_HEART = {{"", " ##  ## ", "########", "########", " ###### ", "  ####  ", "   ##   "}};
constexpr Picture INVADER[2] = {
    {{"  #     #  ", "   #   #   ", "  #######  ", " ## ### ## ", "###########", "# ####### #", "# #     # #", "   ## ##   "}},
    {{"  #     #  ", "#  #   #  #", "# ####### #", "### ### ###", "###########", " ######### ", "  #     #  ", " #       # "}}};
constexpr Picture CAT = {{" #         # ", " ##       ## ", " ########### ", " ########### ", "###oo###oo###", " ##<>###<>## ", "######p######", " ###p#p#p### ", "  #########  "}};
constexpr Picture CAT_BLINKS = {{" #         # ", " ##       ## ", " ########### ", " ########### ", "#############", " ##oo###oo## ", "######p######", " ###p#p#p### ", "  #########  "}};
constexpr Picture ROCKET = {{"  #  ", "  #  ", " ### ", "# # #", "  #  ", " # # ", "#   #"}};
constexpr Picture DIGITS[4] = {{{"# #", "# #", "# #", "# #", "###", "  #", "  #", "  #"}},
                               {{"###", "# #", "# #", "# #", "# #", "# #", "# #", "###"}},
                               {{"###", "#  ", "#  ", "#  ", "#  ", "#  ", "#  ", "###"}},
                               {{"###", "  #", "  #", "###", "  #", "  #", "  #", "###"}}};

constexpr uint32_t HEART_AT = 900, INVADER_AT = 4200, CAT_AT = 8400, NAME_AT = 11400, PONG_AT = 15000, ROCKET_AT = 20200, HOME_AT = 22400;
constexpr uint32_t LENGTH = 24000;

uint32_t hash(uint32_t v) {
  v = (v ^ v >> 15) * 0x2C1B3C6Du;
  v = (v ^ v >> 12) * 0x297A2D39u;
  return v ^ v >> 15;
}

struct Blinkenlights final : Effect {
  State* s = nullptr;

  const char* name() const override { return "blinkenlights"; }
  uint32_t duration_ms() const override { return LENGTH; }

  void start(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    s = ctx.arena.make<State>();
    pal.set(Wall, NIGHT);
    pal.set(Ledge, mix_rgb(NIGHT, FIXED_RGB[color::Forest], 110));
    pal.set(Sky, FIXED_RGB[color::Dark]);
    pal.set(Road, 0x060D08);
    canvas.fill(Sky);
    for (int i = 0; i < 34; i++) {
      const int x = int(ctx.rng.below(W)), y = int(ctx.rng.below(TOP - 6));
      canvas.rect(x, y, 1 + i % 5 / 4, 1 + i % 5 / 4, i % 3 ? color::Sage : color::Light);
    }
    // The roof, with the antenna.
    canvas.rect(LEFT + 176, TOP - 14, 60, 10, Wall);
    canvas.rect(LEFT + 216, 3, 2, TOP - 14, Ledge);
    canvas.rect(LEFT - 6, TOP - 5, COLUMNS * PITCH_X + 12, STREET - TOP + 5, Wall);
    canvas.rect(LEFT - 8, TOP - 7, COLUMNS * PITCH_X + 16, 3, Ledge);
    for (int y = 0; y < FLOORS; y++) {
      for (int x = 0; x < COLUMNS; x++) canvas.rect(LEFT + x * PITCH_X + 1, TOP + y * PITCH_Y, PITCH_X - 3, PITCH_Y - 4, uint8_t(Window + y * COLUMNS + x));
      canvas.rect(LEFT - 6, TOP + y * PITCH_Y + PITCH_Y - 2, COLUMNS * PITCH_X + 12, 1, Ledge);
    }
    for (int i = 0; i < WINDOWS; i++)
      for (int k = 0; k < 3; k++) s->rgb[i][k] = uint8_t(OFF >> (16 - 8 * k));
  }

  void put(int x, int y, uint8_t c) {
    if (unsigned(x) < unsigned(COLUMNS) && unsigned(y) < unsigned(FLOORS)) s->show[y][x] = c;
  }

  // A cat's pupils are the windows < or >, as it looks to the left or to the right.
  void draw(const Picture& p, int x0, int y0, uint8_t c, char pupil = 0) {
    for (int y = 0; y < FLOORS && p.rows[y]; y++)
      for (int x = 0; p.rows[y][x]; x++)
        if (const char k = p.rows[y][x]; k != ' ' && k != pupil)
          put(x0 + x, y0 + y, k == 'o' || k == '<' || k == '>' ? uint8_t(color::Light) : k == 'p' ? uint8_t(color::Pink) : c);
  }

  // The people who are still awake.
  void at_home(uint32_t t) {
    for (uint32_t i = 0; i < WINDOWS; i++) {
      const uint32_t h = hash(i + 7);
      if (h % 100 < 46 && t >= (h >> 8) % 500) put(int(i) % COLUMNS, int(i) / COLUMNS, h >> 20 & 3 ? color::Yellow : color::Orange);
    }
  }

  // A triangle wave: from 0 to `far` and back.
  static int bounce(int v, int far) {
    v %= 2 * far;
    return v < far ? v : 2 * far - v;
  }

  void pong(uint32_t t) {
    constexpr uint32_t STEP = 85, LOST = 46;  // the ball moves a window at a time
    const uint32_t steps = t / STEP;
    const int k = int(steps < LOST ? steps : LOST);
    const int x = 1 + bounce(k + 8, COLUMNS - 3), y = bounce(k + 2, FLOORS - 1);
    // Each player goes for where the ball will be, as it comes closer.
    const bool to_right = (k + 8) % (2 * (COLUMNS - 3)) < COLUMNS - 3;
    const int left = to_right ? COLUMNS - 3 - x + 1 : x - 1, meets = bounce(k + 2 + left, FLOORS - 1);
    const int idle = 4 + sin16(t * 40) / 16384;
    const int near = left < 9 ? 9 - left : 0;
    const int moves = meets > idle ? (meets - idle < near ? meets : idle + near) : (idle - meets < near ? meets : idle - near);
    int players[2] = {to_right ? idle : moves, to_right ? moves : idle};
    if (steps >= LOST - 6) players[to_right] = players[to_right] > 4 ? 2 : 7;  // too late this time
    for (int i = 0; i < 2; i++)
      for (int d = -1; d <= 1; d++) put(i ? COLUMNS - 1 : 0, players[i] + d, i ? color::Pink : color::Teal);
    for (int d = 1; d < FLOORS; d += 2) put(COLUMNS / 2, d, color::Forest);
    if (steps < LOST) {
      put(x, y, color::Light);
    } else {
      // The point goes to the other side: its color fills the house, column by column.
      const int won = int(steps - LOST);
      for (int c = 0; c < won * 2 && c < COLUMNS; c++)
        for (int f = 0; f < FLOORS; f++)
          if ((f + c) & 1) put(to_right ? c : COLUMNS - 1 - c, f, to_right ? color::Teal : color::Pink);
    }
  }

  void direct(uint32_t t) {
    memset(s->show, 0, sizeof s->show);
    if (t < HEART_AT - 250) {
      at_home(t + 500);
    } else if (t < HEART_AT) {
    } else if (t < INVADER_AT - 150) {
      const uint32_t beat = (t - HEART_AT) % 820;
      if (beat < 400) draw(HEART, 3, 0, color::Pink);
      else draw(SMALL_HEART, 5, 1, color::Coral);
    } else if (t < INVADER_AT) {
    } else if (t < CAT_AT - 150) {
      const uint32_t in = t - INVADER_AT, step = in / 260;
      const int x = bounce(int(step), 7), shooter = 5 + x;
      constexpr uint32_t HIT = 3400;
      if (in < HIT) {
        draw(INVADER[step & 1], x, 0, color::Green);
        put(shooter - 1, 9, color::Teal), put(shooter, 9, color::Teal), put(shooter + 1, 9, color::Teal), put(shooter, 8, color::Teal);
        const int shot = 7 - int(in % 1040 / 70);
        if (shot >= 0) put(shooter, shot, color::Yellow);
      } else {
        const int r = int(in - HIT) / 55 + 1;
        for (int i = 0; i < 12; i++) {
          const uint32_t a = uint32_t(i) * 65536 / 12;
          put(shooter + r * cos16(a) / 32768, 4 + r * sin16(a) / 32768, i & 1 ? color::Yellow : color::Orange);
        }
      }
    } else if (t < CAT_AT) {
    } else if (t < NAME_AT - 150) {
      const uint32_t in = t - CAT_AT;
      const bool blinks = in % 1300 > 1080;
      const bool right = in / 700 & 1;
      draw(blinks ? CAT_BLINKS : CAT, right ? 3 : 2, 0, color::Orange, right ? '>' : '<');
    } else if (t < NAME_AT) {
    } else if (t < PONG_AT - 150) {
      const uint32_t in = t - NAME_AT;
      static constexpr uint8_t COLORS[] = {color::Green, color::Teal, color::Lavender, color::Pink, color::Orange, color::Yellow};
      for (int i = 0; i < 4; i++) {
        const int fall = int(in / 55) - 9 - i * 5, y = fall < 1 ? fall : 1;
        const int hop = in > 2000 && (in - 2000) / 110 == uint32_t(i) ? 1 : 0;
        draw(DIGITS[i], 1 + i * 4 + (i > 1), y - hop, COLORS[(uint32_t(i) + (in > 2000 ? (in - 1560) / 440 : 0)) % 6]);
      }
    } else if (t < PONG_AT) {
    } else if (t < ROCKET_AT - 150) {
      pong(t - PONG_AT);
    } else if (t < HOME_AT) {
      const int y = 9 - int((t - ROCKET_AT) / 110);
      draw(ROCKET, 6, y, color::Light);
      for (int i = 0; i < 6; i++) {
        const uint32_t h = hash(t / 70 * 8 + uint32_t(i));
        const int down = int(h % 4);
        if (t >= ROCKET_AT) put(8 + int(h >> 8 & 3) - (down > 1) - 1 + (h >> 12 & 1), y + 7 + down, down < 1 ? color::Yellow : down < 3 ? color::Orange : color::Coral);
      }
    } else {
      at_home(t - HOME_AT);
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    const uint32_t t = ctx.t_ms % LENGTH;
    direct(t);

    // Lamps light up faster than they go out.
    int glow[COLUMNS][3] = {};
    for (int i = 0; i < WINDOWS; i++) {
      const uint8_t c = s->show[i / COLUMNS][i % COLUMNS];
      const uint32_t want = c ? FIXED_RGB[c] : OFF;
      int k = int(ctx.dt_ms) * 256 / (c ? 45 : 100);
      if (k > 256) k = 256;
      uint8_t* now = s->rgb[i];
      for (int j = 0; j < 3; j++) {
        const int to = int(want >> (16 - 8 * j) & 255), step = (to - now[j]) * k;
        now[j] = uint8_t(now[j] + (step + (step < 0 ? -255 : 255)) / 256);
        glow[i % COLUMNS][j] += now[j] * (i / COLUMNS + 2);  // the lower floors are nearer to the street
      }
      pal.set(Window + i, now[0], now[1], now[2]);
    }

    // The wet street mirrors what is lit above it.
    for (int x = 0; x < COLUMNS; x++) pal.set(Puddle + x, uint8_t(glow[x][0] / 80), uint8_t(glow[x][1] / 80), uint8_t(glow[x][2] / 80));
    canvas.rect(0, STREET, W, H - STREET, Road);
    canvas.rect(0, STREET, W, 2, Ledge);
    for (int y = STREET + 4; y < H; y += 3) {
      const int wave = sin16(t * 30 + uint32_t(y) * 9000) / 11000, w = PITCH_X - 3 - (y - STREET) / 5;
      for (int x = 0; x < COLUMNS; x++) canvas.rect(LEFT + x * PITCH_X + 1 + wave + (PITCH_X - 3 - w) / 2, y, w, 2, uint8_t(Puddle + x));
    }
    // A light on the antenna, as planes come by.
    pal.set(Lamp, mix_rgb(NIGHT, FIXED_RGB[color::Coral], t % 1600 < 500 ? 256 : 40));
    canvas.rect(LEFT + 215, 2, 4, 4, uint8_t(Lamp));
  }
} blinkenlights;

}  // namespace

Effect& fx_blinkenlights = blinkenlights;
