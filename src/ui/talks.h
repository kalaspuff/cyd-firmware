// The talks screens that a tap opens: all five halls, one hall, and setting the clock.
#pragma once
#include <cstdint>
#include <string_view>

#include "assets/assets.h"
#include "core/screen.h"
#include "schedule/schedule.h"

// Shows this schedule instead of the built-in one, or that one again for nullptr
// or one without any talks. Call it from any
// task: it counts from the next time the screen opens. The schedule and its bytes must stay
// unchanged until another one has been given and the screen has opened again.
void talks_use_schedule(const schedule::Schedule* s);

// The schedule that counts now. Its texts stay where they are until the next one arrives.
const schedule::Schedule& talks_schedule();
uint8_t hall_color(schedule::Room room);
// The next time the screen opens, it shows the talk that starts then in that hall. Only for the task that draws.
void talks_open_at(schedule::Room room, uint32_t start);

struct TalksScreen final : Screen {
  static constexpr uint32_t TIMEOUT_MS = 25000;  // without a tap: back to the effects

  enum class View : uint8_t { Halls, Hall, Clock, Closed };

  void open(FrameCtx&, Canvas&, Palette&, const WallTime&) override;
  bool frame(FrameCtx&, Canvas&, Palette&, const WallTime&) override;
  void tap(int x, int y) override;

  // For the tests.
  View view() const { return view_; }
  schedule::Room room() const { return room_; }
  int shown_talk() const { return shown_; }  // in a hall's view: the talk on it, or -1
  bool cramped() const { return cramped_; }  // a label didn't fit its place, or a target got lost

 private:
  enum class Act : uint8_t { None, Close, Back, Clock, Hall, Talk, Day, Up, Down, Set };
  struct Zone {
    int16_t x, y, w, h;
    Act act;
    int16_t arg;
  };
  static constexpr int MAX_ZONES = 20, MAX_LINES = 16;
  // Where the flag of a talk in German goes in the overview: behind its title, in the corner beside
  // it, or beside the time in the hall's tag, whichever leaves the title whole.
  enum class Flag : uint8_t { None, Behind, Corner, Tag };
  // A title broken into lines, kept until another one takes its place.
  struct Title {
    char text[schedule::kMaxText + 1];
    assets::TextLine lines[MAX_LINES];
    const Font* font;
    int count;
    Flag flag;
    bool running;
    int talk;
    uint32_t since;
  };

  void go(View view);
  void zone(int x, int y, int w, int h, Act act, int arg = 0);
  bool pressed(Act act, int arg = 0) const;
  int label(int x, int top, const Font& font, const char* text, uint8_t c, int room);
  void close_button(int w, int h);  // the size of its zone
  void back_button(int w, int h);
  void clock_button();
  void halls();
  void hall_row(int r, int y);
  void lay_out(Title& title, const schedule::Talk& talk, bool running);
  void flag(int x, int y);
  int break_title(Title& title, int w);
  void draw_title(Title& title, int x, int y, uint8_t c);
  void hall();
  int hall_talk(const schedule::Talk& talk, int later);
  void list_row(const schedule::Talk& talk, int y, int h);
  void set_clock();
  void all_over();
  void change_digit(int digit, int by);
  void load_digits();
  bool time_chosen() const;

  Canvas* canvas_ = nullptr;
  const schedule::Schedule* schedule_ = nullptr;
  Title* titles_ = nullptr;  // one for each hall, in the arena

  WallTime wall_;
  uint32_t now_ = 0;  // wall_ as the schedule counts, never past what fits
  uint32_t t_ms_ = 0, tapped_ms_ = 0;

  Zone zones_[MAX_ZONES];
  int zone_count_ = 0;
  Zone press_{};  // what the last tap hit, to show that it did
  bool cramped_ = false;

  View view_ = View::Closed;
  schedule::Room room_ = schedule::Room::Access;
  int picked_ = -1;  // a later talk that someone chose in a hall's list
  int shown_ = -1;

  // The clock as it is being set: 0 to 3 are hh:mm.
  static constexpr int8_t NO_DIGIT = -1;
  int8_t digit_[4] = {};
  int8_t day_ = 0;       // 27 to 30, or 0
  bool edited_ = false;  // until then it goes with the time
  bool asked_ = false;   // it opened by itself, because nobody knows the time
};
