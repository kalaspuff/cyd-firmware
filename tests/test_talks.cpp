// Drives the talks screens with taps and times, as a person with a finger would.
#include "core/runner.h"
#include "net/net.h"
#include "talks_bench.h"

namespace {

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
      {2, at(27, 12, 0), at(27, 12, 40), "One", "Ada", "de"},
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
        if (r == 0 && x == 317 && y < 44) continue;  // the cross reaches down there
        b.tap({x, y + r * 42});
        CHECK(b.talks.view() == View::Hall && b.talks.room() == Room(r));
        CHECK(b.pixel(52, 1) == HALLS[r]);
        b.tap(x == 160 ? Spot{120, 14} : BACK);  // the hall's name goes back too
        CHECK(b.talks.view() == View::Halls);
        CHECK(b.pixel(0, 31 + r * 42) == HALLS[r]);
      }
    }
  }
  // Nothing happens beside a target.
  b.tap(row(0));
  b.tap({160, 90});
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

// Back and close reach far past what is drawn, to the corners, and win over what lies there.
void test_corners(Bench& b) {
  for (const Spot s : {Spot{319, 0}, Spot{249, 1}, Spot{319, 43}, Spot{249, 43}}) {
    b.start(at(27, 12, 10));
    b.tap(s);
    CHECK(!b.open);
  }
  for (const Spot s : {Spot{319, 0}, Spot{245, 1}, Spot{319, 55}, Spot{245, 55}}) {
    b.start(at(27, 12, 10));
    b.tap(row(1));
    b.tap(s);
    CHECK(!b.open);
  }
  for (const Spot s : {Spot{0, 0}, Spot{79, 0}, Spot{0, 55}, Spot{79, 55}}) {
    b.start(at(27, 12, 10));
    b.tap(row(1));
    b.tap(s);
    CHECK(b.talks.view() == View::Halls);
  }
  // Between the clock and the cross lies a gap that does nothing.
  b.start(at(27, 12, 10));
  b.tap({244, 14});
  CHECK(b.open && b.talks.view() == View::Halls);
  b.tap(row(1));
  b.tap({241, 14});
  CHECK(b.open && b.talks.view() == View::Hall);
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

  // How far along: the bar at the lower edge of the hall's tag fills up.
  int before = 0;
  for (const int minute : {5, 20, 40, 59}) {
    b.jump(at(27, 13, minute));
    const int filled = b.count(color::Green, 1, 65, 76, 4);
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

// The flags in a part of the screen, each of them whole.
int flags(const Bench& b, int x, int y, int w, int h) {
  const int red = b.count(RED, x, y, w, h);
  CHECK(red % FLAG == 0 && b.count(GOLD, x, y, w, h) == red);
  return red / FLAG;
}

// An evening with one talk on, and four halls that wait: each says what comes next.
void test_waiting(Bench& b) {
  const Bytes file = schedule_file({
      {0, at(28, 20, 40), at(28, 21, 20), "Soon"},
      {1, at(28, 20, 0), at(28, 21, 0), "The one that runs"},
      {2, at(28, 20, 0), at(28, 20, 1), "Before"},
      {2, at(29, 11, 0), at(29, 12, 0), "Tomorrow"},
      {3, at(28, 22, 5), at(28, 22, 45), "In two hours"},
      {4, at(28, 11, 0), at(28, 12, 0), "The last in English"},
  });
  Schedule s;
  CHECK(s.open(file.data(), file.size()) == Error::None);
  talks_use_schedule(&s);
  b.start(at(28, 20, 5));
  for (int r = 0; r < kRooms; r++) {
    const int y = 30 + r * 42;
    // Only the running talk has a filled tag and a white title. A hall that waits says first when,
    // and then what.
    CHECK((b.count(HALLS[r], 0, y, 78, 19) > 78 * 19 / 2) == (r == 1));
    CHECK((b.count(color::Light, 83, y, 230, 42) > 0) == (r == 1));
    CHECK(b.count(HALLS[r], 83, r == 1 || r == 4 ? y + 29 : y, 230, 13) > 60);
    CHECK(r == 1 || b.count(color::Sage, 83, y + 9, 230, 19) > 40);
  }
  CHECK(flags(b, 0, 0, W, H) == 0);
  const int talks[] = {0, 0, 1, 0, -1};
  for (int r = 0; r < kRooms; r++) {
    b.tap(row(r));
    CHECK(b.talks.shown_talk() == talks[r]);
    b.tap(BACK);
  }
  talks_use_schedule(nullptr);
}

// The flag is wherever a talk in German is, and nowhere else.
void test_flag(Bench& b) {
  const Bytes file = schedule_file({
      {0, at(30, 13, 0), at(30, 14, 0), "English first"},
      {0, at(30, 14, 30), at(30, 15, 30), "Security Nightmares", "Ron", "de"},
      {0, at(30, 15, 45), at(30, 16, 15), "Closing Ceremony", "", "de"},
      {1, at(30, 14, 30), at(30, 15, 30), "Nothing said", "", ""},
      {2, at(30, 14, 30), at(30, 15, 30), "French", "", "fr"},
  });
  Schedule s;
  CHECK(s.open(file.data(), file.size()) == Error::None);
  talks_use_schedule(&s);
  b.start(at(30, 13, 30));
  CHECK(flags(b, 83, 30, 237, 28) == 0 && flags(b, 83, 59, 237, 13) == 1 && flags(b, 0, 72, W, H - 72) == 0);
  b.jump(at(30, 14, 10));  // waiting for it
  CHECK(flags(b, 83, 30, 237, 28) == 1 && flags(b, 0, 0, W, H) == 1);
  b.jump(at(30, 15, 0));  // now, and the next one too
  CHECK(flags(b, 83, 30, 237, 28) == 1 && flags(b, 83, 59, 237, 13) == 1 && flags(b, 0, 72, W, H - 72) == 0);
  CHECK(b.pal.rgb565[RED] == Palette::pack(0xDD, 0, 0) && b.pal.rgb565[GOLD] == Palette::pack(0xFF, 0xCC, 0));
  b.tap(row(0));
  CHECK(flags(b, 0, 30, W, 30) == 1 && flags(b, 0, 60, W, H - 60) == 1);
  b.tap(BACK);
  b.tap(row(2));
  CHECK(flags(b, 0, 0, W, H) == 0);
  talks_use_schedule(nullptr);

  // It never costs a title anything: at every length, as much of it shows as without a flag.
  std::string title;
  for (int n = 0; title.size() < 90; n++) {
    title += n % 7 == 6 ? ' ' : char('a' + n * 5 % 26);
    if (title.back() == ' ') continue;
    int now_ink[2] = {}, next_ink[2] = {}, list_ink[2] = {}, now_flags = 0, next_flags = 0;
    bool large = false;
    for (int de = 0; de < 2; de++) {
      const std::string language = de ? "de" : "en";
      const Bytes one = schedule_file({{1, at(27, 11, 0), at(27, 13, 0), title, "", language}, {1, at(27, 23, 0), at(28, 1, 0), title, "", language}});
      Schedule t;
      CHECK(t.open(one.data(), one.size()) == Error::None);
      talks_use_schedule(&t);
      b.start(at(27, 11, 30));
      const int border = de * 52;  // the flag's light pixels
      now_flags = flags(b, 0, 72, 78, 41) + flags(b, 83, 72, 237, 29);
      if (!de) large = b.count(color::Light, 83, 78, 231, 1) > 0 && title.size() < 22;
      now_ink[de] = b.count(color::Light, 83, 72, 231, 29) - (flags(b, 83, 72, 231, 29) ? border : 0);
      next_flags = flags(b, 83, 101, 237, 13);
      next_ink[de] = b.count(color::Sage, 83, 101, 237, 13);
      b.wait(3000);
      if (de) CHECK(next_flags + flags(b, 83, 101, 237, 13) >= 1);
      b.tap(row(1));
      CHECK(b.talks.view() == View::Hall);
      CHECK(flags(b, 0, 0, W, H) == 2 * de);
      list_ink[de] = b.count(color::Sage, 0, 200, W, 40);
      talks_use_schedule(nullptr);
    }
    CHECK(now_flags == 1);
    // What needs more than two lines rolls, and what was cut anyway may be cut earlier.
    if (!large && title.size() <= 60) CHECK(now_ink[0] == now_ink[1]);
    if (title.size() <= 26) CHECK(next_ink[0] == next_ink[1]);
    if (title.size() <= 60) CHECK(list_ink[0] == list_ink[1]);
  }
}

// Whether a line of text ends in the dots of an ellipsis: ink in its lowest rows only.
bool ends_in_ellipsis(const Bench& b, uint8_t c, int top) {
  int right = W - 7;
  while (right > 83 && !b.count(c, right, top, 1, 12)) right--;
  return b.count(c, right - 6, top, 7, 8) == 0 && b.count(c, right - 6, top + 8, 7, 2) >= 8;
}

// A title that goes on says so, on every page but the last.
void test_long_titles(Bench& b) {
  const std::string title =
      "Have you tried turning it off and on again? The rising threat of destructive embedded wiper malware against critical infrastructure here";
  const Bytes file = schedule_file({{0, at(27, 11, 0), at(27, 12, 0), title},
                                    {1, at(27, 11, 0), at(27, 12, 0), "Two lines are enough for this title, all of it"},
                                    {2, at(27, 13, 0), at(27, 14, 0), title}});
  Schedule s;
  CHECK(s.open(file.data(), file.size()) == Error::None);
  talks_use_schedule(&s);
  b.start(at(27, 11, 30));
  CHECK(ends_in_ellipsis(b, color::Light, 46));
  CHECK(!ends_in_ellipsis(b, color::Light, 88));
  CHECK(ends_in_ellipsis(b, color::Sage, 114 + 29));
  b.wait(5000);
  CHECK(ends_in_ellipsis(b, color::Light, 46));
  b.wait(3000);
  CHECK(!ends_in_ellipsis(b, color::Light, 46) && !ends_in_ellipsis(b, color::Light, 33));
  talks_use_schedule(nullptr);
}

void test_empty(Bench& b) {
  Schedule none;
  talks_use_schedule(&none);  // a download that holds nothing: rather the built-in talks
  b.start(at(27, 6, 0));
  b.tap(row(0));
  CHECK(b.talks.shown_talk() == 0);
  talks_use_schedule(nullptr);
}

void test_clock(Bench& b) {
  // Unknown: it asks, and closing goes back to the effects without showing any talks.
  b.start(0, TimeTrust::None);
  CHECK(b.talks.view() == View::Clock);
  b.tap(BACK);
  CHECK(b.talks.view() == View::Clock);
  // It shows nothing like a real time, and takes none until the day and every digit are chosen.
  const auto refused = [&] {
    b.tap(SET);
    return b.talks.view() == View::Clock && clock_now().trust == TimeTrust::None && b.pixel(4, 236) == color::Dark;
  };
  CHECK(refused());
  b.tap(day(28));
  for (int i = 0; i < 4; i++) {
    CHECK(refused());
    CHECK(b.count(color::Light, COLUMN[i] - 20, 116, 40, 12) == 0);  // a dash
    b.tap(minus(i));  // from no digit to the highest one
    CHECK(b.count(color::Light, COLUMN[i] - 20, 116, 40, 12) > 0);
  }
  b.tap(SET);
  CHECK(b.talks.view() == View::Halls && clock_now().trust == TimeTrust::Certain);
  CHECK(clock_now().unix_s == at(28, 23, 59));
  b.start(0, TimeTrust::None);
  set_digits(b, {1, 1, 1, 1});  // 00:00, but on which day?
  CHECK(refused());

  // Every day and digit, both ways round.
  for (int d = 27; d <= 30; d++) {
    b.start(0, TimeTrust::None);
    b.tap(day(d));
    set_digits(b, {-1, -3, -5, 8});  // after 2, the ones of the hour go 3, 2, 1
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

  // It says so when the time may come by itself, and that somebody waits for it; not once it's certain.
  net::set_looking(true);
  for (const TimeTrust trust : {TimeTrust::None, TimeTrust::Uncertain, TimeTrust::Certain}) {
    b.start(at(27, 12, 0), trust);
    if (trust != TimeTrust::None) b.tap(CLOCK);
    CHECK(b.talks.view() == View::Clock && (b.count(color::Sage, 0, 0, 268, 32) > 100) == (trust != TimeTrust::Certain));
  }
  net::set_looking(false);

  // The time arrives over WiFi while it asks.
  b.start(0, TimeTrust::None);
  clock_set(int64_t(at(27, 12, 0)) * 1000);
  b.wait(20);
  CHECK(b.talks.view() == View::Halls);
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
  test_waiting(b);
  test_flag(b);
  test_corners(b);
  test_long_titles(b);
  test_empty(b);

  talks_use_schedule(nullptr);

  // In the loop: a tap opens it over an effect, and it goes back to one.
  sim_clock(0);
  sim_clock_set(int64_t(at(27, 14, 20)) * 1000, TimeTrust::Certain);
  Runner runner(b.canvas, b.arena, 1);
  const auto run = [&](uint32_t from, uint32_t to) {
    for (uint32_t t = from; t < to; t += 40) sim_clock(t), runner.frame(t, clock_now());
  };
  run(0, 1000);
  const auto showing = [&] { return std::string(runner.playing()) == "screen"; };
  runner.tap(160, 120);
  run(1000, 1080);
  runner.tap(CLOSE.x, CLOSE.y);  // the second half of a double tap
  run(1080, 20000);
  CHECK(showing());
  run(20000, 27000);
  CHECK(!showing());
  runner.tap(160, 120);
  run(27000, 27400);
  runner.tap(CLOSE.x, CLOSE.y);
  run(27400, 27480);
  CHECK(!showing());
  runner.tap(CLOSE.x, CLOSE.y);  // again: this doesn't open it anew
  run(27480, 27800);
  CHECK(!showing());
  runner.tap(CLOSE.x, CLOSE.y);
  run(27800, 27880);
  CHECK(showing());
  return check_result();
}
