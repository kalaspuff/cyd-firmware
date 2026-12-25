// The screensaver that everyone has waited in front of: the logo bounces off the edges, in another
// color each time. Will it ever hit the corner? This one misses by a hair, and then it does. For that
// it gets what a won game of solitaire gets: citizens that bounce away and leave their trail.
// The canvas keeps the trails by itself, so a frame draws only a logo or a few pictures.
#include <cmath>

#include "assets/citizens.h"
#include "assets/fonts.h"
#include "assets/logos.h"
#include "core/effect.h"
#include "effects/ease.h"

namespace {

constexpr int LOGO_W = 74, LOGO_H = 95, ROOM_X = W - LOGO_W, ROOM_Y = H - LOGO_H;

// The logo's way, counted back from the corner that it hits. After 3 widths and 5 heights it is in the
// opposite corner, all but a few pixels, as the widths and heights of its room don't quite match.
constexpr float SPEED = 185;  // pixels a second, along both axes
constexpr int MISS = 6;       // pixels
constexpr float STEEP = float(5 * ROOM_Y + MISS) / float(3 * ROOM_X);

constexpr const assets::Citizen* GUESTS[] = {&assets::BLAHAJ_48, &assets::BARBARA_48, &assets::MONA_48, &assets::BIG_CAT_48,
                                             &assets::ADAM_48,   &assets::LUCKY_CAT_48, &assets::BEP_48, &assets::BIP_48};
constexpr int GUEST_COUNT = sizeof GUESTS / sizeof GUESTS[0];

constexpr uint32_t HIT = 10400, PARTY = HIT + 1700, LENGTH = PARTY + 13500;
constexpr float MISS_LEFT = 4.55f;  // seconds before it hits
constexpr uint32_t CLOSE = HIT - 4700, CLOSE_MS = 1200;  // "SO CLOSE"

constexpr uint32_t STEP_MS = 36;     // between two pictures of a trail
constexpr uint32_t EVERY_MS = 620;   // a new guest
constexpr int LAST_GUEST = 18;

struct Jumper {
  int32_t x, y, vx, vy;  // 24.8 pixels, and per step
  const assets::Citizen* guest;
  bool on;
};
constexpr int JUMPERS = 6;

struct State {
  Jumper jumpers[JUMPERS];
  int guests;        // that have come so far
  uint32_t steps;    // done
  int x, y;          // of the logo on the screen
  uint8_t c;
  bool cleared;  // of "SO CLOSE"
};

struct Corner final : Effect {
  State* s = nullptr;

  const char* name() const override { return "corner"; }
  Group group() const override { return Group::Citizens; }
  uint32_t duration_ms() const override { return LENGTH; }

  void start(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    s = ctx.arena.make<State>();
    s->x = -1;
    canvas.fill(color::Dark);
  }

  // How far it still has to go, in pixels along x. It holds its breath at the corner that it misses,
  // and before the one that it hits.
  static float to_go(uint32_t t) {
    if (t >= HIT) return 0;
    const float left = float(HIT - t) / 1000;
    const auto pause = [](float at) { return at / (1 + fabsf(at) / 0.45f); };  // steepest at 0
    return SPEED * left - SPEED * 0.72f * (pause(left - MISS_LEFT) + pause(MISS_LEFT) + pause(left));
  }

  static int fold(int v, int room, int& turns) {
    turns = v / room;
    v %= room;
    return turns & 1 ? v : room - v;  // 0 to go is at the bottom right
  }

  void bounce(Canvas& canvas, uint32_t t) {
    const int far = iround(to_go(t));
    int turns_x, turns_y;
    const int x = fold(far, ROOM_X, turns_x), y = fold(iround(to_go(t) * STEEP), ROOM_Y, turns_y);
    static constexpr uint8_t COLORS[] = {color::Green, color::Pink, color::Yellow, color::Teal, color::Coral, color::Lavender, color::Orange};
    const uint8_t c = t >= HIT ? COLORS[(t - HIT) / 340 % 7] : COLORS[(turns_x + turns_y) % 7];
    if (x == s->x && y == s->y && c == s->c) return;
    if (s->x >= 0) canvas.rect(s->x, s->y, LOGO_W, LOGO_H, color::Dark);
    s->x = x, s->y = y, s->c = c;
    assets::draw(canvas, assets::LOGO_96, x, y, c);
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms;
    if (t < PARTY) {
      bounce(canvas, t);
      if (t >= HIT) {
        canvas.text(16, 0, assets::JERSEY_60, "CORNER!", color::Light);
      } else if (t >= CLOSE && t < CLOSE + CLOSE_MS) {
        canvas.text(138, 4, assets::JERSEY_30, "SO CLOSE", color::Light);
      } else if (t >= CLOSE + CLOSE_MS && !s->cleared) {
        canvas.rect(138, 0, W - 138, 50, color::Dark), s->cleared = true;
        s->c = 0;
      }
      return;
    }
    const uint32_t due = (t - PARTY) / STEP_MS;
    for (int most = 0; s->steps < due && most < 5; most++) step(ctx, canvas);
    if (s->steps < due) s->steps = due;
  }

  void step(FrameCtx& ctx, Canvas& canvas) {
    if (s->steps++ * STEP_MS >= uint32_t(s->guests) * EVERY_MS && s->guests < LAST_GUEST) {
      for (Jumper& j : s->jumpers) {
        if (j.on) continue;
        const bool left = s->guests & 1;
        j = {(left ? ctx.rng.range(20, 100) : ctx.rng.range(170, 250)) * 256, -48 * 256, ctx.rng.range(700, 1500) * (left ? 1 : -1), ctx.rng.range(0, 700),
             GUESTS[s->guests % GUEST_COUNT], true};
        s->guests++;
        break;
      }
    }
    for (Jumper& j : s->jumpers) {
      if (!j.on) continue;
      j.vy += 215;
      j.x += j.vx, j.y += j.vy;
      const assets::Citizen& c = *j.guest;
      const int floor = (H - c.body.h) * 256;
      if (j.y > floor) j.y = floor, j.vy = -j.vy * 27 / 32;
      const int x = j.x >> 8, y = j.y >> 8;
      if (x < -c.body.w || x > W) {
        j.on = false;
        continue;
      }
      // A dark edge towards where it comes from sets it off from its trail.
      static constexpr uint8_t DARK[16] = {};
      assets::draw(canvas, c.body, x + (j.vx < 0 ? 2 : -2), y + (j.vy < 0 ? 2 : -2), DARK);
      assets::draw(canvas, c, x, y, j.vx < 0 ? -80 : 80, j.vy < 0 ? -60 : 60);
    }
  }
} corner;

}  // namespace

Effect& fx_corner = corner;
