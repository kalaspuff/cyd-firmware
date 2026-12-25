// This hangs in a crowd, so light and dark must not change more than three times in any second.
// Measures the brightness of what the display shows, in cells of 16 x 16 px and over the whole
// screen. A change is one of a tenth of full brightness or more, as in WCAG 2.3.1, which counts a
// flash only when it is there and back, so this is at least twice as strict.
// Cells may change more often on less than a quarter of the screen, its limit too: letters that fly in
// do that.
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "check.h"
#include "core/runner.h"
#include "ui/alert.h"

namespace {

constexpr int CELL = 16, COLUMNS = W / CELL, ROWS = H / CELL, CELLS = COLUMNS * ROWS, MOST = 3;
constexpr float CHANGE = 0.1f;

std::vector<uint8_t> pixels(size_t(W) * H);
std::vector<uint64_t> memory(ARENA_BYTES / 8);
Arena arena(memory.data(), ARENA_BYTES);

// The relative luminance of every RGB565 color, 0 to 1.
const std::vector<float>& luminance() {
  static std::vector<float> table;
  if (table.empty()) {
    auto linear = [](int v, int most) {
      const float s = float(v) / float(most);
      return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
    };
    for (int c = 0; c < 65536; c++) table.push_back(0.2126f * linear(c >> 11, 31) + 0.7152f * linear(c >> 5 & 63, 63) + 0.0722f * linear(c & 31, 31));
  }
  return table;
}

// Counts how often a brightness turned around in the last second.
struct Meter {
  int most = MOST;
  float low = 2, high = -1;  // since the last change
  int way = 0;               // up, down, or not known yet
  uint32_t when[8] = {};  // the last changes
  int changes = 0;
  // True when this is one change too many.
  bool add(float v, uint32_t t) {
    low = std::min(low, v), high = std::max(high, v);
    const bool up = way <= 0 && v >= low + CHANGE, down = way >= 0 && v <= high - CHANGE;
    if (!up && !down) return false;
    way = up ? 1 : -1, low = high = v;
    const uint32_t before = when[(changes - most) & 7];
    when[changes++ & 7] = t;
    return changes > most && t - before < 1000;
  }
};

struct Watch {
  Meter whole, cell[CELLS];
  uint32_t bad_until[CELLS] = {};
  int changes = 0, worst_cells = 0;
  bool cells;
  explicit Watch(bool c, int most = MOST) : cells(c) {
    for (Meter& m : cell) m.most = most;
  }

  void look(const Runner& runner, const Canvas& canvas, const Palette& pal, uint32_t t, const char* what) {
    uint16_t colors[Overlay::COLORS], row[W];
    for (int i = 0; i < Overlay::COLORS; i++) colors[i] = Overlay::rgb565(i);
    float sum[CELLS] = {}, all = 0;
    const std::vector<float>& light = luminance();
    for (int y = 1; y < H; y += 2) {
      for (int x = 0; x < W; x++) row[x] = pal.rgb565[canvas.px[y * W + x]];
      runner.overlay().paint(y, row, colors);
      for (int x = 1; x < W; x += 2) sum[y / CELL * COLUMNS + x / CELL] += light[row[x]];
    }
    int bad = 0;
    for (int i = 0; i < CELLS; i++) {
      sum[i] /= CELL * CELL / 4;
      all += sum[i];
      if (cells && cell[i].add(sum[i], t)) bad_until[i] = t + 1000;
      bad += t < bad_until[i];
    }
    worst_cells = std::max(worst_cells, bad);
    const bool too_often = whole.add(all / CELLS, t);
    changes = whole.changes;
    if (!too_often && bad * 4 < CELLS) return;
    printf("%s: at %u ms, over %s: %s\n", what, unsigned(t), overlay_name(runner.overlay().kind),
           too_often ? "the screen changes too often" : (std::to_string(bad) + " cells change too often").c_str());
    check_failures++;
  }
};

struct Solid final : Effect {
  uint8_t c;
  explicit Solid(uint8_t color) : c(color) {}
  const char* name() const override { return "solid"; }
  uint32_t duration_ms() const override { return 10000; }
  void start(FrameCtx&, Canvas&, Palette&) override {}
  void frame(FrameCtx&, Canvas& canvas, Palette&) override { canvas.fill(c); }
};

struct Panel final : Screen {
  uint8_t c = color::White;
  bool stay = true;
  void open(FrameCtx&, Canvas&, Palette&, const WallTime&) override { stay = true; }
  bool frame(FrameCtx&, Canvas& canvas, Palette&, const WallTime&) override { return canvas.fill(c), stay; }
  void tap(int, int) override { stay = false; }
};

// Nothing is worse for this than effects that are all white and all black, with every transition
// and every way that a text comes in.
void worst_effects() {
  Solid black(color::Black), white(color::White);
  Effect* const sets[][2] = {{&black, &black}, {&black, &white}, {&white, &white}};
  int seen[Overlay::Text + 1] = {};
  for (uint32_t seed = 1; seed <= 6; seed++) {
    Runner runner(Canvas{pixels.data()}, arena, seed, sets[seed % 3], 2, nullptr);
    Watch watch(true);
    // Alone, and then whatever comes as soon as it may.
    for (uint32_t t = 0; t < 90000; t += 20) {
      const uint32_t n = t / 20;
      if (t > 30000 && n % 7 == 0) {
        if (n % 3) runner.next(int(1 + n / 7 % Overlay::Text));
        else runner.flash(n % 2 ? nullptr : "WHY NOT THIS");
      }
      const Palette& pal = runner.frame(t, {});
      seen[runner.overlay().kind]++;
      watch.look(runner, runner.canvas(), pal, t, "solid effects");
      if (check_failures) return;
    }
    CHECK(watch.changes > 20);
    printf("flicker: %d changes, at worst %d of %d cells too often\n", watch.changes, watch.worst_cells, CELLS);
  }
  for (const int frames : seen) CHECK(frames > 100);
}

// Someone who taps and presses BOOT without a pause.
void impatience() {
  Solid black(color::Black), white(color::White);
  Effect* const effects[] = {&black, &white, &black};
  Rng rng(5);
  for (int round = 0; round < 8; round++) {
    Panel panel;
    panel.c = round & 1 ? color::White : color::Black;
    Runner runner(Canvas{pixels.data()}, arena, uint32_t(round + 1), effects, 3, &panel);
    Watch watch(true, MOST + 1);  // the tap itself is one more, where letters have just come in
    for (uint32_t t = 0; t < 30000; t += 20) {
      if (!rng.below(round & 2 ? 10 : 40)) runner.tap(0, 0);
      if (!rng.below(20)) runner.next(rng.below(2) ? Overlay::Text : Overlay::None);
      if (!rng.below(20)) runner.flash();
      const Palette& pal = runner.frame(t, {});
      watch.look(runner, runner.canvas(), pal, t, "with taps");
      if (check_failures) return;
    }
  }
}

// Text after text, while the canvas is lent for a download, and into it and out again.
void lending() {
  Solid black(color::Black), white(color::White);
  for (uint32_t seed = 1; seed <= 6; seed++) {
    Effect* const effects[] = {seed & 1 ? &white : &black, seed & 2 ? &white : &black};
    Runner runner(Canvas{pixels.data()}, arena, seed, effects, 2, nullptr);
    Watch watch(true);
    for (uint32_t t = 0; t < 40000; t += 20) {
      runner.lend(t / 5000 % 3 == 1 || (t > 25000 && t / 1700 % 2));
      const Palette& pal = runner.frame(t, {});
      watch.look(runner, runner.canvas(), pal, t, "lending");
      if (check_failures) return;
    }
  }
}

// The real effects, all of them. Their own patterns flicker in small cells as they move, so this
// is about the whole screen.
void whole_loop(uint32_t seed) {
  std::vector<Effect*> effects(EFFECTS, EFFECTS + EFFECT_COUNT);
  if (effects.size() == 1) effects.push_back(effects[0]);
  uint32_t length = 10000;
  for (Effect* e : effects) length += e->duration_ms() + 4000;
  Runner runner(Canvas{pixels.data()}, arena, seed, effects.data(), int(effects.size()), nullptr);
  Watch watch(false);
  for (uint32_t t = 0; t < length; t += 40) {
    const Palette& pal = runner.frame(t, {});
    watch.look(runner, runner.canvas(), pal, t, runner.playing());
    if (check_failures) return;
  }
}

// The talk alerts, between effects that are all black or all white: flaps by the hundred turn there, and
// the minutes fill the screen. One talk, two, three, 5 minutes of some with 10 of others, the longest title, a flag.
void alerts(int part) {
  constexpr uint32_t DAY = 86400, HOUR = 3600, MINUTE = 60, FIRST = 1798326000;  // December 27th, midnight in Hamburg
  constexpr uint32_t STARTS[] = {
      FIRST + 11 * HOUR,                                FIRST + 11 * HOUR + 35 * MINUTE,
      FIRST + 14 * HOUR + 20 * MINUTE,                  FIRST + DAY + 12 * HOUR + 50 * MINUTE,
      FIRST + DAY + 15 * HOUR + 15 * MINUTE,            FIRST + 2 * DAY + 13 * HOUR + 25 * MINUTE,
      FIRST + 2 * DAY + 14 * HOUR + 40 * MINUTE,        FIRST + 3 * DAY + 25 * MINUTE,
  };
  Solid black(color::Black), white(color::White);
  Effect* const sets[][2] = {{&black, &black}, {&white, &white}};
  int seen = 0, worst = 0;
  for (size_t i = size_t(part); i < sizeof STARTS / sizeof STARTS[0]; i += 2) {
    for (const uint32_t minutes : {10u, 5u}) {
      for (const auto& set : sets) {
        TalkAlert announcer;
        Runner runner(Canvas{pixels.data()}, arena, uint32_t(i + 1), set, 2, nullptr, &announcer);
        Watch watch(true);
        bool on = false;
        for (uint32_t t = 0; t < 46000; t += 30) {
          const Palette& pal = runner.frame(t, {int64_t(STARTS[i] - minutes * MINUTE - 3 + t / 1000), TimeTrust::Certain});
          const bool alert = !strcmp(runner.playing(), "alert");
          seen += alert && !on, on = alert;
          watch.look(runner, runner.canvas(), pal, t, "an alert");
          if (check_failures) return;
        }
        worst = std::max(worst, watch.worst_cells);
      }
    }
  }
  printf("flicker: %d alerts, at worst %d of %d cells too often\n", seen, worst, CELLS);
  CHECK(seen == 16);
}

// Every effect that can follow another in the shuffled loop, for one in PARTS of the first ones.
// Each plays to its end and is covered once, and goes on from there in a process for each of the
// next ones. How it is covered changes from one to the next.
constexpr int PARTS = 4;
void pairs(int part) {
  int tried = 0;
  for (int a = part; a < EFFECT_COUNT; a += PARTS) {
    Effect* const first = EFFECTS[a];
    std::vector<Effect*> effects{first};
    for (int b = 0; b < EFFECT_COUNT; b++)
      if (b != a && (first->group() == Group::None || EFFECTS[b]->group() != first->group())) effects.push_back(EFFECTS[b]);
    Runner runner(Canvas{pixels.data()}, arena, uint32_t(a + 1), effects.data(), int(effects.size()), nullptr);
    runner.hold(true);
    Watch watch(false);
    const uint32_t end = first->duration_ms();
    uint32_t t = 0;
    auto advance = [&] {
      const Palette& pal = runner.frame(t, {});
      if (t + 1500 > end) watch.look(runner, runner.canvas(), pal, t, runner.playing());
      t += 40;
    };
    while (t < end) advance();
    runner.next(1 + a % Overlay::Text);
    const Overlay& over = runner.overlay();
    while (over.kind == Overlay::Text ? t < end + 800 : over.amount < 256) advance();
    fflush(stdout);
    for (size_t b = 1; b < effects.size() && !check_failures; b++, tried++) {
      if (const pid_t child = fork()) {
        int status;
        waitpid(child, &status, 0);
        CHECK(status == 0);
        continue;
      }
      runner.play(effects[b]->name());
      while (strcmp(runner.playing(), effects[b]->name())) advance();
      for (const uint32_t from = t; t < from + 2200 && !check_failures;) advance();
      if (check_failures) printf("... after %s\n", first->name());
      fflush(stdout);
      _exit(check_result());
    }
  }
  CHECK(tried > EFFECT_COUNT * EFFECT_COUNT / PARTS / 2);
}

// The meter itself: four changes in a second are too many, and three aren't.
void meter() {
  auto over = [](uint32_t period) {
    Meter m;
    bool bad = false;
    for (uint32_t t = 0; t < 5000; t += 10) bad |= m.add(t / period & 1 ? 0.3f : 0.1f, t);
    return bad;
  };
  CHECK(over(100) && over(320) && !over(340) && !over(1000));
  Meter still;
  for (uint32_t t = 0; t < 5000; t += 10) CHECK(!still.add(t / 10 & 1 ? 0.55f : 0.5f, t));
}

}  // namespace

// In a process of its own, as the parts take a while and the effects keep their state in one place.
template <typename Part>
void start(Part part) {
  fflush(stdout);
  if (fork()) return;
  part();
  arena.reset();
  fflush(stdout);
  _exit(check_result());
}

int main() {
  start(meter);
  start(worst_effects);
  start(impatience);
  start(lending);
  start([] { alerts(0); });
  start([] { alerts(1); });
  start([] { whole_loop(1); });
  start([] { whole_loop(2); });
  for (int part = 0; part < PARTS; part++) start([=] { pairs(part); });
  int status;
  while (wait(&status) > 0) CHECK(status == 0);
  return check_result();
}
