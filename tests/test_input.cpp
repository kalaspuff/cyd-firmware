#include "check.h"
#include "core/input.h"

int main() {
  TouchCalibration cal;
  int x, y;
  CHECK(cal.valid());
  cal.to_screen(200, 240, false, x, y);
  CHECK(x == 0 && y == 0);
  cal.to_screen(4095, 4095, false, x, y);
  CHECK(x == 319 && y == 239);
  cal.to_screen(200, 240, true, x, y);
  CHECK(x == 319 && y == 239);
  cal.to_screen(1950, 2020, false, x, y);
  CHECK(x == 160 && y == 120);
  const TouchCalibration mirrored{3700, 200, 3800, 240};
  mirrored.to_screen(3700, 240, false, x, y);
  CHECK(mirrored.valid() && x == 0 && y == 239);
  CHECK(!(TouchCalibration{200, 200, 0, 4000}.valid()) && !(TouchCalibration{-1, 4000, 0, 4000}.valid()));

  TapDetector taps;
  int count = 0;
  auto feed = [&](int n, bool down, int px, int py) {
    while (n--) count += taps.sample(down, px, py);
  };
  feed(2, true, 1000, 1000);  // too short
  feed(1, false, 0, 0);
  CHECK(count == 0);
  feed(100, true, 1000, 2000);  // held
  CHECK(count == 1 && taps.raw_x == 1000 && taps.raw_y == 2000);
  feed(3, false, 0, 0);  // the finger bounces
  feed(20, true, 1000, 2000);
  CHECK(count == 1);
  feed(5, false, 0, 0);
  for (int i = 0; i < 20; i++) feed(1, true, i & 1 ? 500 : 3000, 1000);  // jumps about
  CHECK(count == 1);
  feed(3, true, 1200, 1000);
  CHECK(count == 2 && taps.raw_x == 1200);

  ButtonDetector button;
  int shorts = 0, longs = 0;
  uint32_t now = 0xFFFFFE00;  // wraps
  auto hold = [&](uint32_t ms, bool down) {
    for (uint32_t t = 0; t < ms; t += 10, now += 10) {
      const Press p = button.sample(down, now);
      shorts += p == Press::Short, longs += p == Press::Long;
    }
  };
  hold(100, false);
  hold(10, true);  // a bounce
  hold(100, false);
  CHECK(!shorts && !longs);
  hold(200, true);
  hold(100, false);
  CHECK(shorts == 1 && !longs);
  hold(3000, true);
  CHECK(shorts == 1 && longs == 1);
  hold(100, false);
  CHECK(shorts == 1 && longs == 1);
  return check_result();
}
