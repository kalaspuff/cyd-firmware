// A person with a finger, for the tests of the talks screens: a Bench draws them, taps them at
// their targets, and moves the time.
#pragma once
#include <algorithm>
#include <string>
#include <vector>

#include "../sim/clock.h"
#include "schedule_file.h"
#include "ui/talks.h"

namespace {

using namespace schedule;
using View = TalksScreen::View;

constexpr uint32_t at(int day, int hour, int minute) {
  return uint32_t(int64_t(kEventBegin) + (day - 27) * 86400 + hour * 3600 + minute * 60);
}

[[maybe_unused]] constexpr uint8_t HALLS[kRooms] = {color::Green, color::Yellow, color::Pink, color::Teal, color::Lavender};

constexpr uint8_t RED = 16, GOLD = 17;  // only the flag of a talk in German has them
constexpr int FLAG = 45;                // pixels of each

struct Spot {
  int x, y;
};
[[maybe_unused]] constexpr Spot CLOSE{300, 14}, BACK{20, 14}, CLOCK{230, 14}, SET{160, 222};
[[maybe_unused]] constexpr Spot row(int r) { return {200, 50 + r * 42}; }
[[maybe_unused]] constexpr Spot day(int d) { return {38 + (d - 27) * 81, 50}; }
constexpr int COLUMN[4] = {37, 115, 205, 283};
[[maybe_unused]] constexpr Spot plus(int i) { return {COLUMN[i], 92}; }
[[maybe_unused]] constexpr Spot minus(int i) { return {COLUMN[i], 180}; }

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
    // Every pixel is ours: a fixed color, or one of the flag's.
    if (open) CHECK(*std::max_element(pixels.begin(), pixels.end()) <= GOLD);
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

}  // namespace
