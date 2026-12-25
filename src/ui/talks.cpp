#include "ui/talks.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "assets/citizens.h"
#include "assets/fonts.h"
#include "hal/clock.h"
#include "net/net.h"
#include "schedule/schedule_data.h"

using namespace assets;
using schedule::HamburgTime;
using schedule::NowNext;
using schedule::Phase;
using schedule::Room;
using schedule::Talk;

namespace {

constexpr int HEADER = 29;                 // the height of the bar on top
constexpr int ROW = (H - 30) / schedule::kRooms;
constexpr int CLOCK_X = 186, CLOCK_W = 84, CLOSE_X = 272, BACK_W = 48;
constexpr int TAG_W = 78, TITLE_X = 83, TITLE_W = W - 6 - TITLE_X;

// A long title shows its beginning for longer than the rest.
constexpr uint32_t FIRST_PAGE_MS = 4000, PAGE_MS = 3000, ROLL_MS = 240;
constexpr uint32_t PRESS_MS = 160;

// Each hall's color, the same everywhere. Orange is for a time that may be wrong.
constexpr uint8_t HALL_COLOR[schedule::kRooms] = {color::Green, color::Yellow, color::Pink, color::Teal, color::Lavender};
constexpr uint8_t WARNING = color::Orange;
// The flag for talks in German: two colors of its own, black, and a light border.
constexpr uint8_t FLAG_RED = color::FirstFree, FLAG_GOLD = FLAG_RED + 1;
constexpr int FLAG_W = 17, FLAG_H = 11, FLAG_GAP = 5;

constexpr int FIRST_DAY = 27, LAST_DAY = 30;

std::atomic<const schedule::Schedule*> given{nullptr};

// The talk that the screen opens with, if start isn't 0.
struct {
  Room room;
  uint32_t start;
} opens_at{Room::Access, 0};

const char* weekday(uint32_t t) {
  static const char* const names[] = {"Thu", "Fri", "Sat", "Sun", "Mon", "Tue", "Wed"};  // 1970 began on a Thursday
  return names[(t + 3600) / 86400 % 7];
}
uint32_t day_number(uint32_t t) { return (t + 3600) / 86400; }

struct Text {
  char s[48];
};
__attribute__((format(printf, 1, 2))) Text format(const char* f, ...) {
  Text t;
  va_list args;
  va_start(args, f);
  vsnprintf(t.s, sizeof t.s, f, args);
  va_end(args);
  return t;
}

Text clock_text(uint32_t t) {
  const HamburgTime h = schedule::hamburg_time(t);
  return format("%02d:%02d", h.hour, h.minute);
}

// How long until `then`: "25 min", "1 h 50", "2 h", "13 h", "3 days". Rounded up, so that it's never "0 min".
Text span(uint32_t now, uint32_t then) {
  const uint32_t minutes = then > now ? (then - now + 59) / 60 : 0;
  if (minutes < 100) return format("%d min", int(minutes));
  if (minutes < 600 && minutes % 60) return format("%d h %02d", int(minutes / 60), int(minutes % 60));
  if (minutes < 48 * 60) return format("%d h", int((minutes + 30) / 60));
  if (minutes >= 99 * 1440) return format("a while");  // the clock is far off
  return format("%d days", int((minutes + 720) / 1440));
}

int cap_height(const Font& f) { return &f == &JERSEY_40 ? 40 : &f == &JERSEY_30 ? 30 : &f == &JERSEY_20 ? 20 : 10; }
// The y of a line whose capitals begin at `top`.
int line_y(const Font& f, int top) { return top - (f.ascent - cap_height(f)); }

// Like draw_text, but only between two rows.
void draw_between(Canvas& canvas, const Font& font, int x, int y, const TextLine& line, uint8_t c, int y0, int y1) {
  const auto glyph = [&](const Glyph* g) {
    if (!g) return;
    const int stride = (g->w + 7) / 8, top = y + g->dy;
    const int from = top < y0 ? y0 - top : 0, to = top + g->h > y1 ? y1 - top : g->h;
    if (to > from) canvas.blit1(x + g->dx, top + from, font.bits + g->offset + from * stride, g->w, to - from, c);
    x += g->advance;
  };
  for (const char *p = line.text, *end = p + line.bytes; p < end;) glyph(font.find(utf8_next(p)));
  if (line.tail == TextLine::Hyphen) glyph(font.find('-'));
  if (line.tail == TextLine::Ellipsis) glyph(font.find(0x2026));
}

bool german(const Talk& t) { return t.language == "de"; }

void copy(char (&to)[schedule::kMaxText + 1], std::string_view from) {
  const size_t n = from.size() < sizeof to ? from.size() : sizeof to - 1;
  if (n) memcpy(to, from.data(), n);  // an empty text may point nowhere
  to[n] = 0;
}

// One line, cut with an ellipsis where it is too long.
void one_line(Canvas& canvas, const Font& font, int x, int top, int w, std::string_view text, uint8_t c) {
  char s[schedule::kMaxText + 1];
  copy(s, text);
  TextLine line;
  if (wrap_text(font, s, w, &line, 1)) draw_text(canvas, font, x, line_y(font, top), line, c);
}

void cross(Canvas& canvas, int cx, int cy, int r, uint8_t c) {
  draw_line(canvas, cx - r, cy - r, cx + r, cy + r, c, 4);
  draw_line(canvas, cx - r, cy + r, cx + r, cy - r, c, 4);
}
void arrow_left(Canvas& canvas, int cx, int cy, uint8_t c) {
  canvas.rect(cx - 8, cy - 2, 18, 4, c);
  draw_line(canvas, cx - 9, cy, cx - 1, cy - 8, c, 4);
  draw_line(canvas, cx - 9, cy, cx - 1, cy + 8, c, 4);
}

// "15:15", or "Mon 11:00" when that isn't today.
Text when(uint32_t now, uint32_t then) {
  return day_number(then) == day_number(now) ? clock_text(then) : format("%s %s", weekday(then), clock_text(then).s);
}

int part(const Talk& t, uint32_t now, int of) {
  return now <= t.start ? 0 : now >= t.end ? of : int(uint64_t(now - t.start) * uint32_t(of) / (t.end - t.start));
}

}  // namespace

void talks_use_schedule(const schedule::Schedule* s) { given = s; }

const schedule::Schedule& talks_schedule() {
  static schedule::Schedule built_in;
  const schedule::Schedule* s = given;
  if (s && s->count()) return *s;
  if (!built_in.count()) built_in.open(schedule::kBuiltIn, schedule::kBuiltInSize);
  return built_in;
}

uint8_t hall_color(Room room) { return HALL_COLOR[int(room)]; }

void talks_open_at(Room room, uint32_t start) { opens_at = {room, start}; }

// ------------------------------------------------------------------------------ What a tap does

void TalksScreen::open(FrameCtx& ctx, Canvas&, Palette& pal, const WallTime& wall) {
  schedule_ = &talks_schedule();
  pal.set(FLAG_RED, 0xDD0000);
  pal.set(FLAG_GOLD, 0xFFCC00);
  titles_ = ctx.arena.make<Title>(schedule::kRooms);
  wall_ = wall;
  t_ms_ = tapped_ms_ = 0;
  press_ = {};
  cramped_ = false;
  asked_ = wall.trust == TimeTrust::None;
  go(asked_ ? View::Clock : View::Halls);
  for (int i = 0; !asked_ && opens_at.start && i < schedule_->count(opens_at.room); i++) {
    if (schedule_->talk(opens_at.room, i).start != opens_at.start) continue;
    room_ = opens_at.room;
    go(View::Hall);
    picked_ = i;
    break;
  }
  opens_at.start = 0;
}

void TalksScreen::go(View view) {
  view_ = view;
  zone_count_ = 0;  // what was drawn is gone, and so are its targets
  picked_ = -1;
  if (view == View::Clock) edited_ = false, load_digits();
  if (view == View::Halls)
    for (int r = 0; r < schedule::kRooms; r++) titles_[r].talk = -1;
}

void TalksScreen::tap(int x, int y) {
  tapped_ms_ = t_ms_;
  Zone hit{};
  for (int i = 0; i < zone_count_ && hit.act == Act::None; i++) {  // the first one wins
    const Zone& z = zones_[i];
    if (x >= z.x && x < z.x + z.w && y >= z.y && y < z.y + z.h) hit = z;
  }
  press_ = hit;
  switch (hit.act) {
    case Act::None: break;
    case Act::Close: go(View::Closed); break;
    case Act::Back:
      if (view_ == View::Hall && picked_ >= 0) picked_ = -1, zone_count_ = 0;
      else go(View::Halls);
      break;
    case Act::Clock: asked_ = false, go(View::Clock); break;
    case Act::Hall: room_ = Room(hit.arg), go(View::Hall); break;
    case Act::Talk: picked_ = hit.arg, zone_count_ = 0; break;
    case Act::Day: day_ = int8_t(hit.arg), edited_ = true; break;
    case Act::Up: change_digit(hit.arg, 1); break;
    case Act::Down: change_digit(hit.arg, -1); break;
    case Act::Set:
      if (!day_ || !time_chosen()) break;
      // Untouched, the time was right to the second: only say that it can be trusted.
      if (!edited_) clock_set(wall_.unix_s * 1000);
      else clock_set((int64_t(schedule::kEventBegin) + (day_ - FIRST_DAY) * 86400 + (digit_[0] * 10 + digit_[1]) * 3600 +
                      (digit_[2] * 10 + digit_[3]) * 60) * 1000);
      go(View::Halls);
      break;
  }
}

void TalksScreen::load_digits() {
  day_ = 0;
  for (int8_t& d : digit_) d = NO_DIGIT;
  if (wall_.trust == TimeTrust::None) return;
  const HamburgTime h = schedule::hamburg_time(uint32_t(wall_.unix_s));
  digit_[0] = int8_t(h.hour / 10), digit_[1] = int8_t(h.hour % 10);
  digit_[2] = int8_t(h.minute / 10), digit_[3] = int8_t(h.minute % 10);
  if (h.month == 12 && h.day >= FIRST_DAY && h.day <= LAST_DAY) day_ = int8_t(h.day);
}

bool TalksScreen::time_chosen() const {
  for (const int8_t d : digit_)
    if (d == NO_DIGIT) return false;
  return true;
}

void TalksScreen::change_digit(int digit, int by) {
  const int limit[4] = {3, digit_[0] == 2 ? 4 : 10, 6, 10};
  if (digit_[digit] == NO_DIGIT) digit_[digit] = by > 0 ? 0 : int8_t(limit[digit] - 1);
  else digit_[digit] = int8_t((digit_[digit] + by + limit[digit]) % limit[digit]);
  if (digit_[0] == 2 && digit_[1] > 3) digit_[1] = 3;
  edited_ = true;
}

// ------------------------------------------------------------------------------ Parts of the screens

void TalksScreen::zone(int x, int y, int w, int h, Act act, int arg) {
  if (zone_count_ == MAX_ZONES) {
    cramped_ = true;
    return;
  }
  zones_[zone_count_++] = {int16_t(x), int16_t(y), int16_t(w), int16_t(h), act, int16_t(arg)};
}

bool TalksScreen::pressed(Act act, int arg) const {
  return press_.act == act && press_.arg == arg && t_ms_ - tapped_ms_ < PRESS_MS;
}

// A text that must fit in `room` pixels, with its capitals at `top`.
int TalksScreen::label(int x, int top, const Font& font, const char* text, uint8_t c, int room) {
  if (text_width(font, text) > room) cramped_ = true;
  return canvas_->text(x, line_y(font, top), font, text, c);
}

// A finger near the edge of a resistive panel lands anywhere around what it aims at, so the zones
// of these two are much larger than what is drawn. They go first, so that they win.
void TalksScreen::close_button(int w, int h) {
  for (int i = 0; i < 2; i++) canvas_->frame(CLOSE_X + i, i, W - CLOSE_X - 2 * i, HEADER - 2 * i, color::Light);
  cross(*canvas_, (CLOSE_X + W) / 2, HEADER / 2, 8, color::Light);
  zone(W - w, 0, w, h, Act::Close);
}

void TalksScreen::back_button(int w, int h) {
  canvas_->rect(0, 0, BACK_W, HEADER, color::Light);
  arrow_left(*canvas_, BACK_W / 2, HEADER / 2, color::Dark);
  zone(0, 0, w, h, Act::Back);
}

void TalksScreen::clock_button() {
  const bool sure = wall_.trust == TimeTrust::Certain;
  if (!sure) canvas_->rect(CLOCK_X, 0, CLOCK_W, HEADER, WARNING);
  const Text t = format("%s%s", clock_text(now_).s, sure ? "" : "?");
  const int right = CLOSE_X - (sure ? 8 : 2);
  label(right - text_width(JERSEY_20, t.s), 4, JERSEY_20, t.s, sure ? color::Light : color::Dark, CLOCK_W - 1);
}

void TalksScreen::flag(int x, int y) {
  canvas_->frame(x, y, FLAG_W, FLAG_H, color::Light);
  canvas_->rect(x + 1, y + 1, FLAG_W - 2, 3, color::Black);
  canvas_->rect(x + 1, y + 4, FLAG_W - 2, 3, FLAG_RED);
  canvas_->rect(x + 1, y + 7, FLAG_W - 2, 3, FLAG_GOLD);
}

// Breaks a title into pages of two lines. A page ends with an ellipsis while more follows.
int TalksScreen::break_title(Title& title, int w) {
  int n = 0;
  for (const char* rest = title.text; n + 2 <= MAX_LINES;) {
    const int lines = wrap_text(*title.font, rest, w, title.lines + n, 2);
    n += lines;
    if (!lines) break;
    const TextLine& last = title.lines[n - 1];
    if (last.tail != TextLine::Ellipsis || last.text + last.bytes == rest) break;
    // On to the next word. The ellipsis stands for a comma, a colon or a dash before it, too.
    rest = last.text + last.bytes;
    const char* word = rest;
    while (*word && strchr(",;:.-", *word)) word++;
    if (*word == ' ') rest = word;
    while (*rest == ' ') rest++;
  }
  return n;
}

void TalksScreen::lay_out(Title& title, const Talk& talk, bool running) {
  copy(title.text, talk.title);
  constexpr int ROOM = TITLE_W - FLAG_W - FLAG_GAP;
  title.font = running && text_width(JERSEY_20, title.text) <= (german(talk) ? ROOM : TITLE_W) ? &JERSEY_20 : &JERSEY_10;
  const auto wrap = [&](int w) { return break_title(title, w); };
  title.count = wrap(TITLE_W);
  title.flag = Flag::None;
  if (!running || !german(talk) || !title.count) return;  // while it waits, the flag is beside its time
  if (title.count <= 2 && title.lines[title.count - 1].width <= ROOM) {
    title.flag = Flag::Behind;
  } else if (const int narrow = wrap(ROOM); (narrow + 1) / 2 == (title.count + 1) / 2) {
    title.flag = Flag::Corner;
    title.count = narrow;
  } else {
    title.flag = Flag::Tag;
    title.count = wrap(TITLE_W);
  }
}

// A title in the overview: one large line where a running talk's fits, or two small ones, which show all of most
// titles. The rest of a longer one rolls in, two lines at a time, and each pair stands still for a while.
void TalksScreen::draw_title(Title& title, int x, int y, uint8_t c) {
  const Font& font = *title.font;
  if (!title.count) return;  // it has only spaces
  if (title.count == 1) {
    const bool large = &font == &JERSEY_20;
    const int end = draw_text(*canvas_, font, x, line_y(font, large ? y + 5 : y + 10), title.lines[0], c);
    if (title.flag == Flag::Behind) flag(end + FLAG_GAP, y + 10);
    return;
  }
  constexpr int PITCH = 13, WINDOW = 2 * PITCH;
  const int pages = (title.count + 1) / 2;
  uint32_t t = 0, stay = FIRST_PAGE_MS;
  int page = 0;
  if (pages > 1 && t_ms_ > title.since) {
    t = (t_ms_ - title.since) % (FIRST_PAGE_MS + uint32_t(pages - 1) * PAGE_MS);
    while (t >= stay) t -= stay, stay = PAGE_MS, page++;
  }
  const uint32_t left = stay - t;
  const int rolled = pages > 1 && left < ROLL_MS ? int((ROLL_MS - left) * uint32_t(WINDOW) / ROLL_MS) : 0;
  const int top = line_y(font, y + 3);
  for (int i = 0; i < 4; i++) {  // this page and the one that follows it
    const int line = i < 2 ? page * 2 + i : (page + 1) % pages * 2 + i - 2;
    if (line < title.count && (i < 2 || rolled))
      draw_between(*canvas_, font, x, top + i * PITCH - rolled, title.lines[line], c, y, y + WINDOW + 3);
  }
  if (title.flag == Flag::Behind) flag(x + title.lines[1].width + FLAG_GAP, y + 3 + PITCH);
  if (title.flag == Flag::Corner) flag(W - 6 - FLAG_W, y + 3);
  // Which part of the title this is.
  for (int i = 0; pages > 1 && i < pages; i++)
    canvas_->rect(W - 4, y + 3 + i * 24 / pages, 4, 24 / pages - 2, i == page ? c : uint8_t(color::Forest));
}

// -------------------------------------------------------------------------------- All five halls

void TalksScreen::halls() {
  close_button(72, 44);
  zone(0, 0, W - 80, HEADER + 1, Act::Clock);
  const HamburgTime h = schedule::hamburg_time(now_);
  if (wall_.trust == TimeTrust::Certain) {
    uint32_t first = 0;
    for (int r = 0; r < schedule::kRooms; r++) {
      const Talk t = schedule_->talk(Room(r), 0);
      if (t.start && (!first || t.start < first)) first = t.start;
    }
    const Text left = now_ < first && first - now_ < 9 * 86400 ? format("Talks in %s", span(now_, first).s)
                      : h.congress_day ? format("%s %d \u00b7 Day %d", weekday(now_), h.day, h.congress_day)
                                       : format("%s %d", weekday(now_), h.day);
    label(6, 4, JERSEY_20, left.s, color::Light, CLOCK_X);
    clock_button();
  } else {
    // The day may be as wrong as the time.
    canvas_->rect(0, 0, CLOSE_X - 2, HEADER, WARNING);
    label(6, 4, JERSEY_20, format("Is it %s %d, %s?", weekday(now_), h.day, clock_text(now_).s).s, color::Dark, CLOSE_X - 10);
  }
  if (schedule_->over(now_)) return all_over();
  for (int r = 0; r < schedule::kRooms; r++) hall_row(r, 30 + r * ROW);
}

void TalksScreen::hall_row(int r, int y) {
  const Room room = Room(r);
  const uint8_t c = HALL_COLOR[r];
  const NowNext at = schedule_->at(room, now_);
  const bool running = at.phase == Phase::Running;
  const int main = running ? at.now : at.next;
  const Talk talk = schedule_->talk(room, main);
  const char* about = wall_.trust == TimeTrust::Certain ? "" : "~";

  Title& title = titles_[r];
  if (title.talk != main || title.running != running) {
    title.running = running;
    title.talk = main;
    title.since = t_ms_ + uint32_t(r) * 120;  // so that they don't all roll at once
    lay_out(title, talk, running);
  }

  // The hall's name, and below it how far along the talk is, or how long until the next. The halls
  // with a talk have a loud tag, the others a quiet one.
  const bool flagged = main >= 0 && title.flag == Flag::Tag;
  const Text time = flagged ? format("%s%s", about, span(now_, running ? talk.end : talk.start).s)
                    : running ? format("%s%s%s", about, span(now_, talk.end).s, *about || talk.end - now_ > 99 * 60 ? "" : " left")
                    : main >= 0 ? format("in %s%s", about, span(now_, talk.start).s)
                                : format("\u2013");
  canvas_->frame(0, y, TAG_W, ROW - 2, c);
  if (running) canvas_->rect(0, y, TAG_W, 19, c);
  const char* name = schedule::room_name(room);
  label((TAG_W - text_width(JERSEY_10, name)) / 2, y + 5, JERSEY_10, name, running ? uint8_t(color::Dark) : c, TAG_W - 4);
  const int time_y = running ? y + 22 : y + 25;
  const int time_x = (TAG_W - text_width(JERSEY_10, time.s) - (flagged ? FLAG_W + FLAG_GAP : 0)) / 2;
  const int time_end = label(time_x, time_y, JERSEY_10, time.s, color::Light, TAG_W - 4);
  if (running) {
    canvas_->rect(1, y + 35, TAG_W - 2, 4, color::Forest);
    canvas_->rect(1, y + 35, part(talk, now_, TAG_W - 2), 4, c);
  }
  if (flagged) flag(time_end + FLAG_GAP, time_y);
  zone(0, y, W, ROW, Act::Hall, r);

  if (main < 0) {
    const int count = schedule_->count(room);
    label(TITLE_X, y + 10, JERSEY_10, count ? "No more talks in English" : "No talks listed", color::Sage, TITLE_W);
    if (count) label(TITLE_X, y + 30, JERSEY_10, format("The last one was %s", when(now_, schedule_->talk(room, count - 1).start).s).s, c, TITLE_W);
    return;
  }
  if (!running) {
    // First when, then what, and dimmer than what runs. The schedule leaves out most talks in
    // German, so a hall without one from it isn't free.
    const char* what = german(talk) ? "Next" : "Next in English";
    const int end = label(TITLE_X, y + 3, JERSEY_10, format("%s %s", what, when(now_, talk.start).s).s, c, TITLE_W);
    if (german(talk)) flag(end + FLAG_GAP, y + 2);
    return draw_title(title, TITLE_X, title.count == 1 ? y + 9 : y + 13, color::Sage);
  }
  draw_title(title, TITLE_X, y, color::Light);

  if (at.next < 0) {
    label(TITLE_X, y + 30, JERSEY_10, german(talk) ? "The last one here" : "Last English talk here", c, TITLE_W);
  } else {
    const Talk next = schedule_->talk(room, at.next);
    const Text start = when(now_, next.start);
    int x = TITLE_X + text_width(JERSEY_10, start.s) + 5;
    char s[schedule::kMaxText + 1];
    copy(s, next.title);
    bool with_time = true;
    if (german(next)) {
      // Where the title fits only without the flag, the flag takes turns with the time.
      const int w = text_width(JERSEY_10, s);
      const bool turns = w <= W - x && w > W - x - FLAG_W - FLAG_GAP;
      with_time = !turns || t_ms_ % 4000 < 2500;
      if (!turns) flag(x, y + 30), x += FLAG_W + FLAG_GAP;
      else if (!with_time) flag(TITLE_X, y + 30);
    }
    if (with_time) label(TITLE_X, y + 30, JERSEY_10, start.s, c, TITLE_W);
    one_line(*canvas_, JERSEY_10, x, y + 30, W - x, next.title, color::Sage);
  }
}

void TalksScreen::all_over() {
  draw(*canvas_, MONA_200, 0, 34, 60, 0, t_ms_ % 4000 < 150 ? 100 : 0);
  label(186, 70, JERSEY_30, "That's", color::Green, W - 186);
  label(186, 112, JERSEY_30, "it!", color::Green, W - 186);
  label(186, 166, JERSEY_20, "No more", color::Light, W - 186);
  label(186, 190, JERSEY_20, "talks in", color::Light, W - 186);
  label(186, 214, JERSEY_20, "English", color::Light, W - 186);
}

// -------------------------------------------------------------------------------------- One hall

void TalksScreen::hall() {
  const int r = int(room_);
  const uint8_t c = HALL_COLOR[r];
  // Nothing just below the header reacts, so these reach down there.
  close_button(76, 56);
  back_button(80, 56);
  zone(80, 0, CLOCK_X - 88, HEADER + 3, Act::Back);  // the hall's name
  zone(CLOCK_X, 0, 52, HEADER + 3, Act::Clock);
  canvas_->rect(BACK_W + 2, 0, CLOCK_X - BACK_W - 4, HEADER, c);
  label(BACK_W + 6, 4, JERSEY_20, schedule::room_name(room_), color::Dark, CLOCK_X - BACK_W - 8);
  clock_button();

  const NowNext at = schedule_->at(room_, now_);
  const int current = at.now >= 0 ? at.now : at.next;
  if (picked_ >= 0 && (current < 0 || picked_ <= current)) picked_ = -1;  // time has caught up with it
  shown_ = picked_ >= 0 ? picked_ : current;
  if (shown_ < 0) {
    const int talks = schedule_->count(room_);
    label(6, 76, JERSEY_30, talks ? "No more talks" : "No talks", c, W - 12);
    label(6, 116, JERSEY_30, talks ? "in English here" : "listed here", c, W - 12);
    if (talks) label(6, 170, JERSEY_20, format("The last was %s", when(now_, schedule_->talk(room_, talks - 1).start).s).s, color::Light, W - 12);
    return;
  }
  const int later = shown_ + 1 > at.next ? shown_ + 1 : at.next;
  const int count = later > 0 ? schedule_->count(room_) - later : 0;
  int y = hall_talk(schedule_->talk(room_, shown_), count);

  // The next ones here, each a target.
  constexpr int LEAST = 32;
  int rows = (H - y) / LEAST;
  if (rows > 3) rows = 3;
  if (rows > count) rows = count;
  if (rows <= 0) {
    if (!count && H - y >= 20) label(6, H - 14, JERSEY_10, german(schedule_->talk(room_, shown_)) ? "The last one here" : "Last English talk here", c, W - 12);
    return;
  }
  int h = (H - y) / rows;
  if (h > 40) h = 40;
  y = H - rows * h;
  for (int i = 0; i < rows; i++, y += h) {
    list_row(schedule_->talk(room_, later + i), y, h);
    zone(0, y, W, h, Act::Talk, later + i);
  }
}

void TalksScreen::list_row(const Talk& talk, int y, int h) {
  const uint8_t c = HALL_COLOR[int(room_)];
  canvas_->hline(0, y, W, c);
  const int middle = y + h / 2 + 1;
  int x = 80;
  if (day_number(talk.start) != day_number(now_)) x = label(x, middle - 5, JERSEY_10, weekday(talk.start), c, 30) + 6;
  char s[schedule::kMaxText + 1];
  copy(s, talk.title);
  TextLine lines[2];
  const int w = W - 4 - x, room = w - FLAG_W - FLAG_GAP;
  int n = wrap_text(JERSEY_10, s, w, lines, 2);
  bool below = false;  // the flag, under a smaller time
  const auto top = [&](int line) { return middle + 2 - n * 7 + line * 14; };
  if (n && german(talk)) {
    const bool cut = lines[n - 1].tail == TextLine::Ellipsis;
    if (lines[n - 1].width <= room) {
      flag(x + lines[n - 1].width + FLAG_GAP, top(n - 1));
    } else {
      n = wrap_text(JERSEY_10, s, room, lines, 2);
      below = !cut && lines[n - 1].tail == TextLine::Ellipsis;
      if (below) n = wrap_text(JERSEY_10, s, w, lines, 2);
      else flag(W - 4 - FLAG_W, top(0));
    }
  }
  const Text start = clock_text(talk.start);
  if (below) label(6, middle - 12, JERSEY_10, start.s, c, 70), flag(6, middle + 1);
  else label(6, middle - 10, JERSEY_20, start.s, c, 70);
  for (int i = 0; i < n; i++) draw_text(*canvas_, JERSEY_10, x, line_y(JERSEY_10, top(i)), lines[i], color::Sage);
}

// One talk in full. Returns where the space below it begins.
int TalksScreen::hall_talk(const Talk& talk, int later) {
  const uint8_t c = HALL_COLOR[int(room_)];
  const bool running = now_ >= talk.start && now_ < talk.end;
  const char* about = wall_.trust == TimeTrust::Certain ? "" : "~";

  // Now or later, from when to when, and how long.
  int y = 34;
  const bool other_day = day_number(talk.start) != day_number(now_);
  const char* state = running ? "NOW" : other_day ? weekday(talk.start) : picked_ >= 0 ? "LATER" : "NEXT";
  const int state_w = text_width(JERSEY_10, state) + 10;
  canvas_->rect(6, y, state_w, 20, c);
  label(11, y + 5, JERSEY_10, state, color::Dark, 60);
  const int x = label(6 + state_w + 7, y, JERSEY_20, format("%s\u2013%s", clock_text(talk.start).s, clock_text(talk.end).s).s, c, 160) + 6;
  if (german(talk)) flag(x, y + 5);
  const Text time = running ? format("%s%s%s", about, span(now_, talk.end).s, *about ? "" : " left") : format("in %s%s", about, span(now_, talk.start).s);
  label(W - 6 - text_width(JERSEY_10, time.s), y + 5, JERSEY_10, time.s, color::Light, W - 6 - x - (german(talk) ? FLAG_W + 4 : 0));
  y += 24;
  if (running) {
    canvas_->rect(6, y, W - 12, 5, color::Forest);
    canvas_->rect(6, y, part(talk, now_, W - 12), 5, c);
  } else {
    canvas_->hline(6, y + 2, W - 12, c);
    if (picked_ < 0 && !german(talk)) y += 8, label(6, y, JERSEY_10, "Next in English", c, W - 12), y += 6;
  }
  y += 12;

  // The title as large as it can be while the speakers and the next talk still fit.
  char s[schedule::kMaxText + 1];
  copy(s, talk.title);
  TextLine lines[12];
  const Font* font = &JERSEY_20;
  int pitch = 23;
  int n = wrap_text(*font, s, W - 12, lines, 12);
  char who[schedule::kMaxText + 1];
  copy(who, talk.speakers);
  TextLine names[3];
  int k = wrap_text(JERSEY_10, who, W - 12, names, 2);
  const int room = H - y - k * 14 - (later ? 34 : 0);
  if (n * pitch > room) font = &JERSEY_10, pitch = 15, n = wrap_text(*font, s, W - 12, lines, 7);
  for (int i = 0; i < n; i++, y += pitch) draw_text(*canvas_, *font, 6, line_y(*font, y), lines[i], running ? color::Light : color::Sage);
  y += 3;
  if (k == 2 && names[1].tail == TextLine::Ellipsis && H - y - (later ? 34 : 0) >= 3 * 14) k = wrap_text(JERSEY_10, who, W - 12, names, 3);
  for (int i = 0; i < k; i++, y += 14) draw_text(*canvas_, JERSEY_10, 6, line_y(JERSEY_10, y), names[i], c);
  if (y > H) cramped_ = true;
  return y + 1;
}

// ------------------------------------------------------------------------------------- The clock

void TalksScreen::set_clock() {
  const bool known = wall_.trust != TimeTrust::None;
  if (!edited_ && known) load_digits();  // it goes on until someone changes it
  close_button(known ? 100 : 160, HEADER + 3);
  if (known) back_button(100, HEADER + 3);
  const int title_x = known ? BACK_W + 8 : 6, title_w = CLOSE_X - 4 - title_x;
  const char* title = known ? "Time in Hamburg" : "What time is it?";
  if (wall_.trust != TimeTrust::Certain && net::looking()) {
    label(title_x, 2, JERSEY_10, title, color::Light, title_w);
    label(title_x, 16, JERSEY_10, "or wait for the 40C3 WiFi", color::Sage, title_w);
  } else {
    label(title_x, 4, JERSEY_20, title, color::Light, title_w);
  }

  constexpr int DAY_Y = 34, DAY_H = 34, UP_Y = 72, STEP_H = 40, DIGIT_Y = 116, DOWN_Y = 160, SET_Y = 204;
  for (int day = FIRST_DAY; day <= LAST_DAY; day++) {
    const int x = (day - FIRST_DAY) * 81, w = 77;
    const bool on = day == day_;
    if (on) canvas_->rect(x, DAY_Y, w, DAY_H, color::Yellow);
    else canvas_->frame(x, DAY_Y, w, DAY_H, color::Yellow);
    const char* name = weekday(uint32_t(schedule::kEventBegin) + uint32_t(day - FIRST_DAY) * 86400);
    const uint8_t ink = on ? color::Dark : color::Yellow;
    const Text d = format("%d", day);
    const int left = x + (w - text_width(JERSEY_10, name) - 5 - text_width(JERSEY_20, d.s)) / 2;
    label(label(left, DAY_Y + 14, JERSEY_10, name, ink, w) + 5, DAY_Y + 7, JERSEY_20, d.s, ink, w);
    zone(x, DAY_Y - 2, 81, DAY_H + 4, Act::Day, day);
  }
  for (int i = 0; i < 4; i++) {
    const int x = i * 78 + (i > 1 ? 12 : 0), w = 74, cx = x + w / 2;
    for (const bool up : {true, false}) {
      const Act act = up ? Act::Up : Act::Down;
      const int y = up ? UP_Y : DOWN_Y;
      const bool on = pressed(act, i);
      canvas_->rect(x, y, w, STEP_H, on ? color::Light : color::Forest);
      const uint8_t ink = on ? color::Dark : color::Light;
      canvas_->rect(cx - 10, y + STEP_H / 2 - 2, 20, 4, ink);
      if (up) canvas_->rect(cx - 2, y + STEP_H / 2 - 10, 4, 20, ink);
      zone(x - 2, y - 2, w + 4, STEP_H + 4, act, i);
    }
    const Text d = digit_[i] == NO_DIGIT ? format("-") : format("%d", digit_[i]);
    label(cx - text_width(JERSEY_40, d.s) / 2 + 2, DIGIT_Y, JERSEY_40, d.s, color::Light, w);
  }
  canvas_->rect(157, DIGIT_Y + 8, 6, 6, color::Light);
  canvas_->rect(157, DIGIT_Y + 26, 6, 6, color::Light);

  const bool ready = day_ && time_chosen();
  const Text set = ready ? format("Set %s %d, %d%d:%d%d", weekday(uint32_t(schedule::kEventBegin) + uint32_t(day_ - FIRST_DAY) * 86400),
                                 day_, digit_[0], digit_[1], digit_[2], digit_[3])
                         : format(day_ ? "Now the time" : time_chosen() ? "Now the day" : "Pick day and time");
  if (ready) canvas_->rect(0, SET_Y, W, H - SET_Y, color::Green);
  else canvas_->frame(0, SET_Y, W, H - SET_Y, color::Green);
  label((W - text_width(JERSEY_20, set.s)) / 2, SET_Y + 8, JERSEY_20, set.s, ready ? color::Dark : color::Green, W - 8);
  zone(0, SET_Y, W, H - SET_Y, Act::Set);
}

bool TalksScreen::frame(FrameCtx& ctx, Canvas& canvas, Palette&, const WallTime& wall) {
  t_ms_ = ctx.t_ms;
  wall_ = wall;
  now_ = wall.unix_s < 0 ? 0 : wall.unix_s > int64_t(UINT32_MAX) - 86400 ? UINT32_MAX - 86400 : uint32_t(wall.unix_s);
  // The time arrived over WiFi while someone was being asked for it.
  if (wall.trust != TimeTrust::Certain) net::want_time();
  if (view_ == View::Clock && asked_ && wall.trust == TimeTrust::Certain) go(View::Halls);
  if (view_ == View::Halls && wall.trust == TimeTrust::None) go(View::Clock);
  if (view_ == View::Closed || t_ms_ - tapped_ms_ >= TIMEOUT_MS) {
    view_ = View::Closed;
    return false;
  }
  canvas_ = &canvas;
  canvas.fill(color::Dark);
  zone_count_ = 0;
  switch (view_) {
    case View::Halls: halls(); break;
    case View::Hall: hall(); break;
    case View::Clock: set_clock(); break;
    case View::Closed: break;
  }
  return true;
}
