// Loops the effects with transitions between them, and opens the tap screen. The device and the
// simulator both run this.
#pragma once
#include "core/screen.h"

struct Runner {
  Runner(Canvas canvas, Arena& arena, uint32_t seed, Effect* const* effects = EFFECTS, int count = EFFECT_COUNT,
         Screen* screen = tap_screen())
      : canvas_(canvas), arena_(arena), rng_(seed), effects_(effects), count_(count), screen_(screen) {}

  // Draws the next frame into the canvas, and returns the palette to show it with. now_ms may
  // start anywhere and may wrap.
  const Palette& frame(uint32_t now_ms, const WallTime& wall);

  void tap(int x, int y);       // goes to the open screen, or opens it
  void next();                  // plays the next effect, after a transition
  bool play(const char* name);  // plays that effect, after a transition; false if there is none
  void restart() { phase_ = Phase::Boot, target_ = -1, open_screen_ = false; }  // after someone else drew
  void hold(bool on) { hold_ = on; }  // stay on one effect

  const char* playing() const;  // the effect's name, or "screen"
  // Whether the next frame may be drawn while the previous one is still being sent, by asking
  // for each row with Canvas::row.
  bool races_beam() const;

  Canvas& canvas() { return canvas_; }

 private:
  enum class Phase : uint8_t { Boot, Play, Cover, Screen };

  void start(int index, uint32_t now_ms);
  void cover(int amount);
  void leave(int index);

  Canvas canvas_;
  Arena& arena_;
  Rng rng_;
  Effect* const* effects_;
  int count_;
  Screen* screen_;

  Phase phase_ = Phase::Boot;
  bool hold_ = false;
  bool open_screen_ = false;
  bool fading_in_ = false;
  int index_ = 0;    // the effect that plays
  int target_ = -1;  // the effect that comes after the transition, or -1
  uint8_t cover_color_ = color::Dark;
  uint8_t cover_kind_ = 0;
  uint32_t phase_start_ = 0, last_ms_ = 0;
  Palette pal_{};  // the effect's
  Palette out_{};  // what is shown while it fades in
};
