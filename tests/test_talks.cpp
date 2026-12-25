// Drives the talks screens with taps and times, as a person with a finger would.
#include <algorithm>
#include <vector>

#include "../sim/clock.h"
#include "core/runner.h"
#include "schedule/schedule_data.h"
#include "schedule_file.h"
#include "ui/talks.h"

using namespace schedule;
using View = TalksScreen::View;

namespace {

constexpr uint32_t at(int day, int hour, int minute) {
  return uint32_t(int64_t(kEventBegin) + (day - 27) * 86400 + hour * 3600 + minute * 60);
}

const uint8_t HALLS[kRooms] = {color::Green, color::Yellow, color::Pink, color::Teal, color::Lavender};

struct Spot {
  int x, y;
};
constexpr Spot CLOSE{300, 14}, BACK{20, 14}, CLOCK{230, 14}, SET{160, 222};
constexpr Spot row(int r) { return {200, 50 + r * 42}; }
constexpr Spot day(int d) { return {38 + (d - 27) * 81, 50}; }
constexpr int COLUMN[4] = {37, 115, 205, 283};
constexpr Spot plus(int i) { return {COLUMN[i], 92}; }
constexpr Spot minus(int i) { return {COLUMN[i], 180}; }

struct Bench {
  std::vector<uint8_t> pixels = std::vector<uint8_t>(size_t(W) * H);
  std::vector<uint64_t> memory = std::vector<uint64_t>(ARENA_BYTES / 8);
  Canvas canvas{pixels.data()};
  Arena arena{memory.data(), ARENA_BYTES};
  Palette pal{};
  Rng rng{1};
  TalksScreen talks;
  uint32_t t = 0;
  bool open = false;

  void start(uint32_t now, TimeTrust trust = TimeTrust::Certain) {
    sim_clock(t = 0);
    sim_clock_set(int64_t(now) * 1000, trust);
    std::fill(pixels.begin(), pixels.end(), uint8_t(200));  // an effect
    arena.reset();
    FrameCtx ctx{0, 0, rng, arena};
    talks.open(ctx, canvas, pal, clock_now());
    open = true;
    draw();
  }
  void draw() {
    FrameCtx ctx{t, 20, rng, arena};
    open = talks.frame(ctx, canvas, pal, clock_now());
    CHECK(!talks.cramped() && !arena.overflowed);
    // Every pixel is ours, in a fixed color.
    if (open) CHECK(*std::max_element(pixels.begin(), pixels.end()) < color::FirstFree);
  }
  void wait(uint32_t ms) {
    for (const uint32_t end = t + ms; t < end && open;) sim_clock(t += std::min<uint32_t>(100, end - t)), draw();
  }
  void tap(Spot s) {
    talks.tap(s.x, s.y);
    wait(20);
  }
  void jump(uint32_t now) {
    sim_clock_set(int64_t(now) * 1000, TimeTrust::Certain);
    draw();
  }
  int count(uint8_t c, int x, int y, int w, int h) const {
    int n = 0;
    for (int j = y; j < y + h; j++)
      for (int i = x; i < x + w; i++) n += canvas.px[j * W + i] == c;
    return n;
  }
  uint8_t pixel(int x, int y) const { return canvas.px[y * W + x]; }
};

const Bytes& test_file() {
  static const Bytes file = schedule_file({
      {0, at(27, 11, 0), at(27, 12, 0), "Opening"},
      {0, at(27, 12, 0), at(27, 12, 40), "Second"},
      {0, at(27, 13, 0), at(27, 14, 0), "Third"},
      {0, at(27, 14, 0), at(27, 15, 0), "Fourth"},
      {0, at(27, 23, 30), at(28, 0, 30), "Past midnight"},
      {0, at(28, 11, 0), at(28, 12, 0), "Next morning"},
      {1, at(27, 11, 30), at(27, 12, 40), "One"},
      {1, at(27, 13, 0), at(27, 14, 0), "Two"},
      {2, at(27, 12, 0), at(27, 12, 40), "One"},
      {2, at(27, 13, 0), at(27, 14, 0), "Two"},
      {3, at(27, 12, 0), at(27, 12, 40), "One", "", ""},
      {3, at(27, 13, 0), at(27, 14, 0), "Two", "", ""},
  });
  return file;
}

void test_targets(Bench& b) {
  b.start(at(27, 12, 10));
  CHECK(b.talks.view() == View::Halls);
  // Each hall opens from its tag, its middle and its right end, and shows its color.
  for (int r = 0; r < kRooms; r++) {
    for (const int x : {2, 160, 317}) {
      for (const int y : {32, 50, 70}) {
        b.tap({x, y + r * 42});
        CHECK(b.talks.view() == View::Hall && b.talks.room() == Room(r));
        CHECK(b.pixel(48, 1) == HALLS[r]);
        b.tap(x == 160 ? Spot{120, 14} : BACK);  // the hall's name goes back too
        CHECK(b.talks.view() == View::Halls);
        CHECK(b.pixel(1, 31 + r * 42) == HALLS[r]);
      }
    }
  }
  // Nothing happens beside a target.
  b.tap(row(0));
  b.tap({160, 80});
  CHECK(b.talks.view() == View::Hall && b.talks.shown_talk() == 1);

  // The list: the first row is the talk after this one. Back returns to the running talk first.
  b.tap({160, 145});
  CHECK(b.talks.shown_talk() == 2);
  b.tap({160, 185});
  CHECK(b.talks.shown_talk() == 4);
  b.tap(BACK);
  CHECK(b.talks.view() == View::Hall && b.talks.shown_talk() == 1);
  b.tap(BACK);
  CHECK(b.talks.view() == View::Halls);

  // The clock, from both views and from the whole header of the overview, and back.
  for (const Spot s : {CLOCK, Spot{20, 14}}) {
    b.tap(s);
    CHECK(b.talks.view() == View::Clock);
    b.tap(BACK);
    CHECK(b.talks.view() == View::Halls);
  }
  b.tap(row(2));
  b.tap(CLOCK);
  CHECK(b.talks.view() == View::Clock);

  // Close works at once from every view.
  b.tap(CLOSE);
  CHECK(!b.open);
  for (const Spot s : {row(1), CLOCK}) {
    b.start(at(27, 12, 10));
    b.tap(s);
    CHECK(b.open);
    b.tap(CLOSE);
    CHECK(!b.open);
  }
  b.start(at(27, 12, 10));
  b.tap(CLOSE);
  CHECK(!b.open);
}

void test_timeout(Bench& b) {
  for (const Spot s : {Spot{160, 239}, row(0), CLOCK}) {
    b.start(at(27, 12, 10));
    b.wait(20000);
    b.tap(s);
    b.wait(24900);
    CHECK(b.open);
    b.wait(200);
    CHECK(!b.open);
  }
}

void test_time_passes(Bench& b) {
  b.start(at(27, 12, 39));
  b.tap(row(0));
  CHECK(b.talks.shown_talk() == 1);
  b.jump(at(27, 12, 40));  // a break: the next talk is the main one
  CHECK(b.talks.shown_talk() == 2);
  b.tap({160, 145});
  CHECK(b.talks.shown_talk() == 3);
  b.jump(at(27, 14, 0));  // the chosen talk has begun, so this is the hall's view again
  CHECK(b.talks.shown_talk() == 3);
  b.tap(BACK);
  CHECK(b.talks.view() == View::Halls);

  // How far along: the box under the hall's name fills up.
  int before = 0;
  for (const int minute : {5, 20, 40, 59}) {
    b.jump(at(27, 13, minute));
    const int filled = b.count(color::Green, 0, 52, 78, 17);
    CHECK(filled > before);
    before = filled;
  }
}

void test_edges(Bench& b) {
  b.start(at(26, 10, 0));  // the day before: the opening is the talk to show
  b.tap(row(0));
  CHECK(b.talks.shown_talk() == 0);
  b.start(at(25, 10, 0));
  b.start(0);  // 1970, and far in the future
  b.start(0xFFFFFFFF);
  CHECK(b.talks.view() == View::Halls);

  b.start(at(27, 12, 50));  // all in a break at once
  for (int r = 0; r < 4; r++) {
    b.tap(row(r));
    CHECK(b.talks.shown_talk() == (r == 0 ? 2 : 1));
    b.tap(BACK);
  }
  b.tap(row(4));  // a hall without talks
  CHECK(b.talks.view() == View::Hall && b.talks.shown_talk() == -1);

  for (const uint32_t now : {at(27, 23, 59), at(28, 0, 0), at(28, 0, 29)}) {  // past midnight
    b.start(now);
    b.tap(row(0));
    CHECK(b.talks.shown_talk() == 4);
  }
  b.start(at(28, 3, 0));  // night
  b.tap(row(0));
  CHECK(b.talks.shown_talk() == 5);
  b.tap(BACK);
  b.tap(row(1));  // this hall is over, others aren't
  CHECK(b.talks.view() == View::Hall && b.talks.shown_talk() == -1);

  b.start(at(28, 12, 0));  // after the last talk there are no halls to tap
  b.tap(row(1));
  CHECK(b.talks.view() == View::Halls);
  b.tap(CLOCK);
  CHECK(b.talks.view() == View::Clock);
}

void set_digits(Bench& b, const int (&steps)[4]) {
  for (int i = 0; i < 4; i++)
    for (int n = 0; n != steps[i]; n += steps[i] > 0 ? 1 : -1) b.tap(steps[i] > 0 ? plus(i) : minus(i));
}

void test_clock(Bench& b) {
  // Unknown: it asks, and closing goes back to the effects without showing any talks.
  b.start(0, TimeTrust::None);
  CHECK(b.talks.view() == View::Clock);
  b.tap(BACK);
  CHECK(b.talks.view() == View::Clock);
  b.tap(SET);  // no day yet
  CHECK(b.talks.view() == View::Clock && clock_now().trust == TimeTrust::None);
  b.tap(day(28));
  set_digits(b, {1, 1, 3, -1});  // 12:00 to 23:39
  b.tap(SET);
  CHECK(b.talks.view() == View::Halls && clock_now().trust == TimeTrust::Certain);
  CHECK(clock_now().unix_s == at(28, 23, 39));

  // Every day and digit, both ways round.
  for (int d = 27; d <= 30; d++) {
    b.start(0, TimeTrust::None);
    b.tap(day(d));
    set_digits(b, {-2, -1, -5, 7});  // the tens of hours go 1, 0, 2, and 22 loses nothing
    b.tap(SET);
    CHECK(clock_now().unix_s == at(d, 21, 17));
  }
  b.start(at(27, 19, 59));  // 19 to 29 isn't an hour: 23
  b.tap(CLOCK);
  set_digits(b, {1, 0, 1, 1});
  b.tap(SET);
  CHECK(clock_now().unix_s == at(27, 23, 0));
  b.tap(CLOCK);
  set_digits(b, {0, 1, 0, 0});  // 23 to 20
  b.tap(SET);
  CHECK(clock_now().unix_s == at(27, 20, 0));

  // A guess is marked, in every view. Confirming it keeps the seconds.
  b.start(at(27, 12, 10) + 42, TimeTrust::Uncertain);
  CHECK(b.talks.view() == View::Halls && b.pixel(2, 2) == color::Orange && b.pixel(196, 1) == color::Orange);
  b.tap(row(0));
  CHECK(b.pixel(196, 1) == color::Orange);
  b.tap(CLOCK);
  b.tap(SET);
  CHECK(clock_now().trust == TimeTrust::Certain && clock_now().unix_s == at(27, 12, 10) + 42);
  CHECK(b.count(color::Orange, 0, 0, W, H) == 0);

  // It goes on while nobody has changed anything.
  b.start(at(27, 12, 10) + 59);
  b.tap(CLOCK);
  b.wait(2000);
  b.tap(plus(0));
  b.tap(SET);
  CHECK(clock_now().unix_s == at(27, 22, 11));

  // A day outside the event isn't one of the buttons, so it has to be picked.
  b.start(at(26, 12, 0));
  b.tap(CLOCK);
  b.tap(SET);
  CHECK(b.talks.view() == View::Clock);

  // The time arrives over WiFi while it asks.
  b.start(0, TimeTrust::None);
  clock_set(int64_t(at(27, 12, 0)) * 1000);
  b.wait(20);
  CHECK(b.talks.view() == View::Halls);
}

void walk(Bench& b, uint32_t now, TimeTrust trust) {
  b.start(now, trust);
  for (int r = 0; r < kRooms; r++) {
    b.tap(row(r));
    if (b.talks.view() != View::Hall) continue;  // all over
    b.tap({160, 225});                           // perhaps a later talk
    b.tap(BACK);
    if (b.talks.view() == View::Hall) b.tap(BACK);
    CHECK(b.talks.view() == View::Halls);
  }
}

}  // namespace

int main() {
  Bench b;
  Schedule s;
  const Bytes& file = test_file();
  CHECK(s.open(file.data(), file.size()) == Error::None);
  talks_use_schedule(&s);
  test_targets(b);
  test_timeout(b);
  test_time_passes(b);
  test_edges(b);
  test_clock(b);

  // The real schedule: nothing is cramped at any time, in any hall. draw() checks that.
  talks_use_schedule(nullptr);
  for (uint32_t now = at(26, 0, 0); now < at(31, 8, 0); now += 7 * 60)
    walk(b, now, now / 60 % 2 ? TimeTrust::Certain : TimeTrust::Uncertain);
  for (uint32_t now = 0; now < 9; now++) b.start(at(29, 13, 20)), b.wait(24000 + now * 10);

  // Texts as long as a file can hold, and with no place to break.
  for (const std::string& text : {std::string(255, 'W'), std::string(255, ' '), std::string(255, 'i'), std::string(127, 'W') + " " + std::string(127, 'g')}) {
    const Bytes wide = schedule_file({{0, at(27, 11, 0), at(27, 23, 0), text, text},
                                      {0, at(27, 23, 0), at(28, 11, 0), text, text},
                                      {1, at(27, 12, 0), at(27, 13, 0), text, text}});
    Schedule w;
    CHECK(w.open(wide.data(), wide.size()) == Error::None);
    talks_use_schedule(&w);
    for (const uint32_t now : {at(27, 6, 0), at(27, 11, 1), at(27, 21, 30), at(28, 10, 0)}) walk(b, now, TimeTrust::Certain), b.wait(24000);
    talks_use_schedule(nullptr);
    b.start(at(27, 12, 0));
  }

  // Without any talks.
  Schedule none;
  talks_use_schedule(&none);
  walk(b, at(27, 12, 0), TimeTrust::Certain);
  talks_use_schedule(nullptr);

  // In the loop: a tap opens it over an effect, and it goes back to one.
  sim_clock(0);
  sim_clock_set(int64_t(at(27, 14, 20)) * 1000, TimeTrust::Certain);
  Runner runner(b.canvas, b.arena, 1);
  const auto run = [&](uint32_t from, uint32_t to) {
    for (uint32_t t = from; t < to; t += 40) sim_clock(t), runner.frame(t, clock_now());
  };
  run(0, 1000);
  runner.tap(160, 120);
  run(1000, 20000);
  CHECK(std::string(runner.playing()) == "screen");
  run(20000, 27000);
  CHECK(std::string(runner.playing()) != "screen");
  return check_result();
}
