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

bool TapDetector::sample(const TouchSample& s, uint32_t now_ms) {
  ended = false;
  // A panel that nobody touches reads a position at the very end of its range.
  const bool nowhere = s.x <= 0 || s.x >= 4095 || s.y <= 0 || s.y >= 4095;
  if (nowhere || s.pressure < (touched_ && contact.counted ? PRESS : NOTICE)) {
    good_ = false;
    if (touched_ && ++up_ >= UP) touched_ = false, ended = true;
    return false;
  }

  if (!touched_) {
    touched_ = true, good_ = false, began_ms_ = now_ms;
    contact = {};
  }
  up_ = 0;
  contact.samples++;
  contact.ms = now_ms - began_ms_;
  const bool firmest = s.pressure > contact.pressure;
  if (firmest) contact.pressure = s.pressure;
  if (contact.counted) return false;
  if (firmest) contact.x = s.x, contact.y = s.y;

  const bool good = s.pressure >= PRESS;
  if (good && good_ && distance(s.x, last_x_) <= STEADY && distance(s.y, last_y_) <= STEADY) {
    contact.counted = true;
    contact.x = (s.x + last_x_) / 2, contact.y = (s.y + last_y_) / 2;
    return true;
  }
  good_ = good, last_x_ = s.x, last_y_ = s.y;
  return false;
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
