#include <cstdlib>
#include <initializer_list>

#include "check.h"
#include "core/input.h"
#include "core/rng.h"
#include "touch_recording.h"

namespace {

// What the panel reads when nobody touches it.
constexpr TouchSample NOBODY{40, 4095, 110};

// The version that Carl Oscar tried on the real board and found easy to hit with.
struct Preview {
  int run = 0, up = 0, x = 0, y = 0, last_x = 0, last_y = 0;
  bool held = false;
  bool sample(const TouchSample& s) {
    if (s.pressure < 150) {
      run = 0;
      if (held && ++up >= 10) held = false;
      return false;
    }
    up = 0;
    if (held) return false;
    if (run && abs(s.x - last_x) <= 400 && abs(s.y - last_y) <= 400) {
      x = (s.x + last_x) / 2, y = (s.y + last_y) / 2, run = 0;
      return held = true;
    }
    run = 1, last_x = s.x, last_y = s.y;
    return false;
  }
};

// The recorded tap as the device would have read it, polling every `step` ms from `phase` on.
struct Replay {
  int taps = 0, contacts = 0, x = -1, y = -1;
  int ms = -1, preview_ms = -1;
  bool same_place = false;
  Replay(int tap, int step, int phase) {
    TapDetector detector;
    Preview preview;
    const TouchCalibration edges;
    for (int t = phase; t < 700; t += step) {
      TouchSample now = NOBODY;
      for (const RecordedSample& r : TAP_SAMPLES)
        if (r.tap == tap && t >= r.ms && t < r.ms + 8) now = {touch_pressure(r.z1, r.z2), r.x, r.y};
      if (detector.sample(now, uint32_t(t))) {
        taps++, ms = t;
        edges.to_screen(detector.contact.x, detector.contact.y, false, x, y);
      }
      if (preview.sample(now)) preview_ms = t, same_place = preview.x == detector.contact.x && preview.y == detector.contact.y;
      contacts += detector.ended;
    }
  }
};

void recorded_taps() {
  int worst = 0;
  for (int tap = 0; tap < 12; tap++) {
    // As it was recorded, and every 5 ms as the device polls, whenever the finger comes.
    for (int step : {8, 5}) {
      for (int phase = 0; phase < (step == 8 ? 1 : step); phase++) {
        const Replay r(tap, step, phase);
        const int dx = r.x - TAP_AIMS[tap][0], dy = r.y - TAP_AIMS[tap][1];
        if (r.taps != 1 || r.contacts != 1 || dx * dx + dy * dy > 25 * 25 ||
            r.ms != r.preview_ms || !r.same_place) {
          printf("tap %d every %d ms from %d: %d taps, %d contacts, after %d ms rather than %d, off by %d,%d\n", tap, step, phase,
                 r.taps, r.contacts, r.ms, r.preview_ms, dx, dy);
          check_failures++;
        }
        if (dx * dx + dy * dy > worst) worst = dx * dx + dy * dy;
        if (step == 8) printf("tap %2d off by %+3d,%+3d\n", tap, dx, dy);
      }
    }
  }
  int px = 0;
  while (px * px < worst) px++;
  printf("recorded taps: at most %d px off\n", px);
}

void taps() {
  TapDetector detector;
  int count = 0, ends = 0;
  uint32_t now = 0xFFFFFFF0;  // wraps
  auto feed = [&](int n, int pressure, int x, int y) {
    while (n--) {
      count += detector.sample({pressure, x, y}, now);
      ends += detector.ended;
      now += 5;
    }
  };
  auto lift = [&] { feed(20, NOBODY.pressure, NOBODY.x, NOBODY.y); };

  // Nobody there, for ten minutes, with now and then a stray sample of any pressure anywhere.
  Rng rng(5);
  for (int i = 0; i < 120000; i++) {
    if (rng.below(50) == 0) {
      feed(1, rng.range(0, 4000), rng.range(0, 4095), rng.range(0, 4095));
      feed(1, 0, 0, 0);
    } else {
      feed(1, rng.range(0, 90), rng.below(2) ? 4095 : 0, rng.range(0, 300));
    }
  }
  CHECK(count == 0);
  feed(100, 3000, 4095, 0);  // pressed, but nowhere
  feed(100, 4095, 0, 0);
  CHECK(count == 0);
  lift();

  ends = 0;
  feed(1, 500, 1000, 1000);  // a single one
  CHECK(count == 0);
  lift();
  CHECK(count == 0 && ends == 1 && !detector.contact.counted && detector.contact.samples == 1 && detector.contact.pressure == 500);

  feed(2, 150, 1000, 1000);  // light and short
  CHECK(count == 1);
  lift();
  CHECK(count == 1 && ends == 2 && detector.contact.counted && detector.contact.samples == 2);

  feed(200, 2000, 1000, 2000);  // held
  CHECK(count == 2 && detector.contact.x == 1000 && detector.contact.y == 2000);
  feed(9, 0, 0, 0);  // the finger bounces
  feed(20, 2000, 1500, 2000);
  CHECK(count == 2 && ends == 2);
  lift();
  CHECK(ends == 3 && detector.contact.x == 1000 && detector.contact.samples == 220);

  feed(50, 130, 1000, 1000);  // too light to count, but it shows
  lift();
  CHECK(count == 2 && ends == 4 && !detector.contact.counted && detector.contact.pressure == 130);

  for (int i = 0; i < 20; i++) feed(1, 1000, i & 1 ? 500 : 3000, 1000);  // jumps about
  lift();
  CHECK(count == 2);

  feed(1, 160, 900, 900);
  feed(5, 900, 1300, 1000);
  CHECK(count == 3 && detector.contact.x == 1100 && detector.contact.y == 950);
  lift();
}

}  // namespace

int main() {
  TouchCalibration cal;
  int x, y;
  CHECK(cal.valid());
  cal.to_screen(107, 422, false, x, y);
  CHECK(x == 0 && y == 0);
  cal.to_screen(4095, 4095, false, x, y);
  CHECK(x == 319 && y == 239);
  cal.to_screen(107, 422, true, x, y);
  CHECK(x == 319 && y == 239);
  cal.to_screen(1904, 2014, false, x, y);
  CHECK(x == 160 && y == 120);
  const TouchCalibration mirrored{3700, 200, 3800, 240};
  mirrored.to_screen(3700, 240, false, x, y);
  CHECK(mirrored.valid() && x == 0 && y == 239);
  CHECK(!(TouchCalibration{200, 200, 0, 4000}.valid()) && !(TouchCalibration{-1, 4000, 0, 4000}.valid()));

  recorded_taps();
  taps();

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
