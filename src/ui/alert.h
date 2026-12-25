// Announces the talks that start in 10 and in 5 minutes, on a split-flap board like the departures at
// a train station: first the minutes, as large as the screen, then each talk, then all of them.
// All of that comes twice.
//
// The runner asks due() before every frame, and plays this like an effect when it says Now. An alert
// that comes while the talks screens are open waits for them to close, for up to LATE_S.
#pragma once
#include <cstdint>

#include "core/screen.h"
#include "schedule/schedule.h"

struct AlertBoard;  // what's on the board, in the arena

struct TalkAlert final : Interruption {
  static constexpr int STAGES = 2;
  static constexpr uint32_t MINUTES[STAGES] = {10, 5};  // before a talk starts
  static constexpr uint32_t LATE_S = 120;               // after that long, an alert is skipped
  static constexpr uint32_t SOON_S = 6;                 // the runner starts nothing else that long before one
  static constexpr uint32_t FORGET_S = 15 * 60;         // when the clock falls back further, alerts come again
  static constexpr int MOST_TALKS = 5;

  Due due(const WallTime&) override;
  void tapped(int x, int y) override;
  void ask(int minutes) override;

  const char* name() const override { return "alert"; }
  void start(FrameCtx&, Canvas&, Palette&) override;
  void frame(FrameCtx&, Canvas&, Palette&) override;
  uint32_t duration_ms() const override { return length_; }
  bool races_beam() const override { return true; }

  // For the tests: what the last alert showed.
  struct Shown {
    uint32_t start;
    schedule::Room room;
    uint8_t minutes;
  };
  int shown_count() const { return count_; }
  const Shown& shown(int i) const { return shown_[i]; }
  bool cramped() const { return cramped_; }  // a title was cut, or a word broken

 private:
  static constexpr int REMEMBERED = 64;  // more alerts than any day has

  bool done(uint32_t start, int stage) const;
  void forget_after(uint32_t now);
  Due look(uint32_t now) const;
  void collect(const schedule::Schedule& s);
  void add(const schedule::Talk& talk, uint32_t minutes);

  uint32_t now_ = 0, checked_ = 0;
  uint32_t latest_ = 0;  // the latest time that was certain, since the clock last fell back
  Due last_ = Due::No;
  uint8_t asked_ = 0;  // minutes that the console asked for
  uint32_t done_[REMEMBERED] = {};  // twice the start of a talk, plus the stage
  uint8_t next_done_ = 0;

  Shown shown_[MOST_TALKS] = {};
  int count_ = 0;
  bool cramped_ = false;
  uint32_t length_ = 0;
  AlertBoard* board_ = nullptr;
};
