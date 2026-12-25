// A crowd of model citizens, all alike, who all look the same way. Until one doesn't: it turns into
// itself, the others stare, two more follow, and then nobody is a model any more.
#include <cmath>
#include <cstring>

#include "assets/citizens.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/ease.h"

namespace {

constexpr float PI = 3.14159265f;
constexpr int COLUMNS = 5, ROWS = 4, CROWD = COLUMNS * ROWS, CELL_W = W / COLUMNS, CELL_H = H / ROWS;

// What each citizen turns into, and on which color.
struct Self {
  const assets::Citizen* citizen;
  uint8_t back;
  uint8_t green;  // instead of its green
};
constexpr Self SELVES[CROWD] = {
    {&assets::BIG_CAT_48, color::Dark, color::Green},      {&assets::BEP_48, color::Yellow, color::Green},
    {&assets::ADAM_48, color::Teal, color::Green},         {&assets::MONA_48, color::Lavender, color::Green},
    {&assets::BLAHAJ_48, color::Coral, color::Green},

    {&assets::ADAM_48, color::Lavender, color::Green},     {&assets::BARBARA_48, color::Orange, color::Light},
    {&assets::LUCKY_CAT_48, color::Pink, color::Pink},     {&assets::BEP_48, color::Teal, color::Pink},
    {&assets::ADAM_48, color::Yellow, color::Green},

    {&assets::LUCKY_CAT_48, color::Yellow, color::Yellow}, {&assets::BARBARA_48, color::Teal, color::Light},
    {&assets::MONA_48, color::Dark, color::Yellow},        {&assets::BLAHAJ_48, color::Purple, color::Green},
    {&assets::BEP_48, color::Lavender, color::Orange},

    {&assets::BLAHAJ_48, color::Coral, color::Green},      {&assets::LUCKY_CAT_48, color::Orange, color::Orange},
    {&assets::BEP_48, color::Pink, color::Green},          {&assets::BIG_CAT_48, color::Dark, color::Green},
    {&assets::BARBARA_48, color::Yellow, color::Light},
};

// The first one, the two that follow, and the moment from which it spreads to all.
constexpr int FIRST = 7, SECOND = 14, THIRD = 15;
constexpr uint32_t DOUBTS = 3200, FIRST_AT = 4300, STARE_MS = 1700, MORE_AT = 8600, SPREADS = 12000, SPREAD_MS = 330;
constexpr uint32_t BEAT_MS = 640, TURN_MS = 340, FINALE = 18600, LENGTH = 21000;

uint32_t hash(uint32_t v) {
  v = (v ^ v >> 15) * 0x2C1B3C6Du;
  v = (v ^ v >> 12) * 0x297A2D39u;
  return v ^ v >> 15;
}

struct Look {
  float x, y;
};

// Everything that a cell shows. It is only drawn again when this changes, and copied from another
// cell that shows the same: as long as they are models, that is all but one.
struct Shown {
  int8_t x, y, lid, up, turned, who;  // `who` is -1 for a model
  bool operator==(const Shown& o) const { return !memcmp(this, &o, sizeof o); }
};
struct State {
  Shown shown[CROWD];
};

struct Crowd final : Effect {
  State* s = nullptr;

  const char* name() const override { return "crowd"; }
  Group group() const override { return Group::Citizens; }
  uint32_t duration_ms() const override { return LENGTH; }
  void start(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    s = ctx.arena.make<State>();
    memset(s, 127, sizeof *s);  // nothing yet
    canvas.fill(color::Dark);
  }

  static uint32_t turns_at(int i) {
    if (i == FIRST) return FIRST_AT;
    if (i == SECOND) return MORE_AT;
    if (i == THIRD) return MORE_AT + 500;
    const int dx = i % COLUMNS - FIRST % COLUMNS, dy = i / COLUMNS - FIRST / COLUMNS;
    return SPREADS + uint32_t(sqrtf(float(dx * dx + dy * dy)) * SPREAD_MS) + hash(uint32_t(i)) % 260;
  }

  // The way that everybody looks: it changes with the beat.
  static Look ordered(uint32_t t) {
    static constexpr Look WAYS[] = {{-1, 0}, {1, 0}, {-1, 0}, {1, 0}, {0, -1}, {0, 1}, {1, 0}, {-1, 0}};
    const uint32_t beat = t / BEAT_MS;
    const float k = ease_both(progress(t % BEAT_MS, 0, 150));
    const Look &a = WAYS[(beat + 7) % 8], &b = WAYS[beat % 8];
    return {mix(a.x, b.x, k), mix(a.y, b.y, k)};
  }

  // Where one looks that does as it likes: somewhere else every now and then.
  static Look free_look(int i, uint32_t t) {
    const uint32_t period = 700 + hash(uint32_t(i) + 90) % 600, n = t / period;
    auto way = [&](uint32_t k) {
      const uint32_t h = hash(k * 32 + uint32_t(i));
      return Look{float(sin16(h)) / 32768, float(cos16(h)) / 32768};
    };
    const float k = ease_both(progress(t % period, 0, 130));
    const Look a = way(n), b = way(n + 1);
    return {mix(a.x, b.x, k), mix(a.y, b.y, k)};
  }

  static Look towards(int from, int to) {
    const float dx = float((to % COLUMNS - from % COLUMNS) * CELL_W), dy = float((to / COLUMNS - from / COLUMNS) * CELL_H);
    const float d = sqrtf(dx * dx + dy * dy);
    return d < 1 ? Look{0, 0} : Look{dx / d, dy / d};
  }

  static Look mixed(Look a, Look b, float k) { return {mix(a.x, b.x, k), mix(a.y, b.y, k)}; }

  static Look look(int i, uint32_t t) {
    const uint32_t turns = turns_at(i);
    Look l = ordered(t);
    if (i == FIRST) {
      // It hesitates first: a glance the other way, too short to be noticed, and then a long one.
      const float glance = progress(t, DOUBTS, 120) * (1 - progress(t, DOUBTS + 420, 120)) + progress(t, FIRST_AT - 420, 120);
      l = mixed(l, {-l.x, -l.y}, clamp01(glance));
    }
    // Everyone stares at who has just turned.
    const float first = progress(t, FIRST_AT + 250, 160) * (1 - progress(t, FIRST_AT + STARE_MS, 160));
    const float second = progress(t, MORE_AT + 200, 160) * (1 - progress(t, MORE_AT + 500 + STARE_MS, 160));
    if (i != FIRST) l = mixed(l, towards(i, FIRST), first);
    if (i != SECOND && i != THIRD) l = mixed(l, towards(i, i % COLUMNS >= 2 && t < MORE_AT + 800 ? SECOND : i % COLUMNS > 2 ? SECOND : THIRD), second);
    if (t > turns) l = mixed(l, free_look(i, t), progress(t, turns, 200));
    // In the end they all look at you.
    return mixed(l, {0, 0}, progress(t, FINALE, 200));
  }

  static int lid(int i, uint32_t t) {
    // Together as long as they are models, and when they like after that. Once more together at the end.
    uint32_t in = 9999;
    if (t >= FINALE + 700 && t < FINALE + 900) in = t - FINALE - 700;
    else if (t < turns_at(i)) in = (t + 1400) % (BEAT_MS * 4);
    else in = (t + hash(uint32_t(i) + 40) % 3000) % (1900 + hash(uint32_t(i)) % 1200);
    return in < 180 ? iround((in < 70 ? float(in) / 70 : 1 - float(in - 70) / 110) * 100) : 0;
  }

  static void draw(Canvas& canvas, int i, const Shown& now) {
    const int x = i % COLUMNS * CELL_W, y = i / COLUMNS * CELL_H;
    canvas.rect(x, y, CELL_W, CELL_H, color::Dark);
    const float k = float(now.turned) / 100;
    if (k < 1) canvas.rect(x + 1, y + 1, CELL_W - 2, CELL_H - 2, color::Green);
    uint8_t colors[16];
    for (int c = 0; c < 16; c++) colors[c] = uint8_t(c);
    const assets::Citizen* citizen = &assets::BARBARA_48;
    colors[color::Green] = color::Light;
    if (now.who >= 0) {
      const Self& self = SELVES[now.who];
      // Its own color grows out of the middle of the cell.
      const float grown = ease_out(k);
      const int w = iround(grown * (CELL_W / 2 - 1)), h = iround(grown * (CELL_H / 2 - 1));
      canvas.rect(x + CELL_W / 2 - w, y + CELL_H / 2 - h, 2 * w, 2 * h, self.back);
      if (k > 0.35f) {
        citizen = self.citizen;
        colors[color::Green] = self.green;
        if (citizen == &assets::BLAHAJ_48) colors[color::Coral] = self.back;
      }
    }
    assets::draw(canvas, *citizen, x + (CELL_W - citizen->body.w) / 2, y + (CELL_H - 48) / 2 - now.up, now.x, now.y, now.lid, colors);
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms % LENGTH;
    int model = -1;  // one that is up to date
    for (int i = 0; i < CROWD; i++) {
      const uint32_t turns = turns_at(i), beat = t % BEAT_MS;
      const float k = progress(t, turns, TURN_MS);
      // Models nod with the beat, all at once. The others hop as they please, but stay in their cells.
      float up = 0;
      if (k == 0) {
        up = beat < 200 ? 3 * sinf(float(beat) / 200 * PI) : 0;
      } else {
        const uint32_t period = 460 + hash(uint32_t(i) + 11) % 500, own = (t - turns) % (period * 3);
        if (own < period) up = 5 * sinf(float(own) / float(period) * PI);
      }
      const Look l = look(i, t);
      const Shown now = {int8_t(iround(l.x * 100)), int8_t(iround(l.y * 100)), int8_t(lid(i, t)), int8_t(iround(up)),
                         int8_t(iround(k * 100)),   int8_t(k > 0 ? i : -1)};
      if (now.who < 0 && model >= 0 && now == s->shown[model]) {
        if (!(now == s->shown[i])) {
          const uint8_t* from = canvas.px + model / COLUMNS * CELL_H * W + model % COLUMNS * CELL_W;
          uint8_t* to = canvas.px + i / COLUMNS * CELL_H * W + i % COLUMNS * CELL_W;
          for (int y = 0; y < CELL_H; y++) memcpy(to + y * W, from + y * W, CELL_W);
        }
      } else if (!(now == s->shown[i])) {
        draw(canvas, i, now);
      }
      s->shown[i] = now;
      if (now.who < 0) model = i;
    }
  }
} crowd;

}  // namespace

Effect& fx_crowd = crowd;
