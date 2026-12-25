#include "ui/talks.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "assets/citizens.h"
#include "assets/fonts.h"
#include "hal/clock.h"
#include "schedule/schedule_data.h"

using namespace assets;
using schedule::HamburgTime;
using schedule::NowNext;
using schedule::Phase;
using schedule::Room;
using schedule::Talk;

namespace {

constexpr int HEADER = 28;                 // the height of the bar on top
constexpr int ROW = (H - 30) / schedule::kRooms;
constexpr int CLOCK_X = 194, CLOCK_W = 76, CLOSE_X = 274;
constexpr int TAG_W = 78, TITLE_X = 83, TITLE_W = W - 6 - TITLE_X;

// A long title shows its beginning for longer than the rest.
constexpr uint32_t FIRST_PAGE_MS = 4000, PAGE_MS = 3000, ROLL_MS = 240;
constexpr uint32_t PRESS_MS = 160;

// Each hall's color, the same everywhere. Orange is for a time that may be wrong.
constexpr uint8_t HALL_COLOR[schedule::kRooms] = {color::Green, color::Yellow, color::Pink, color::Teal, color::Lavender};
constexpr uint8_t WARNING = color::Orange;
constexpr int FIRST_DAY = 27, LAST_DAY = 30;

std::atomic<const schedule::Schedule*> given{nullptr};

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

void copy(char (&to)[schedule::kMaxText + 1], std::string_view from) {
  const size_t n = from.size() < sizeof to ? from.size() : sizeof to - 1;
  memcpy(to, from.data(), n);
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

// A box that fills up from the left: color on dark where it's empty, dark on color where it's full.
void gauge(Canvas& canvas, int x, int y, int w, int h, uint8_t c, int filled) {
  canvas.frame(x, y, w, h, c);
  for (int j = y + 1; j < y + h - 1; j++) {
    uint8_t* row = canvas.px + j * W;
    for (int i = x + 1; i < x + filled && i < x + w - 1; i++) row[i] = row[i] == c ? uint8_t(color::Dark) : c;
  }
}

// Whether a hall is between two days rather than in a break.
bool at_night(const schedule::Schedule& s, Room room, const NowNext& at) {
  return at.phase == Phase::Gap && schedule::hamburg_time(s.talk(room, at.next - 1).start).congress_day !=
                                       schedule::hamburg_time(s.talk(room, at.next).start).congress_day;
}

int part(const Talk& t, uint32_t now, int of) {
  return now <= t.start ? 0 : now >= t.end ? of : int(uint64_t(now - t.start) * uint32_t(of) / (t.end - t.start));
}

}  // namespace

void talks_use_schedule(const schedule::Schedule* s) { given = s; }

// ------------------------------------------------------------------------------ What a tap does

void TalksScreen::open(FrameCtx& ctx, Canvas&, Palette&, const WallTime& wall) {
  schedule_ = given;
  if (!schedule_) {
    if (!built_in_.count()) built_in_.open(schedule::kBuiltIn, schedule::kBuiltInSize);
    schedule_ = &built_in_;
  }
  titles_ = ctx.arena.make<Title>(schedule::kRooms);
  wall_ = wall;
  t_ms_ = tapped_ms_ = 0;
  press_ = {};
  cramped_ = false;
  asked_ = wall.trust == TimeTrust::None;
  go(asked_ ? View::Clock : View::Halls);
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
  for (int i = 0; i < zone_count_; i++) {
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
      if (!day_) break;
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
  digit_[0] = 1, digit_[1] = 2, digit_[2] = digit_[3] = 0;
  if (wall_.trust == TimeTrust::None) return;
  const HamburgTime h = schedule::hamburg_time(uint32_t(wall_.unix_s));
  digit_[0] = int8_t(h.hour / 10), digit_[1] = int8_t(h.hour % 10);
  digit_[2] = int8_t(h.minute / 10), digit_[3] = int8_t(h.minute % 10);
  if (h.month == 12 && h.day >= FIRST_DAY && h.day <= LAST_DAY) day_ = int8_t(h.day);
}

void TalksScreen::change_digit(int digit, int by) {
  const int limit[4] = {3, digit_[0] == 2 ? 4 : 10, 6, 10};
  digit_[digit] = int8_t((digit_[digit] + by + limit[digit]) % limit[digit]);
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

void TalksScreen::close_button() {
  canvas_->frame(CLOSE_X, 0, W - CLOSE_X, HEADER, color::Light);
  canvas_->frame(CLOSE_X + 1, 1, W - CLOSE_X - 2, HEADER - 2, color::Light);
  cross(*canvas_, (CLOSE_X + W) / 2, HEADER / 2, 7, color::Light);
  zone(CLOSE_X - 3, 0, W - CLOSE_X + 3, HEADER + 2, Act::Close);
}

void TalksScreen::back_button(int w) {
  canvas_->rect(0, 0, 42, HEADER, color::Light);
  arrow_left(*canvas_, 21, HEADER / 2, color::Dark);
  zone(0, 0, w, HEADER + 2, Act::Back);
}

void TalksScreen::clock_button(int x, int w) {
  const bool sure = wall_.trust == TimeTrust::Certain;
  const uint8_t ink = sure ? color::Light : color::Dark;
  if (!sure) canvas_->rect(CLOCK_X, 0, CLOCK_W, HEADER, WARNING);
  const Text t = clock_text(now_);
  const int room = CLOCK_W - (sure ? 0 : 12);
  label(CLOCK_X + (room - text_width(JERSEY_20, t.s)) / 2 + 1, 4, JERSEY_20, t.s, ink, room);
  if (!sure) label(CLOCK_X + room - 2, 4, JERSEY_20, "?", ink, 14);
  zone(x, 0, w, HEADER + 2, Act::Clock);
}

// A title in the overview: one large line where it fits, or two small ones, which show all of most
// titles. The rest of a longer one rolls in, two lines at a time, and each pair stands still for a while.
void TalksScreen::draw_title(Title& title, int x, int y) {
  const Font& font = *title.font;
  if (title.count == 1) {
    draw_text(*canvas_, font, x, line_y(font, &font == &JERSEY_20 ? y + 5 : y + 10), title.lines[0], color::Light);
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
      draw_between(*canvas_, font, x, top + i * PITCH - rolled, title.lines[line], color::Light, y, y + WINDOW + 3);
  }
  // Which part of the title this is.
  for (int i = 0; pages > 1 && i < pages; i++)
    canvas_->rect(W - 4, y + 3 + i * 24 / pages, 4, 24 / pages - 2, uint8_t(i == page ? color::Light : color::Forest));
}

// -------------------------------------------------------------------------------- All five halls

void TalksScreen::halls() {
  const HamburgTime h = schedule::hamburg_time(now_);
  if (wall_.trust == TimeTrust::Certain) {
    uint32_t first = 0;
    for (int r = 0; r < schedule::kRooms; r++) {
      const Talk t = schedule_->talk(Room(r), 0);
      if (t.start && (!first || t.start < first)) first = t.start;
    }
    const Text left = now_ < first      ? format("Starts in %s", span(now_, first).s)
                      : h.congress_day ? format("%s %d \u00b7 Day %d", weekday(now_), h.day, h.congress_day)
                                        : format("%s %d", weekday(now_), h.day);
    label(6, 4, JERSEY_20, left.s, color::Light, CLOCK_X - 10);
  } else {
    canvas_->rect(0, 0, CLOCK_X, HEADER, WARNING);
    label(6, 4, JERSEY_20, "Is it really", color::Dark, CLOCK_X - 10);
  }
  clock_button(0, CLOSE_X - 3);
  close_button();
  if (schedule_->over(now_)) return all_over();
  for (int r = 0; r < schedule::kRooms; r++) hall_row(r, 30 + r * ROW);
}

void TalksScreen::hall_row(int r, int y) {
  const Room room = Room(r);
  const uint8_t c = HALL_COLOR[r];
  const NowNext at = schedule_->at(room, now_);
  const bool running = at.phase == Phase::Running;
  const int main = running ? at.now : at.next;
  const Talk talk = schedule_->talk(room, main), next = schedule_->talk(room, at.next);
  const char* about = wall_.trust == TimeTrust::Certain ? "" : "~";

  // The hall's name, and below it how far along the talk is, or how long until the next.
  canvas_->rect(0, y, TAG_W, 20, c);
  const char* name = schedule::room_name(room);
  label((TAG_W - text_width(JERSEY_10, name)) / 2, y + 5, JERSEY_10, name, color::Dark, TAG_W - 4);
  const Text time = running ? format("%s%s%s", about, span(now_, talk.end).s, *about || talk.end - now_ > 99 * 60 ? "" : " left")
                    : main >= 0 ? format("%sin %s", about, span(now_, talk.start).s)
                                : format("%s", at.phase == Phase::Over ? "over" : "empty");
  label((TAG_W - text_width(JERSEY_10, time.s)) / 2, y + 25, JERSEY_10, time.s, c, TAG_W - 4);
  gauge(*canvas_, 0, y + 20, TAG_W, ROW - 22, c, running ? part(talk, now_, TAG_W) : 0);
  zone(0, y, W, ROW, Act::Hall, r);

  if (main < 0) {
    label(TITLE_X, y + 10, JERSEY_10, at.phase == Phase::Over ? "That was the last talk" : "No talks here", color::Sage, TITLE_W);
    if (at.phase == Phase::Over) label(TITLE_X, y + 30, JERSEY_10, "See you next year", c, TITLE_W);
    return;
  }
  Title& title = titles_[r];
  if (title.talk != main) {
    title.talk = main;
    title.since = t_ms_ + uint32_t(r) * 120;  // so that they don't all roll at once
    copy(title.text, talk.title);
    title.font = text_width(JERSEY_20, title.text) <= TITLE_W ? &JERSEY_20 : &JERSEY_10;
    title.count = wrap_text(*title.font, title.text, TITLE_W, title.lines, MAX_LINES);
  }
  draw_title(title, TITLE_X, y);

  if (running && at.next >= 0) {
    // What comes next: when, and what.
    const bool today = day_number(next.start) == day_number(now_) || next.start - now_ < 6 * 3600;
    const Text when = today ? clock_text(next.start) : format("%s %s", weekday(next.start), clock_text(next.start).s);
    const int x = label(TITLE_X, y + 30, JERSEY_10, when.s, c, TITLE_W) + 5;
    one_line(*canvas_, JERSEY_10, x, y + 30, W - x, next.title, color::Sage);
  } else if (running) {
    label(TITLE_X, y + 30, JERSEY_10, "The last talk here", c, TITLE_W);
  } else {
    const bool today = day_number(next.start) == day_number(now_);
    const Text when = today ? clock_text(next.start) : format("%s %s", weekday(next.start), clock_text(next.start).s);
    const char* what = at.phase == Phase::Before ? "First talk" : at_night(*schedule_, room, at) ? "No talks until" : "Break until";
    label(TITLE_X, y + 30, JERSEY_10, format("%s %s", what, when.s).s, c, TITLE_W);
  }
}

void TalksScreen::all_over() {
  draw(*canvas_, MONA_200, 0, 34, 60, 0, t_ms_ % 4000 < 150 ? 100 : 0);
  label(186, 80, JERSEY_30, "That's", color::Green, W - 186);
  label(186, 122, JERSEY_30, "it!", color::Green, W - 186);
  label(186, 180, JERSEY_20, "See you", color::Light, W - 186);
  label(186, 206, JERSEY_20, "next year", color::Light, W - 186);
}

// -------------------------------------------------------------------------------------- One hall

void TalksScreen::hall() {
  const int r = int(room_);
  const uint8_t c = HALL_COLOR[r];
  back_button(CLOCK_X - 2);
  canvas_->rect(44, 0, CLOCK_X - 48, HEADER, c);
  label(52, 4, JERSEY_20, schedule::room_name(room_), color::Dark, CLOCK_X - 60);
  clock_button(CLOCK_X - 2, CLOSE_X - 1 - CLOCK_X);
  close_button();

  const NowNext at = schedule_->at(room_, now_);
  const int current = at.now >= 0 ? at.now : at.next;
  if (picked_ >= 0 && (current < 0 || picked_ <= current)) picked_ = -1;  // time has caught up with it
  shown_ = picked_ >= 0 ? picked_ : current;
  if (shown_ < 0) {
    const bool over = at.phase == Phase::Over;
    label(6, 90, JERSEY_40, over ? "That's it!" : "No talks", c, W - 12);
    if (over) label(6, 150, JERSEY_20, "See you next year", color::Light, W - 12);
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
    if (!count && H - y >= 20) label(6, H - 14, JERSEY_10, "The last talk here", c, W - 12);
    return;
  }
  int h = (H - y) / rows;
  if (h > 40) h = 40;
  y = H - rows * h;
  for (int i = 0; i < rows; i++, y += h) {
    const Talk t = schedule_->talk(room_, later + i);
    canvas_->hline(0, y, W, c);
    const int top = y + (h - 20) / 2 + 1;
    label(6, top, JERSEY_20, clock_text(t.start).s, c, 66);
    int x = 76;
    if (day_number(t.start) != day_number(now_)) x = label(x, top + 5, JERSEY_10, weekday(t.start), c, 30) + 6;
    char s[schedule::kMaxText + 1];
    copy(s, t.title);
    TextLine lines[2];
    const int n = wrap_text(JERSEY_10, s, W - 4 - x, lines, 2);
    for (int k = 0; k < n; k++)
      draw_text(*canvas_, JERSEY_10, x, line_y(JERSEY_10, y + (h - n * 14 + 4) / 2 + k * 14 + 1), lines[k], color::Light);
    zone(0, y, W, h, Act::Talk, later + i);
  }
}

// One talk in full. Returns where the space below it begins.
int TalksScreen::hall_talk(const Talk& talk, int later) {
  const uint8_t c = HALL_COLOR[int(room_)];
  const bool running = now_ >= talk.start && now_ < talk.end;
  const NowNext at = schedule_->at(room_, now_);
  const bool on_break = at.phase == Phase::Gap && !at_night(*schedule_, room_, at);
  const char* about = wall_.trust == TimeTrust::Certain ? "" : "~";

  // Now or later, from when to when, the language, and how long.
  int y = 34;
  const bool other_day = day_number(talk.start) != day_number(now_);
  const char* state = running ? "NOW" : other_day ? weekday(talk.start) : picked_ >= 0 ? "LATER" : on_break ? "BREAK" : "NEXT";
  const int state_w = text_width(JERSEY_10, state) + 10;
  canvas_->rect(6, y, state_w, 20, c);
  label(11, y + 5, JERSEY_10, state, color::Dark, 60);
  int x = label(6 + state_w + 7, y, JERSEY_20, format("%s\u2013%s", clock_text(talk.start).s, clock_text(talk.end).s).s, c, 150) + 5;
  if (!talk.language.empty()) {
    char lang[3] = {char(talk.language[0] - 32), char(talk.language[1] - 32), 0};
    const int w = text_width(JERSEY_10, lang) + 7;
    canvas_->frame(x, y + 1, w, 18, color::Light);
    label(x + 4, y + 5, JERSEY_10, lang, color::Light, 20);
    x += w + 5;
  }
  const Text time = running ? format("%s%s%s", about, span(now_, talk.end).s, *about ? "" : " left") : format("%sin %s", about, span(now_, talk.start).s);
  label(W - 6 - text_width(JERSEY_10, time.s), y + 5, JERSEY_10, time.s, color::Light, W - 6 - x);
  y += 24;
  if (running) {
    canvas_->rect(6, y, W - 12, 5, color::Forest);
    canvas_->rect(6, y, part(talk, now_, W - 12), 5, c);
  } else {
    canvas_->hline(6, y + 2, W - 12, c);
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
  for (int i = 0; i < n; i++, y += pitch) draw_text(*canvas_, *font, 6, line_y(*font, y), lines[i], color::Light);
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
  if (known) back_button(CLOSE_X - 3);
  label(known ? 52 : 6, 4, JERSEY_20, "Time in Hamburg", color::Light, CLOSE_X - 56);
  close_button();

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
    const Text d = format("%d", digit_[i]);
    label(cx - text_width(JERSEY_40, d.s) / 2 + 2, DIGIT_Y, JERSEY_40, d.s, color::Light, w);
  }
  canvas_->rect(157, DIGIT_Y + 8, 6, 6, color::Light);
  canvas_->rect(157, DIGIT_Y + 26, 6, 6, color::Light);

  const Text set = day_ ? format("Set %s %d, %d%d:%d%d", weekday(uint32_t(schedule::kEventBegin) + uint32_t(day_ - FIRST_DAY) * 86400),
                                 day_, digit_[0], digit_[1], digit_[2], digit_[3])
                        : format("First pick a day");
  if (day_) canvas_->rect(0, SET_Y, W, H - SET_Y, color::Green);
  else canvas_->frame(0, SET_Y, W, H - SET_Y, color::Green);
  label((W - text_width(JERSEY_20, set.s)) / 2, SET_Y + 8, JERSEY_20, set.s, day_ ? color::Dark : color::Green, W - 8);
  zone(0, SET_Y, W, H - SET_Y, Act::Set);
}

bool TalksScreen::frame(FrameCtx& ctx, Canvas& canvas, Palette&, const WallTime& wall) {
  t_ms_ = ctx.t_ms;
  wall_ = wall;
  now_ = wall.unix_s < 0 ? 0 : wall.unix_s > int64_t(UINT32_MAX) - 86400 ? UINT32_MAX - 86400 : uint32_t(wall.unix_s);
  // The time arrived over WiFi while someone was being asked for it.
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
