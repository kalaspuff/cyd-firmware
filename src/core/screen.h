// What a tap opens over the effects, and what it knows about the time.
#pragma once
#include <cstdint>

#include "core/effect.h"

enum class TimeTrust : uint8_t {
  None,       // nobody ever set the clock
  Uncertain,  // restored after a power cut, so it's behind by as long as the power was off
  Certain,
};

struct WallTime {
  int64_t unix_s = 0;  // UTC
  TimeTrust trust = TimeTrust::None;
};

struct Screen {
  // The canvas and the palette still show the effect, so that the screen can draw over it. The
  // arena is the screen's until it closes. t_ms counts from here.
  virtual void open(FrameCtx&, Canvas&, Palette&, const WallTime&) = 0;
  // Returns false to close: the loop goes on with the next effect.
  virtual bool frame(FrameCtx&, Canvas&, Palette&, const WallTime&) = 0;
  // A tap while the screen is open, before its next frame. The one that opened it doesn't count.
  virtual void tap(int x, int y) = 0;

 protected:
  ~Screen() = default;
};

// What interrupts the loop when it's time: the talk alerts. It plays like an effect, for as long as
// duration_ms() says, and nothing cuts into it but a tap or the next effect.
struct Interruption : Effect {
  enum class Due : uint8_t {
    No,
    Soon,  // nothing else may begin
    Now,   // until it starts
  };
  // The runner asks before each frame while effects play, and when a screen closes.
  virtual Due due(const WallTime&) = 0;
  virtual void ask(int minutes) = 0;     // to come now, as if that many minutes were left
  virtual void tapped(int x, int y) = 0;  // the tap screen opens next

 protected:
  ~Interruption() = default;
};

// From src/ui/alert.cpp.
Interruption* talk_alert();

// The screen that a tap opens, from src/ui/ui.cpp, or nullptr: then a tap plays the next effect.
Screen* tap_screen();
