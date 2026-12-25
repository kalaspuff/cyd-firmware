// Loops the effects with transitions and texts between them, and opens the tap screen. The device
// and the simulator both run this.
#pragma once
#include "core/overlay.h"
#include "core/screen.h"

struct Runner {
  Runner(Canvas canvas, Arena& arena, uint32_t seed, Effect* const* effects = EFFECTS, int count = EFFECT_COUNT,
         Screen* screen = tap_screen(), Interruption* alert = talk_alert())
      : canvas_(canvas), arena_(arena), rng_(seed), order_(seed * 0x9E3779B9u), effects_(effects), count_(count), screen_(screen), alert_(alert) {}

  // Draws the next frame into the canvas, and returns the palette to show it with. now_ms may
  // start anywhere and may wrap.
  const Palette& frame(uint32_t now_ms, const WallTime& wall);
  // What to paint over that frame, row by row, on its way to the display.
  const Overlay& overlay() const { return over_; }

  // Goes to the open screen, or opens it. Just after it opened or closed, a tap doesn't count.
  void tap(int x, int y);
  // Plays the next effect, after a transition: one of Overlay::Kind, or a random one. The first
  // effect plays first, then the others in a random order: each once in a round, and never two of
  // the same group in a row, if that's possible.
  void next(int kind = Overlay::None);
  bool play(const char* name);  // plays that effect, after a transition; false if there is none
  // Shows a text over the effect, or a random one: false if it's too long. If something else is
  // under way, it comes after that.
  bool flash(const char* text = nullptr);
  void announce(int minutes) { if (alert_) alert_->ask(minutes); }  // the next talks, whatever the time
  void restart();                     // before someone else uses the arena or the canvas, and after
  void hold(bool on) { hold_ = on; }  // stay on one effect, without texts

  // Lends the canvas to someone who needs memory for some seconds, or takes it back. It's free once
  // lent() is true, after a screen has closed and texts cover everything; what draws them doesn't need it. One
  // text follows another until it's back, and then the next effect begins.
  void lend(bool on) { lend_ = on; }
  bool lent() const { return lend_ && covered_ && stage_ == Stage::Full; }
  bool impatient() const { return lent() && open_screen_; }  // a tap waits for the canvas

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

  // The index of what interrupts the loop, which goes on afterwards with the effect that follows.
  static constexpr int ALERT = 1 << 20;
  Effect& effect() const { return index_ == ALERT ? *alert_ : *effects_[index_]; }

  void start(int index, uint32_t now_ms);
  int following();
  bool switches() const { return stage_ == Stage::Full && stage_ms_ >= full_ms_ && target_ >= 0 && !lent(); }
  void step(uint32_t dt, uint32_t now_ms);
  void begin();
  void begin_mask(int kind);
  void begin_text();
  void begin_cover();
  void pose();
  void pose_text(uint32_t t);
  void end();

  Canvas canvas_;
  Arena& arena_;
  Rng rng_;
  Rng order_;  // for the order alone, so that it depends on nothing but the seed
  uint64_t played_ = 0;  // in this round: a bit for each effect
  Effect* const* effects_;
  int count_;
  Screen* screen_;
  Interruption* alert_;

  Phase phase_ = Phase::Boot;
  bool hold_ = false;
  bool open_screen_ = false;
  bool lend_ = false;     // somebody asks for the canvas
  bool covered_ = false;  // the text that covers it is there for that, so the canvas may hold anything
  bool still_ = false;  // the screen has closed: its last picture waits to be covered
  int index_ = 0;       // the effect that plays, or ALERT
  int looped_ = 0;      // the last one that wasn't ALERT
  Interruption::Due due_ = Interruption::Due::No;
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
