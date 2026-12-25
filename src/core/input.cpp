#include "core/input.h"

#include "core/canvas.h"

namespace {
int scale(int raw, int from, int to, int size) {
  const int v = (raw - from) * size / (to - from);
  return v < 0 ? 0 : v >= size ? size - 1 : v;
}
int distance(int a, int b) { return a > b ? a - b : b - a; }
}  // namespace

bool TouchCalibration::valid() const {
  auto ok = [](int v) { return v >= 0 && v < 4096; };
  return ok(left) && ok(right) && ok(top) && ok(bottom) && distance(left, right) >= 1000 && distance(top, bottom) >= 1000;
}

void TouchCalibration::to_screen(int raw_x, int raw_y, bool flipped, int& x, int& y) const {
  x = scale(raw_x, left, right, W);
  y = scale(raw_y, top, bottom, H);
  if (flipped) x = W - 1 - x, y = H - 1 - y;
}

bool TapDetector::sample(bool down, int x, int y) {
  if (held_) {  // wait for the finger to go
    count_ = down ? 0 : count_ + 1;
    if (count_ >= UP) held_ = false, count_ = 0;
    return false;
  }
  if (!down) {
    count_ = 0;
    return false;
  }
  if (count_ && (distance(x, last_x_) > STEADY || distance(y, last_y_) > STEADY)) count_ = 0;
  if (!count_) sum_x_ = sum_y_ = 0;
  last_x_ = x, last_y_ = y;
  sum_x_ += x, sum_y_ += y;
  if (++count_ < DOWN) return false;
  raw_x = sum_x_ / DOWN, raw_y = sum_y_ / DOWN;
  held_ = true, count_ = 0;
  return true;
}

Press ButtonDetector::sample(bool down, uint32_t now_ms) {
  const uint32_t held = now_ms - since_;
  if (down != down_) {
    const bool fresh = !done_;
    down_ = down, since_ = now_ms, done_ = !down;
    return !down && fresh && held >= DEBOUNCE_MS ? Press::Short : Press::None;
  }
  if (!down || done_ || held < LONG_MS) return Press::None;
  done_ = true;
  return Press::Long;
}
