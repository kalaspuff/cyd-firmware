// When the talk alerts come, and that they show every talk of the congress, once 10 and once 5
// minutes before it.
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <tuple>

#include "core/runner.h"
#include "talks_bench.h"
#include "ui/alert.h"

namespace {

std::vector<uint8_t> pixels(size_t(W) * H), before;
std::vector<uint64_t> memory(ARENA_BYTES / 8);
Arena arena(memory.data(), ARENA_BYTES);

struct Solid final : Effect {
  uint8_t shade;
  int starts = 0;
  explicit Solid(uint8_t s) : shade(s) {}
  const char* name() const override { return "solid"; }
  void start(FrameCtx&, Canvas&, Palette&) override { starts++; }
  void frame(FrameCtx&, Canvas& canvas, Palette&) override { canvas.fill(shade); }
};

// The whole loop with a clock that can be set.
struct World {
  Solid a{color::Brown}, b{color::Forest};
  Effect* effects[2] = {&a, &b};
  TalksScreen talks;
  TalkAlert alert;
  Runner runner{Canvas{pixels.data()}, arena, 3, effects, 2, &talks, &alert};
  uint32_t t = 0;
  int alerts = 0, texts = 0;
  std::string shown;  // the last alert: "access 10, fork 5"
  bool on = false, text = false;
  uint32_t text_ended = 0, alert_began = 0;

  explicit World(uint32_t now, TimeTrust trust = TimeTrust::Certain) {
    sim_clock(0);
    set(now, trust);
  }
  static void set(uint32_t now, TimeTrust trust = TimeTrust::Certain) { sim_clock_set(int64_t(now) * 1000, trust); }
  bool is(const char* name) const { return !strcmp(runner.playing(), name); }
  void run(uint32_t seconds) {
    for (const uint32_t end = t + seconds * 1000; t < end; t += 40) {
      sim_clock(t);
      runner.frame(t, clock_now());
      CHECK(!arena.overflowed);
      const int over = runner.overlay().kind;
      if (over == Overlay::Text && !text) texts++;
      if (text && over != Overlay::Text) text_ended = t;
      text = over == Overlay::Text;
      const bool now_on = is("alert");
      std::string what;
      for (int i = 0; now_on && i < alert.shown_count(); i++)
        what += (i ? ", " : "") + std::string(room_name(alert.shown(i).room)) + " " + std::to_string(alert.shown(i).minutes);
      if (now_on && (!on || halls(what) != halls(shown))) alerts++, alert_began = t;
      if (now_on) shown = what;  // the second round may count fewer minutes
      // Nothing cuts into it: what covers it comes at its end.
      CHECK(!(now_on && text && t - alert_began < alert.duration_ms()));
      on = now_on;
    }
  }
  static std::string halls(std::string what) {
    what.erase(std::remove_if(what.begin(), what.end(), [](char c) { return c >= '0' && c <= '9'; }), what.end());
    return what;
  }
  bool came(const char* what) {
    const bool yes = alerts == 1 && shown == what;
    if (!yes) printf("%d alerts, the last one: %s, rather than: %s\n", alerts, shown.c_str(), what);
    alerts = 0;
    return yes;
  }
};

struct Plan {
  Bytes bytes;
  Schedule schedule;
  explicit Plan(const std::vector<TestTalk>& talks) : bytes(schedule_file(talks)) {
    CHECK(schedule.open(bytes.data(), bytes.size()) == Error::None);
    talks_use_schedule(&schedule);
  }
  ~Plan() { talks_use_schedule(nullptr); }
};

void timing() {
  const uint32_t start = at(28, 15, 15);
  Plan plan({{1, start, start + 3600, "One"}, {3, start + 7200, start + 9000, "Two"}});
  {
    // Both times, each once, whatever the clock does by a few seconds.
    World w(start - 610);
    w.run(8);
    CHECK(!w.alerts);
    w.run(8);
    CHECK(w.came("distribute 10") && w.is("alert"));
    w.set(start - 604);
    w.run(24);
    CHECK(!w.alerts && w.is("solid"));
    w.set(start - 603);
    w.run(40);
    w.set(start - 570);
    w.run(100);
    CHECK(!w.alerts);
    w.set(start - 301);
    w.run(6);
    CHECK(w.came("distribute 5"));
    w.set(start - 700);
    w.run(1000);
    CHECK(!w.alerts && w.a.starts + w.b.starts > 20);
  }
  {
    // The loop goes on with the next effect, and an alert is two dozen seconds long.
    World w(start - 605);
    w.run(7);
    CHECK(w.is("alert") && w.a.starts == 1 && w.b.starts == 0);
    w.run(20);
    CHECK(w.is("alert"));
    w.run(7);
    CHECK(w.is("solid") && w.a.starts == 1 && w.b.starts == 1);
  }
  for (const TimeTrust trust : {TimeTrust::Uncertain, TimeTrust::None}) {
    World w(start - 605, trust);
    w.run(400);
    CHECK(!w.alerts);
    if (trust == TimeTrust::None) continue;
    // Someone says what time it is: a minute late is still in time.
    w.set(start - 540);
    w.run(3);
    CHECK(w.came("distribute 9"));
  }
  {
    // A clock that jumps over an alert skips it, and one that jumps back brings it.
    World w(start - 650);
    w.run(10);
    w.set(start - 470);
    w.run(20);
    CHECK(!w.alerts);
    w.set(start - 650);
    w.run(70);
    CHECK(w.came("distribute 10"));
    w.set(start + 86400 * 3);
    w.run(10);
    w.set(start + 7200 - 300);
    w.run(5);
    CHECK(w.came("inspect 5"));
  }
  {
    // Someone sets the clock ahead by mistake, sees both alerts, and corrects it: they come again in time.
    World w(start - 3000);
    w.run(2);
    for (int round = 0; round < 2; round++) {
      w.set(start - 601);
      w.run(28);
      CHECK(w.came("distribute 10"));
      w.set(start - 301);
      w.run(28);
      CHECK(w.came("distribute 5"));
      w.set(start - 3000);
      w.run(2);
      CHECK(!w.alerts);
    }
    // One that came at its real time, before the mistake, doesn't come again.
    w.set(start - 601);
    w.run(28);
    CHECK(w.came("distribute 10"));
    w.set(start + 3600);
    w.run(5);
    w.set(start - 580);
    w.run(200);
    CHECK(!w.alerts);
    w.set(start - 301);
    w.run(4);
    CHECK(w.came("distribute 5"));
  }
  {
    World w(start - 3000);
    // Times that no schedule knows.
    for (const int64_t odd : {int64_t(-5), int64_t(0), int64_t(100), int64_t(UINT32_MAX), int64_t(UINT32_MAX) * 1000}) {
      sim_clock_set(odd * 1000, TimeTrust::Certain);
      w.run(2);
    }
    CHECK(!w.alerts);
  }
}

void screens() {
  const uint32_t start = at(28, 15, 15);
  Plan plan({{1, start - 3600, start - 60, "Before"}, {1, start, start + 3600, "One"}, {2, start, start + 3600, "Two"}});
  for (const uint32_t closed : {60u, 110u, 125u}) {
    // The talks stay open, and the alert comes once they close, unless it's too late.
    World w(start - 610);
    w.run(2);
    w.runner.tap(160, 120);
    for (uint32_t s = 2; s < 10 + closed; s += 4) {
      w.run(4);
      if (w.is("screen")) w.runner.tap(230, 236);
      CHECK(!w.alerts && w.is("screen"));
    }
    w.runner.tap(CLOSE.x, CLOSE.y);
    w.run(1);
    if (w.is("screen")) w.runner.tap(CLOSE.x, CLOSE.y), w.run(1);  // a hall was open
    w.run(1);
    if (closed > 120) CHECK(!w.alerts);
    else CHECK(w.came("distribute 9, fork 9"));
    CHECK(w.a.starts + w.b.starts == (closed > 120 ? 2 : 1));  // straight to it
  }
  {
    // A tap opens the talk that is on the board, even when another one still runs there.
    World w(start - 602);
    w.run(8);
    CHECK(w.came("distribute 10, fork 10"));
    w.runner.tap(10, 10);
    w.run(1);
    CHECK(w.is("screen") && w.talks.view() == View::Hall && w.talks.room() == Room::Distribute && w.talks.shown_talk() == 1);
    w.runner.tap(CLOSE.x, CLOSE.y);
    for (int i = 0; i < 40; i++) {  // at once, and again and again: the board is gone
      if (i < 20) w.runner.tap(300, 200);
      w.run(1);
    }
    CHECK(!w.alerts && !w.is("alert"));
    if (w.is("screen")) w.runner.tap(CLOSE.x, CLOSE.y), w.run(2);
    // The next time, all halls again.
    w.runner.tap(10, 10);
    w.run(1);
    CHECK(w.talks.view() == View::Halls);
  }
  for (const int y : {10, 230}) {
    // At its end, the talk that was tapped. During the opening, all halls.
    World w(start - 602);
    w.run(y == 10 ? 3 : 18);
    CHECK(w.is("alert"));
    w.runner.tap(160, y);
    w.run(1);
    CHECK(w.talks.view() == (y == 10 ? View::Halls : View::Hall));
    if (y == 230) CHECK(w.talks.room() == Room::Fork);
  }
  {
    // A tap while the alert is still being covered: it wasn't seen, so it comes afterwards.
    World w(start - 603);
    w.run(3);
    w.run(1);
    if (w.is("solid")) {
      w.runner.tap(0, 0);
      w.run(2);
      w.runner.tap(CLOSE.x, CLOSE.y);
      w.run(3);
    }
    CHECK(w.came("distribute 10, fork 10"));
  }
}

void several() {
  const uint32_t noon = at(29, 12, 0), midnight = at(28, 24, 0);
  {
    Plan plan({{0, noon + 300, noon + 3600, "Later"}, {4, noon, noon + 3600, "Sooner"}});
    World w(noon - 605);
    w.run(20);
    CHECK(w.came("modify 10"));
    w.run(290);
    CHECK(w.came("modify 5, access 10"));
    w.run(320);
    CHECK(w.came("access 5"));
    w.run(400);
    CHECK(!w.alerts);
  }
  {
    // Ten seconds apart: one after the other.
    Plan plan({{0, noon + 10, noon + 3600, "A"}, {4, noon, noon + 3600, "B"}});
    World w(noon - 605);
    w.run(16);
    CHECK(w.came("modify 10"));
    w.run(20);
    CHECK(w.came("access 10"));
  }
  {
    Plan plan({{0, midnight + 300, midnight + 3600, "A"}, {1, midnight, midnight + 3600, "B"}});
    World w(midnight - 605);
    w.run(20);
    CHECK(w.came("distribute 10"));
    w.run(290);
    CHECK(w.came("distribute 5, access 10"));
    w.run(300);
    CHECK(w.came("access 5"));
  }
  {
    // More at once than any board holds: the first five.
    std::vector<TestTalk> many;
    for (int r = 0; r < 5; r++)
      for (uint32_t k = 0; k < 4; k++) many.push_back({r, noon + k * 7, noon + 3600, "Talk", "", "de"});
    Plan plan(many);
    World w(noon - 602);
    w.run(200);
    CHECK(w.alerts >= 1 && w.alert.shown_count() <= TalkAlert::MOST_TALKS);
  }
}

// What else may want the screen.
void company() {
  const uint32_t start = at(28, 15, 15);
  Plan plan({{1, start, start + 3600, "One"}});
  for (uint32_t lead = 1; lead < 12; lead++) {
    World w(start - 600 - lead);
    for (uint32_t s = 0; s < lead + 3; s++) w.runner.flash(), w.run(1);
    CHECK(w.came("distribute 10") && (!w.text_ended || w.alert_began - w.text_ended > 2000));
    const int texts = w.texts;
    for (int s = 0; s < 8; s++) w.runner.flash(), w.run(1);
    CHECK(w.is("alert") && w.texts == texts);
    w.run(22);
    CHECK(w.texts > texts);  // after it
  }
  {
    // The next effect ends it, and so does what else draws.
    World w(start - 601);
    w.run(6);
    CHECK(w.is("alert"));
    w.runner.next();
    w.run(3);
    CHECK(w.is("solid"));
    w.run(100);
    CHECK(w.came("distribute 10"));
    w.set(start - 301);
    w.run(6);
    CHECK(w.is("alert"));
    w.runner.restart();
    w.run(3);
    CHECK(w.is("solid"));
  }
  for (const uint32_t moment : {1u, 3u, 8u, 13u, 14u}) {
    // The bench takes the arena and the canvas, between two frames of whatever plays, or of the screen.
    World w(start - 601);
    w.run(2 + moment);
    if (moment == 14) w.runner.tap(0, 0), w.run(1);
    for (int effect = 0; effect < 3; effect++) {
      w.runner.restart();
      arena.reset();
      memset(arena.alloc(ARENA_BYTES), 0xFF, ARENA_BYTES);
      std::fill(pixels.begin(), pixels.end(), uint8_t(200));
      w.runner.tap(0, 0);
      w.t += 40;
      sim_clock(w.t);
      w.runner.frame(w.t, clock_now());  // the loop goes on until the next one
    }
    w.runner.restart();
    w.run(3);
    CHECK(w.is("solid"));
  }
  {
    // The WiFi, which borrows the canvas, waits for its end.
    World w(start - 601);
    w.run(4);
    w.runner.lend(true);
    for (int s = 0; s < 19; s++) {
      w.run(1);
      CHECK(w.is("alert") && !w.runner.lent());
    }
    w.run(8);
    CHECK(w.runner.lent());
    w.runner.lend(false);
    w.run(4);
    CHECK(!w.runner.lent() && w.is("solid"));
  }
  {
    // The console asks, whatever the time.
    World w(0, TimeTrust::None);
    w.run(2);
    w.runner.announce(10);
    w.run(3);
    CHECK(w.came("distribute 10"));
    w.run(27);
    w.set(start + 100);
    w.runner.announce(5);
    w.run(3);
    CHECK(w.came("distribute 5"));
  }
}

// A schedule arrives, and the memory of the old one is gone.
void downloads() {
  const uint32_t start = at(28, 15, 15);
  auto old = std::make_unique<Plan>(std::vector<TestTalk>{{1, start, start + 3600, "One"}, {2, start + 600, start + 3600, "Two"}});
  World w(start - 602);
  w.run(8);
  CHECK(w.came("distribute 10"));
  Plan changed({{2, start + 600, start + 3600, "Two"}, {3, start + 60, start + 3600, "One, moved"}});
  old.reset();
  talks_use_schedule(&changed.schedule);
  w.run(300 - 6);
  CHECK(w.came("inspect 10"));
  w.run(66);
  CHECK(w.came("inspect 5"));
  // One without talks means the built-in one.
  w.run(15);
  Schedule none;
  talks_use_schedule(&none);
  w.set(at(27, 10, 50) - 1);
  w.run(5);
  CHECK(w.came("access 10"));
  talks_use_schedule(nullptr);
}

int asked = -1;
void wait_row(int y) {
  CHECK(y >= asked && y < H);
  const size_t from = size_t(asked + 1) * W;
  if (y > asked) CHECK(!memcmp(&pixels[from], &before[from], pixels.size() - from));
  asked = y;
}

// Plays an alert, and holds it to what effects are held to.
void play(TalkAlert& alert, bool strict, uint32_t step = 40) {
  Rng rng(1);
  Canvas canvas{pixels.data()};
  Palette pal;
  pal.reset();
  const Palette fixed = pal;
  arena.reset();
  FrameCtx begin{0, 0, rng, arena};
  alert.start(begin, canvas, pal);
  CHECK(!arena.overflowed);
  for (uint32_t t = 0; t < alert.duration_ms(); t += step) {
    FrameCtx ctx{t, step, rng, arena};
    if (strict) before = pixels, asked = -1, canvas.wait_row = wait_row;
    alert.frame(ctx, canvas, pal);
    canvas.wait_row = nullptr;
    if (strict) {
      const size_t from = size_t(asked + 1) * W;
      CHECK(from >= pixels.size() || !memcmp(&pixels[from], &before[from], pixels.size() - from));
    }
    if (check_failures) return;
  }
  CHECK(!memcmp(pal.rgb565, fixed.rgb565, 32));
}

// The second round is the first one again, but for how it opens.
void rounds() {
  const uint32_t start = at(28, 15, 15);
  for (int talks = 1; talks <= 3; talks++) {
    for (const uint32_t minutes : {10u, 5u}) {
      std::vector<TestTalk> all;
      for (int r = 0; r < talks; r++) all.push_back({r, start, start + 3600, "A title that takes more than one line", "Someone", r ? "en" : "de"});
      Plan plan(all);
      TalkAlert alert;
      CHECK(alert.due({start - minutes * 60, TimeTrust::Certain}) == Interruption::Due::Now);
      Rng rng(1);
      Canvas canvas{pixels.data()};
      Palette pal;
      arena.reset();
      FrameCtx begin{0, 0, rng, arena};
      alert.start(begin, canvas, pal);
      const uint32_t round = alert.duration_ms() / 2;
      std::vector<std::vector<uint8_t>> first;
      for (const uint32_t from : {0u, round}) {
        size_t same = 0;
        for (uint32_t t = 0, i = 0; t < round; t += 40, i++) {
          alert.due({start - minutes * 60 + (from + t) / 1000, TimeTrust::Certain});
          FrameCtx ctx{from + t, 40, rng, arena};
          alert.frame(ctx, canvas, pal);
          if (!from) first.push_back(pixels);
          if (from && t >= 1600) {
            CHECK(first[i] == pixels);
            same++;
          }
        }
        CHECK(!from || same > 200);
      }
    }
  }
  Plan plan({{1, start, start + 3600, "One"}, {2, start, start + 3600, "Two"}});
  {
    // One that comes late: a minute less by the second round, and none less for what the console asked.
    for (const bool by_hand : {false, true}) {
      World w(by_hand ? start - 4000 : start - 545);
      if (by_hand) w.run(1), w.runner.announce(10);
      w.run(8);
      CHECK(w.shown == "distribute 10, fork 10");
      w.run(16);
      CHECK(w.is("alert") && w.came(by_hand ? "distribute 10, fork 10" : "distribute 9, fork 9"));
    }
  }
  // A tap opens the talk that's on the board, in both rounds alike.
  const auto tapped = [&](uint32_t from, uint32_t ms, int y) {
    TalkAlert alert;
    alert.due({start - 600, TimeTrust::Certain});
    Rng rng(1);
    Canvas canvas{pixels.data()};
    Palette pal;
    arena.reset();
    FrameCtx begin{0, 0, rng, arena};
    alert.start(begin, canvas, pal);
    for (uint32_t t = 0; t <= from * (alert.duration_ms() / 2) + ms; t += 20) {
      FrameCtx ctx{t, 20, rng, arena};
      alert.frame(ctx, canvas, pal);
    }
    TalksScreen talks;
    alert.tapped(160, y);
    arena.reset();
    FrameCtx ctx{0, 0, rng, arena};
    talks.open(ctx, canvas, pal, {start - 580, TimeTrust::Certain});
    return talks.view() == View::Halls ? -1 : int(talks.room());
  };
  for (const uint32_t round : {0u, 1u}) {
    CHECK(tapped(round, 1000, 200) == -1);
    CHECK(tapped(round, 4000, 200) == 1 && tapped(round, 9000, 10) == 2);
    CHECK(tapped(round, 15000, 10) == 1 && tapped(round, 15000, 200) == 2);
  }
}

// Every second of a day with the real schedule: each talk 10 and 5 minutes before, once, in full.
void one_day(int day) {
  const Schedule& s = talks_schedule();
  std::map<std::tuple<int, uint32_t, int>, int> seen;
  const uint32_t from = at(day, 6, 0), to = at(day + 1, 6, 0);
  TalkAlert alert;
  size_t alerts = 0;
  uint32_t longest = 0;
  for (uint32_t now = from; now < to; now++) {
    if (alert.due({now, TimeTrust::Certain}) != Interruption::Due::Now) continue;
    play(alert, alerts++ % 6 == 0, 200);
    CHECK(alert.shown_count() > 0 && alert.shown_count() <= 3 && !alert.cramped());
    const uint32_t ms = alert.duration_ms();
    longest = std::max(longest, ms);
    if (ms < 23800 || ms > 40000) printf("%d talks take %u ms\n", alert.shown_count(), unsigned(ms)), check_failures++;
    for (int i = 0; i < alert.shown_count(); i++) {
      const TalkAlert::Shown& a = alert.shown(i);
      CHECK(now == a.start - a.minutes * 60u && (!i || a.start >= alert.shown(i - 1).start));
      seen[{int(a.room), a.start, a.minutes}]++;
    }
    if (check_failures) return;
  }
  size_t talks = 0;
  for (int r = 0; r < kRooms; r++) {
    for (int i = 0; i < s.count(Room(r)); i++) {
      const uint32_t start = s.talk(Room(r), i).start;
      if (start < from || start >= to) continue;
      talks++;
      CHECK((seen[{r, start, 10}] == 1 && seen[{r, start, 5}] == 1));
    }
  }
  CHECK(talks > 10 && seen.size() == talks * 2);
  printf("December %d: %zu talks in %zu alerts, of at most %u ms\n", day, talks, alerts, unsigned(longest));
}

// Texts that are hard to fit.
void odd_texts() {
  const uint32_t noon = at(29, 12, 0);
  const auto repeat = [](const std::string& s, size_t bytes) {
    std::string out;
    while (out.size() + s.size() <= bytes) out += s;
    return out;
  };
  for (const std::string& text :
       {std::string(255, 'W'), std::string(255, ' '), std::string(255, 'i'), repeat("i ", 255), repeat("eleven char ", 255), repeat("-/", 255),
        repeat("\u00e4\u00df\u00ff", 255), repeat("\u015f\u017c\u0141 \u20ac\u2014\u2026", 255), repeat("\u4e2d\u6587 ", 255), repeat("\U0001F600", 255),
        repeat("\u00ad\u200b", 255), std::string("x"), std::string(19, 'a') + " " + std::string(20, 'b') + " " + std::string(21, 'c')}) {
    for (int talks = 1; talks <= 5; talks++) {
      std::vector<TestTalk> all;
      for (int r = 0; r < talks; r++) all.push_back({r, noon, noon + 3600, text, r % 2 ? text : "", r % 2 ? "de" : "en"});
      Plan plan(all);
      TalkAlert alert;
      alert.ask(talks % 2 ? 5 : 88);
      CHECK(alert.due({noon - 5000, TimeTrust::Certain}) == Interruption::Due::Now);
      play(alert, talks == 2, 60);
      CHECK(alert.shown_count() == talks);
    }
  }
}

template <typename Part>
void start(Part part) {
  fflush(stdout);
  if (fork()) return;
  part();
  arena.reset();
  fflush(stdout);
  _exit(check_result());
}

}  // namespace

int main() {
  // Each in a process of its own, as together they take a while.
  start(timing);
  start(rounds);
  start(screens);
  start(several);
  start(company);
  start(downloads);
  start(odd_texts);
  for (int day = 27; day <= 30; day++) start([day] { one_day(day); });
  for (int status; wait(&status) > 0;) CHECK(status == 0);
  return check_result();
}
