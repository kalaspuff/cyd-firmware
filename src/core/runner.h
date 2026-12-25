// Loops the effects with transitions and texts between them, and opens the tap screen. The device
// and the simulator both run this.
#pragma once
#include "core/overlay.h"
#include "core/screen.h"

struct Runner {
  Runner(Canvas canvas, Arena& arena, uint32_t seed, Effect* const* effects = EFFECTS, int count = EFFECT_COUNT,
         Screen* screen = tap_screen())
      : canvas_(canvas), arena_(arena), rng_(seed), effects_(effects), count_(count), screen_(screen) {}

  // Draws the next frame into the canvas, and returns the palette to show it with. now_ms may
  // start anywhere and may wrap.
  const Palette& frame(uint32_t now_ms, const WallTime& wall);
  // What to paint over that frame, row by row, on its way to the display.
  const Overlay& overlay() const { return over_; }

  // Goes to the open screen, or opens it. Just after it opened or closed, a tap doesn't count.
  void tap(int x, int y);
  // Plays the next effect, after a transition: one of Overlay::Kind, or a random one.
  void next(int kind = Overlay::None);
  bool play(const char* name);  // plays that effect, after a transition; false if there is none
  // Shows a text over the effect, or a random one: false if it's too long. If something else is
  // under way, it comes after that.
  bool flash(const char* text = nullptr);
  void restart();                     // after someone else drew
  void hold(bool on) { hold_ = on; }  // stay on one effect, without texts

  // Lends that many bytes from the end of the arena to someone else, or takes them back for 0. They
  // are free once lent() is true, which takes until a screen closes and an effect plays that does without
  // them. Until they are back only such effects play. A screen can open all the same.
  void lend(size_t bytes);
  bool lent() const { return lend_ && arena_.size == whole_ - lend_; }

  const char* playing() const;  // the effect's name, or "screen"
  // Whether the next frame may be drawn while the previous one is still being sent, by asking
  // for each row with Canvas::row.
  bool races_beam() const;

  Canvas& canvas() { return canvas_; }

 private:
  enum class Phase : uint8_t { Boot, Play, Screen };
  // A transition or a text covers the picture, covers all of it, and uncovers it.
  enum class Stage : uint8_t { Idle, Cover, Full, Uncover };
  enum class Style : uint8_t { Slam, Inverted, Lines, Scroll };

  void start(int index, uint32_t now_ms);
  bool fits(int index) const;
  int following(int index) const;
  void make_room();
  bool switches() const { return stage_ == Stage::Full && stage_ms_ >= full_ms_ && target_ >= 0; }
  void step(uint32_t dt, uint32_t now_ms);
  void begin();
  void begin_mask(int kind);
  void begin_text();
  void pose();
  void pose_text(uint32_t t);
  void end();

  Canvas canvas_;
  Arena& arena_;
  const size_t whole_ = arena_.size;
  size_t lend_ = 0;
  Rng rng_;
  Effect* const* effects_;
  int count_;
  Screen* screen_;

  Phase phase_ = Phase::Boot;
  bool hold_ = false;
  bool open_screen_ = false;
  bool still_ = false;  // the screen has closed: its last picture waits to be covered
  int index_ = 0;       // the effect that plays
  int target_ = -1;     // the effect that comes next, or -1
  uint32_t phase_start_ = 0, last_ms_ = 0;
  Palette pal_{};

  Stage stage_ = Stage::Idle;
  Style style_ = Style::Slam;
  uint32_t stage_ms_ = 0, cover_ms_ = 0, full_ms_ = 0, uncover_ms_ = 0;
  uint32_t calm_ms_ = 0;  // how long nothing may cover the picture again
  uint32_t deaf_ms_ = 0;  // how long taps don't count
  uint32_t text_at_ = 0;  // when a text interrupts the effect, or 0
  int asked_kind_ = Overlay::None;
  bool asked_text_ = false, text_was_cover_ = true;
  int last_text_ = -1, wanted_index_ = -1;
  uint8_t last_kind_ = 0, last_color_ = 0;
  BigText wanted_;  // the text that was asked for, if it has lines
  Overlay over_;
};
