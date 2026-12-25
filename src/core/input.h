// Turns samples of the touch panel and the button into taps and presses.
#pragma once
#include <cstdint>

// What the touch panel reads at the edges of the screen when the picture isn't flipped. The
// defaults fit taps that were recorded on the real board (tests/touch_recording.h).
struct TouchCalibration {
  int16_t left = 107, right = 3700, top = 422, bottom = 3604;

  bool valid() const;
  bool operator==(const TouchCalibration& o) const {
    return left == o.left && right == o.right && top == o.top && bottom == o.bottom;
  }
  void to_screen(int raw_x, int raw_y, bool flipped, int& x, int& y) const;  // clamped to the canvas
};

// One reading of the panel. A finger in the middle presses with about 2500, a light one near the
// right edge with 250 to 500. Nobody is about 40, with a position at the end of the range.
struct TouchSample {
  int pressure, x, y;
};

// The pressure from the panel's two measurements. All zeros is a chip that doesn't answer.
inline int touch_pressure(int z1, int z2) { return z1 < 8 ? 0 : z1 + 4095 - z2; }

// Feed it a sample every 5 ms. The second good one in a row is a tap, halfway between the two, and
// then none is until the finger was gone for ten. Carl Oscar found these values easy to hit with on
// the real board: anything stricter must still catch the recorded taps as early.
struct TapDetector {
  // All that happened from the first touch until the finger was gone, to see why one didn't count.
  struct Contact {
    bool counted;  // it was a tap
    int x, y;      // of the tap, or else of the firmest sample, as the panel reads it
    int pressure;  // at most
    int samples;   // with a finger
    uint32_t ms;   // from the first to the last of them
  };

  bool sample(const TouchSample& s, uint32_t now_ms);  // true when this one completes a tap, at contact.x and y
  bool ended = false;                                  // whether this one ended the contact
  Contact contact{};

 private:
  static constexpr int PRESS = 150;   // the least that counts
  static constexpr int NOTICE = 100;  // the least that makes a contact, which a tap needs more for
  static constexpr int STEADY = 400;  // of 4096, between the two samples
  static constexpr int UP = 10;       // samples in a row

  bool touched_ = false, good_ = false;  // good_: the last sample could be the first of a tap
  int up_ = 0, last_x_ = 0, last_y_ = 0;
  uint32_t began_ms_ = 0;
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
