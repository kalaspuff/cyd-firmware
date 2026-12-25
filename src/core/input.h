// Turns samples of the touch panel and the button into taps and presses.
#pragma once
#include <cstdint>

// What the touch panel reads at the edges of the screen when the picture isn't flipped.
struct TouchCalibration {
  int16_t left = 200, right = 3700, top = 240, bottom = 3800;

  bool valid() const;
  void to_screen(int raw_x, int raw_y, bool flipped, int& x, int& y) const;  // clamped to the canvas
};

// Feed it a sample every 10 ms or so. A tap counts as soon as the finger is down for good, once
// until it is lifted.
struct TapDetector {
  // True when this sample completes a tap; raw_x and raw_y then hold where.
  bool sample(bool down, int x, int y);
  int raw_x = 0, raw_y = 0;

 private:
  static constexpr int DOWN = 3, UP = 5;  // samples in a row
  static constexpr int STEADY = 250;      // of 4096, between two samples
  int count_ = 0, sum_x_ = 0, sum_y_ = 0, last_x_ = 0, last_y_ = 0;
  bool held_ = false;
};

enum class Press : uint8_t { None, Short, Long };

// A long press counts while the button is still down, a short one once it is up again.
struct ButtonDetector {
  Press sample(bool down, uint32_t now_ms);

 private:
  static constexpr uint32_t DEBOUNCE_MS = 30, LONG_MS = 800;
  uint32_t since_ = 0;
  bool down_ = false, done_ = true;
};
