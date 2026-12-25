#include "ui/alert.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "assets/citizens.h"
#include "assets/fonts.h"
#include "ui/talks.h"

using namespace assets;
using schedule::Room;
using schedule::Schedule;
using schedule::Talk;

Interruption* talk_alert() {
  static TalkAlert alert;
  return &alert;
}

namespace {

// ---- The times, in milliseconds

constexpr uint32_t OPENING = 2700, SUMMARY = 4300;
constexpr uint32_t ONE_TALK = 12000;                 // a round with its opening; an alert is two of them
constexpr uint32_t MOST = 19000, LEAST_PAGE = 2400;  // for several talks: a round, and a page of a title
constexpr uint32_t COUNT_STEP = 330;                 // while the minutes turn from the last one
constexpr uint32_t BIG_LATER = 200;                  // in the second round, they follow the line above them
constexpr uint32_t TURN = 2200;                      // from one text of a row that has two to the other
constexpr uint32_t BLINK = 500;                      // of the lamp: twice that is a full cycle

// ---- The colors: each style is four of the palette's, for the upper and lower half of a flap, its
// letter, and its letter while it still turns. That one is dim, so that a board full of turning
// flaps doesn't flicker.

enum : uint8_t { TOP, BOTTOM, INK, TURNING, PER_STYLE };
enum Style : uint8_t { Plain, Urgent, Yellow, FirstTalk };
constexpr uint8_t full(int talk) { return uint8_t(FirstTalk + talk * 2); }    // dark on the hall's color
constexpr uint8_t letters(int talk) { return uint8_t(full(talk) + 1); }  // the other way round
constexpr uint8_t STYLES = FirstTalk + 2 * TalkAlert::MOST_TALKS;
constexpr uint8_t color_of(int style, int which) { return uint8_t(color::FirstFree + style * PER_STYLE + which); }
constexpr uint8_t RED = color_of(STYLES, 0), GOLD = RED + 1;  // the flag's
constexpr uint32_t FACE_TOP = 0x1E321C, FACE_BOTTOM = 0x14240F, CYBER_YELLOW = 0xF3EC19;

// ---- Letters, as 7 x 13 dots: capitals are in rows 1 to 10

constexpr int DOTS_W = 7, DOTS_H = 13;
struct Letter {
  uint8_t rows[DOTS_H];  // the leftmost dot is bit 6
  uint8_t w;
};
constexpr uint16_t BLANK = ' ', FLAG_LEFT = 1, FLAG_RIGHT = 2, LAMP = 3, HYPHEN = '-', ELLIPSIS = 0x2026;

// Those that are wider in Jersey 10, redrawn.
struct Narrow {
  uint16_t code;
  uint8_t w, rows[10];
};
constexpr Narrow NARROW[] = {
    {'M', 7, {0b1100011, 0b1110111, 0b1111111, 0b1101011, 0b1101011, 0b1100011, 0b1100011, 0b1100011, 0b1100011, 0b1100011}},
    {'N', 7, {0b1100011, 0b1110011, 0b1110011, 0b1111011, 0b1111011, 0b1101111, 0b1101111, 0b1100111, 0b1100111, 0b1100011}},
    {'W', 7, {0b1100011, 0b1100011, 0b1100011, 0b1100011, 0b1101011, 0b1101011, 0b1101011, 0b1111111, 0b1110111, 0b0100010}},
    {'Y', 6, {0b1100110, 0b1100110, 0b1100110, 0b1100110, 0b1111110, 0b0111100, 0b0011000, 0b0011000, 0b0011000, 0b0011000}},
    {'Z', 7, {0b1111111, 0b1111111, 0b0000111, 0b0000110, 0b0001100, 0b0011000, 0b0110000, 0b1110000, 0b1111111, 0b1111111}},
    {'&', 7, {0b0111000, 0b1111100, 0b1101100, 0b1111100, 0b0111000, 0b1111011, 0b1101111, 0b1100110, 0b1111111, 0b0111011}},
    {LAMP, 7, {0, 0b0011100, 0b0111110, 0b1111111, 0b1111111, 0b1111111, 0b0111110, 0b0011100, 0, 0}},
};

// Any character of the font. Wide ones lose columns that repeat, and tall ones, which are capitals
// with an accent, rows that do.
Letter letter(uint16_t code) {
  Letter l{};
  if (code == BLANK || code == FLAG_LEFT || code == FLAG_RIGHT) return l;
  for (const Narrow& n : NARROW) {
    if (n.code != code) continue;
    memcpy(l.rows + 1, n.rows, sizeof n.rows);
    l.w = n.w;
    return l;
  }
  const Glyph* g = JERSEY_10.find(code);
  if (!g || !g->w || !g->h) return l;
  constexpr int TALL = 20;
  uint16_t row[TALL];
  int w = std::min<int>(g->w, 16), h = std::min<int>(g->h, TALL);
  const int stride = (g->w + 7) / 8;
  for (int j = 0; j < h; j++) {
    const uint8_t* b = JERSEY_10.bits + g->offset + j * stride;
    row[j] = uint16_t((b[0] << 8 | (stride > 1 ? b[1] : 0)) >> (16 - w));
  }
  while (w > DOTS_W) {
    int drop = w / 2, least = TALL + 1;
    for (int i = 0; i + 1 < w; i++) {
      int ink = 0;
      bool same = true;
      for (int j = 0; j < h; j++) same &= (row[j] >> i & 1) == (row[j] >> (i + 1) & 1), ink += row[j] >> i & 1;
      if (same && ink < least) least = ink, drop = i;
    }
    for (int j = 0; j < h; j++) row[j] = uint16_t((row[j] >> (drop + 1)) << drop | (row[j] & ((1 << drop) - 1)));
    w--;
  }
  int top = g->dy - 2;  // the capitals' top is in the font's row 3
  while (top < 0 && h > 1) {
    int drop = h / 2;
    for (int j = 0; j + 1 < h; j++)
      if (row[j] == row[j + 1]) drop = j;
    for (int j = drop; j + 1 < h; j++) row[j] = row[j + 1];
    h--, top++;
  }
  for (int j = 0; j < h && top + j < DOTS_H; j++) l.rows[top + j] = uint8_t(row[j]);
  l.w = uint8_t(w);
  return l;
}

// How the flaps follow one another on their way to a letter.
constexpr char DRUM[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:-";
constexpr int DRUM_SIZE = sizeof DRUM - 1;
uint16_t before_on_drum(uint16_t code, int steps) {
  const char* at = code > ' ' && code < 127 ? strchr(DRUM, char(code)) : nullptr;
  return uint8_t(DRUM[((at ? int(at - DRUM) : 0) + DRUM_SIZE - steps) % DRUM_SIZE]);
}

uint16_t capital(uint32_t c) {
  if (c >= 'a' && c <= 'z') return uint16_t(c - 32);
  if (c == 0xDF) return 0x1E9E;
  if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return uint16_t(c - 32);
  if (c == 0xFF) return 0x178;
  const bool odd = (c >= 0x100 && c <= 0x137 && c != 0x131) || (c >= 0x14A && c <= 0x177);
  const bool even = (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E);
  if ((odd && c & 1) || (even && !(c & 1))) return uint16_t(c - 1);
  if (c == 0x219 || c == 0x21B) return uint16_t(c - 1);
  return c > 0xFFFF ? 0xFFFD : uint16_t(c);
}

// ---- What a row of flaps is, and how it's painted

struct Flap {
  uint16_t from, to;
  uint8_t from_style, to_style;
  uint8_t steps;    // how many times it turns
  uint8_t painted;  // which part of that is on the canvas
  bool bare;        // below it is still something else, which it covers
  bool still;
  uint32_t begin;
};

struct Row {
  Flap* flaps;
  int16_t x, y, w, h;  // of a flap, with the gap after it
  uint8_t count, zoom, gap;
  uint8_t below;       // rows of the canvas between this and what follows
  uint16_t period;     // for one turn
  bool countdown;      // the flaps are digits and count down
  const uint8_t* bits; // one flap with a text of its own, 40 bytes for each row, or nullptr
  bool on;
};

struct Side {
  Letter letter;
  uint16_t code;
  uint8_t style;
  bool turning;
};

// A row of the canvas from a row of a flap's face, which is w x h large.
void paint_line(uint8_t* out, const Row& row, const Side& side, int w, int h, int v) {
  memset(out, color_of(side.style, v < h / 2 ? TOP : BOTTOM), size_t(w));
  const uint8_t ink = color_of(side.style, side.turning ? TURNING : INK);
  if (row.bits) {
    const uint8_t* bits = row.bits + v * (W / 8);
    for (int i = 0; i < W / 8; i++, out += 8)
      for (uint8_t b = bits[i], k = 0; b; b = uint8_t(b << 1), k++)
        if (b & 0x80) out[k] = ink;
    return;
  }
  if (side.code == FLAG_LEFT || side.code == FLAG_RIGHT) {  // three stripes of 5 px, over both flaps
    const int at = v - (h - 17) / 2;
    if (at < 0 || at >= 17) return;
    const uint8_t c = at == 0 || at == 16 ? uint8_t(color::Light) : at < 6 ? uint8_t(color::Black) : at < 11 ? RED : GOLD;
    const bool left = side.code == FLAG_LEFT;
    memset(out + (left ? 1 : 0), c, size_t(w - 1));
    out[left ? 1 : w - 2] = color::Light;
    if (!left) out[w - 1] = color_of(side.style, v < h / 2 ? TOP : BOTTOM);
    return;
  }
  const int zoom = row.zoom, dot = v - (h - 10 * zoom) / 2 + zoom;
  if (dot < 0 || dot >= DOTS_H * zoom || !side.letter.w) return;
  const uint8_t dots = side.letter.rows[dot / zoom];
  out += (w - side.letter.w * zoom) / 2;
  for (int i = side.letter.w - 1; i >= 0; i--, out += zoom)
    if (dots >> i & 1) memset(out, ink, size_t(zoom));
}

// A flap at `phase` / 256 of its turn from one side to the next. The upper half of the old one falls
// down to the middle, and goes on as the lower half of the new one.
void paint_flap(Canvas& canvas, const Row& row, int x, const Side& from, const Side& to, int phase, bool bare) {
  const int w = row.w - row.gap, h = row.h - row.gap, half = h / 2;
  uint8_t* px = canvas.px + row.y * W + x;
  const int upper = phase < 128 ? half * (128 - phase) >> 7 : 0, lower = phase < 128 ? 0 : (h - half) * (phase - 128) >> 7;
  for (int v = 0; v < h; v++, px += W) {
    if (v < half) {
      if (v >= half - upper) paint_line(px, row, from, w, h, (v - half + upper) * half / upper);
      else paint_line(px, row, to, w, h, v);
    } else if (v < half + lower) {
      paint_line(px, row, to, w, h, half + (v - half) * (h - half) / lower);
    } else if (!bare) {
      paint_line(px, row, from, w, h, v);
    }
    // The hinge, which would cut small letters in two.
    if (row.zoom > 2 && !row.bits && (v == half - 1 || (row.zoom > 4 && v == half)) && (!bare || v < half + lower || v < half))
      memset(px, color::Dark, size_t(w));
  }
}

// ---- A talk

constexpr int MOST_LINES = 24;
struct Line {
  uint8_t from, count;
  uint16_t tail;  // a hyphen or an ellipsis, or 0
};
struct Announced {
  char title[schedule::kMaxText + 1], speakers[schedule::kMaxText + 1];
  uint16_t code[schedule::kMaxText + 1];  // the title in capitals
  uint8_t codes;
  Line line[MOST_LINES];
  uint8_t lines, zoom, pages, page_lines;
  uint32_t start;
  Room room;
  uint8_t minutes;
  bool german, cut;  // cut: the title isn't complete, or a word is broken
  bool urgent() const { return minutes <= TalkAlert::MINUTES[1]; }
};

void copy(char (&to)[schedule::kMaxText + 1], std::string_view from) {
  const size_t n = std::min(from.size(), sizeof to - 1);
  if (n) memcpy(to, from.data(), n);
  to[n] = 0;
}

// Breaks the title into lines of `columns` flaps. False if it takes more than `most`, or cuts a word.
bool wrap(Announced& a, int columns, int most) {
  a.lines = 0;
  bool whole = true;
  int at = 0;
  while (true) {
    while (at < a.codes && a.code[at] == BLANK) at++;
    if (at == a.codes) return whole;
    if (a.lines == most) {
      // What doesn't fit ends in an ellipsis.
      Line& l = a.line[most - 1];
      if (l.count == columns) l.count--;
      l.tail = ELLIPSIS;
      return false;
    }
    Line& l = a.line[a.lines++];
    l = {uint8_t(at), 0, 0};
    int end = at;  // of what fits, up to a space or after a hyphen
    for (int i = at; i <= a.codes && i - at <= columns; i++) {
      if (i == a.codes || a.code[i] == BLANK) end = i;
      else if (i - at >= 3 && i + 1 < a.codes && (a.code[i - 1] == '-' || a.code[i - 1] == '/') && a.code[i] != '/') end = i;
      if (i == a.codes) break;
    }
    if (end == at) end = at + columns - 1, l.tail = HYPHEN, whole = false;
    l.count = uint8_t(end - at);
    at = end;
  }
}

constexpr int TITLE_Y = 84, TITLE_H = H - TITLE_Y;
struct Grid {
  uint8_t zoom, columns, rows, w, h;
};
constexpr Grid GRIDS[] = {{4, 10, 3, 32, 52}, {3, 13, 4, 24, 39}, {2, 20, 6, 16, 26}};
const Grid& grid(int zoom) { return GRIDS[4 - zoom]; }

// The title as large as it can be, with room for the speakers, or on several pages.
void lay_out(Announced& a) {
  a.codes = 0;
  for (const char* p = a.title; const uint32_t c = utf8_next(p);) {
    const Glyph* g = JERSEY_10.find(c);
    if (g && g->advance) a.code[a.codes++] = c == 0xA0 ? uint16_t(BLANK) : capital(c);
  }
  a.pages = 1, a.cut = false;
  for (const Grid& g : GRIDS) {
    a.zoom = g.zoom;
    if (wrap(a, g.columns, g.rows - (*a.speakers ? 1 : 0))) return void(a.page_lines = a.lines);
  }
  a.cut = !wrap(a, GRIDS[2].columns, MOST_LINES);
  const int rows = GRIDS[2].rows;
  a.pages = uint8_t(std::max(1, (a.lines + rows - 1) / rows));
  a.page_lines = uint8_t((a.lines + a.pages - 1) / a.pages);
}

// Writes a line of text into rows of 40 bytes, its line's top left at (x, y).
void print(uint8_t* bits, int h, const Font& font, int x, int y, const TextLine& line) {
  const auto put = [&](uint32_t code) {
    const Glyph* g = font.find(code);
    if (!g) return;
    const uint8_t* from = font.bits + g->offset;
    for (int j = 0; j < g->h; j++, from += (g->w + 7) / 8) {
      const int v = y + g->dy + j;
      if (v < 0 || v >= h) continue;
      for (int i = 0; i < g->w; i++) {
        const int u = x + g->dx + i;
        if (from[i >> 3] & 0x80 >> (i & 7) && unsigned(u) < unsigned(W)) bits[v * (W / 8) + (u >> 3)] |= uint8_t(0x80 >> (u & 7));
      }
    }
    x += g->advance;
  };
  for (const char *p = line.text, *end = p + line.bytes; p < end;) put(utf8_next(p));
  if (line.tail == TextLine::Hyphen) put('-');
  if (line.tail == TextLine::Ellipsis) put(ELLIPSIS);
}

// A text on one wide flap. The larger font goes as long as all of it fits, or with `large` as long as
// there's room for a line: what doesn't fit then ends in an ellipsis.
void print_text(uint8_t* bits, int h, const char* text, bool large) {
  memset(bits, 0, size_t(h) * (W / 8));
  constexpr int LEFT = 1, WIDTH = W - LEFT - 3, BELOW = 4;  // BELOW: what hangs below the last line
  TextLine lines[8];
  const Font* font = &JERSEY_20;
  int pitch = 23, n = wrap_text(*font, text, WIDTH, lines, std::clamp((h + pitch - 20 - BELOW) / pitch, 1, 8));
  if (!n) return;
  if (h < 20 + BELOW || (!large && lines[n - 1].tail == TextLine::Ellipsis)) {
    font = &JERSEY_10, pitch = 13;
    n = wrap_text(*font, text, WIDTH, lines, std::clamp(h / pitch, 1, 8));
  }
  const int cap = font == &JERSEY_20 ? 20 : 10;
  const int top = std::max(0, (h - (n - 1) * pitch - cap - (cap == 20 ? BELOW : 2)) / 2);
  for (int i = 0; i < n; i++) print(bits, h, *font, LEFT, top + i * pitch - (font->ascent - cap), lines[i]);
}

}  // namespace

// ---- The board

struct AlertBoard {
  enum class Kind : uint8_t { Opening, Page, Summary };
  struct Scene {
    uint32_t at;
    Kind kind;
    uint8_t talk, page;
  };
  static constexpr int MOST_SCENES = 2 + TalkAlert::MOST_TALKS * 4, MOST_ROWS = 10, FLAPS = 10 + 20 + 120;

  Announced talk[TalkAlert::MOST_TALKS];
  int talks;
  Scene scene[MOST_SCENES];
  int scenes, now;       // now: which of them is on the board
  Flap flaps[FLAPS];
  Row row[MOST_ROWS];    // from top to bottom
  int rows;
  uint8_t bits[W / 8 * H];  // of the wide flaps
  uint32_t turned, turns;  // when the texts that take turns last did
  const Citizen* citizen;
  uint32_t citizen_from;
  int look;  // how the citizen was painted
  const Citizen* company[2];  // beside the minutes, or nullptr
  uint32_t t;
  uint32_t round, begun;  // how long a round is, and when this one began
  bool again;             // it's the second one
  bool by_hand;           // asked for by the console, so the minutes aren't the real ones

  // A row whose flaps cover whatever is there, unless it is already like that.
  Row& set_row(int i, Flap* f, int y, int count, int zoom, int w, int h, int below) {
    Row& r = row[i];
    if (r.on && r.flaps == f && r.y == y && r.count == count && r.zoom == zoom && !r.bits) return r;
    r = {};
    r.flaps = f, r.y = int16_t(y), r.w = int16_t(w), r.h = int16_t(h);
    r.count = uint8_t(count), r.zoom = uint8_t(zoom), r.gap = zoom > 4 ? 4 : 1, r.below = uint8_t(below);
    r.on = true;
    for (int k = 0; k < count; k++) f[k] = {BLANK, BLANK, Plain, Plain, 0, 255, true, true, 0};
    return r;
  }

  // Sends a flap on its way to a letter. It arrives after `delay`, and some turns.
  void send(Row& r, int i, uint16_t code, uint8_t style, uint32_t delay, int steps) {
    Flap& f = r.flaps[i];
    if (!f.bare && f.to == code && f.to_style == style) return;
    f.from = f.to, f.from_style = f.to_style;
    f.to = code, f.to_style = style;
    f.begin = t + delay, f.steps = uint8_t(steps), f.painted = 255, f.still = false;
  }

  // Random, but the same for the same flap.
  static int chance(int a, int b, int of) {
    uint32_t v = uint32_t(a) * 0x9E3779B1u ^ uint32_t(b + 7) * 0x85EBCA77u;
    v = (v ^ v >> 15) * 0x2C1B3C6Du;
    return int((v >> 16) * uint32_t(of) >> 16);
  }

  // Sends flaps `from` to `to` to a text, which starts at `from` or ends before `to`.
  void write(Row& r, int from, int to, const char* text, uint8_t style, uint8_t rest, uint32_t delay, bool right = false) {
    const int n = int(strlen(text)), first = right ? to - n : from;
    for (int i = from; i < to; i++) {
      const bool in = i >= first && i < first + n;
      place(r, i, in ? uint16_t(uint8_t(text[i - first])) : BLANK, in ? style : rest, delay);
    }
  }
  void place(Row& r, int i, uint16_t code, uint8_t style, uint32_t delay) {
    const int about = i * 260 / r.count;  // they come from the left
    send(r, i, code, style, delay + uint32_t(about + chance(i, r.y, 90)), 3 + chance(i, r.y + 1, 4));
  }

  // "TALKS IN 10 MINUTES", on three lines. What it's about is there from the first moment on, before
  // the flaps below come to rest.
  void open() {
    const Announced& a = talk[0];
    const bool urgent = a.urgent(), two = a.minutes > 9;
    citizen = company[0] = company[1] = nullptr, look = -1;
    const uint8_t loud = urgent ? uint8_t(Urgent) : full(0);

    Row& about = set_row(0, flaps, 0, 10, 4, 32, 52, 2);
    about.period = 70;
    const char* text = talks > 1 ? " TALKS IN " : " TALK IN  ";
    for (int i = 0; i < 10; i++) {
      if (again) place(about, i, uint8_t(text[i]), loud, 0);
      else send(about, i, uint8_t(text[i]), loud, 0, 1);
    }

    Row& big = set_row(1, flaps + 10, 54, two ? 2 : 1, 12, two ? W / 2 : urgent ? 120 : W, 132, 2);
    big.period = COUNT_STEP, big.countdown = true;
    if (urgent && !two) {
      big.x = 102;
      company[0] = of_hall(a.room).large;
      company[1] = of_hall(talks > 1 && talk[1].room != a.room ? talk[1].room : Room((int(a.room) + 2) % schedule::kRooms)).large;
    }
    const uint32_t later = again ? BIG_LATER : 0;
    if (two) send(big, 0, uint16_t('0' + a.minutes / 10), loud, later, 1);
    send(big, two ? 1 : 0, uint16_t('0' + a.minutes % 10), two && !urgent && talks > 1 ? full(1) : loud, later, 2);

    Row& word = set_row(2, flaps + 12, 188, 10, 4, 32, 52, 0);
    word.period = 70;
    write(word, 0, 10, a.minutes > 1 ? " MINUTES" : "  MINUTE", urgent ? loud : letters(0), urgent ? loud : uint8_t(Plain), 100);
    rows = 3;
  }

  void page(const Scene& s) {
    const Announced& a = talk[s.talk];
    const uint8_t loud = full(s.talk), quiet = letters(s.talk);
    const uint16_t period = a.urgent() ? 55 : 72;
    const char* name = schedule::room_name(a.room);
    char text[24];

    // The hall.
    Row& hall = set_row(0, flaps, 0, 10, 4, 32, 50, 2);
    hall.period = uint16_t(period + 10);
    for (int i = 0; i < 10; i++) {
      const bool in = i < int(strlen(name));
      place(hall, i, in ? capital(uint8_t(name[i])) : BLANK, in ? loud : uint8_t(Plain), 0);
    }
    citizen_enters(hall, a.room);

    // When.
    Row& info = set_row(1, flaps + 10, 52, 20, 2, 16, 26, 6);
    info.period = period;
    const uint8_t style = a.urgent() ? uint8_t(Urgent) : quiet;
    const schedule::HamburgTime at = schedule::hamburg_time(a.start);
    snprintf(text, sizeof text, "%02d:%02d", at.hour, at.minute);
    write(info, 0, 6, text, style, a.urgent() ? style : uint8_t(Plain), 80);
    place(info, 6, a.german ? FLAG_LEFT : BLANK, style, 80);
    place(info, 7, a.german ? FLAG_RIGHT : BLANK, style, 80);
    place(info, 8, BLANK, style, 80);
    place(info, 9, a.urgent() ? LAMP : BLANK, style, 80);
    place(info, 10, BLANK, style, 80);
    snprintf(text, sizeof text, "IN %d MIN", a.minutes);
    write(info, 11, 20, text, style, a.urgent() ? style : uint8_t(Plain), 80, true);

    // What: the lines of this page, and the speakers below the last ones.
    const Grid& g = grid(a.zoom);
    const int first = s.page * a.page_lines, lines = std::min<int>(a.page_lines, a.lines - first);
    const bool last = s.page + 1 == a.pages;
    const int most_free = g.rows - lines, free = !*a.speakers || !last ? 0 : std::min(most_free, a.zoom == 2 ? 2 : 1);
    int r = 2;
    for (int k = 0; k < g.rows - free; k++, r++) {
      Row& line = set_row(r, flaps + 30 + k * g.columns, TITLE_Y + k * g.h, g.columns, g.zoom, g.w, g.h, 0);
      line.period = period;
      const Line* l = k < lines ? &a.line[first + k] : nullptr;
      const bool more = !last && k == lines - 1 && l && !l->tail && l->count < g.columns;
      snprintf(text, sizeof text, "%d/%d", s.page + 1, a.pages);
      const bool number = a.pages > 1 && k == g.rows - 1 && !l;
      for (int i = 0; i < g.columns; i++) {
        uint16_t code = BLANK;
        if (l && i < l->count) code = a.code[l->from + i];
        else if (l && i == l->count && (l->tail || more)) code = l->tail ? l->tail : ELLIPSIS;
        else if (number && i >= g.columns - 3) code = uint8_t(text[i - g.columns + 3]);
        place(line, i, code, number ? quiet : uint8_t(Plain), uint32_t(140 + k * (a.urgent() ? 40 : 60)));
      }
    }
    if (free) {
      wide(r++, H - free * g.h, free * g.h, a.speakers, false, quiet, 560);
    }
    rows = r;
    for (; r < MOST_ROWS; r++) row[r].on = false;
  }

  // One wide flap with a text, at the end of the flaps.
  void wide(int i, int y, int h, const char* text, bool large, uint8_t style, uint32_t delay) {
    uint8_t* to = bits + y * (W / 8);
    print_text(to, h, text, large);
    Row& r = row[i];
    r = {};
    r.flaps = &flaps[FLAPS - 1 - i], r.y = int16_t(y), r.w = W, r.h = int16_t(h), r.count = 1, r.zoom = 1, r.period = 260, r.bits = to;
    r.on = true;
    r.flaps[0] = {BLANK, BLANK, style, style, 0, 255, true, true, 0};
    send(r, 0, HYPHEN, style, delay, 1);
  }

  void summary() {
    const int h = H / talks;
    for (int i = 0; i < talks; i++) {
      const Announced& a = talk[i];
      Row& head = set_row(i * 2, flaps + i * 20, i * h, 20, 2, 16, 26, 0);
      head.period = a.urgent() ? 55 : 72;
      const char* name = schedule::room_name(a.room);
      const int n = int(strlen(name));
      for (int k = 0; k < 11; k++) place(head, k, k < n ? capital(uint8_t(name[k])) : BLANK, k < n ? full(i) : letters(i), uint32_t(i) * 120);
      wide(i * 2 + 1, i * h + 26, h - 27, a.title, true, Plain, 420 + uint32_t(i) * 160);
      row[i * 2 + 1].below = 1;
    }
    rows = talks * 2;
    citizen = nullptr;
    turned = t, turns = 0;
    summary_times(uint32_t(120));
  }
  // The time and the minutes by turns.
  void summary_times(uint32_t delay) {
    for (int i = 0; i < talks; i++) {
      const Announced& a = talk[i];
      const schedule::HamburgTime at = schedule::hamburg_time(a.start);
      char text[24];
      if (turns & 1) snprintf(text, sizeof text, "IN %d MIN", a.minutes);
      else snprintf(text, sizeof text, "%02d:%02d", at.hour, at.minute);
      const uint8_t style = a.urgent() ? uint8_t(Yellow) : letters(i);
      write(row[i * 2], 11, 20, text, style, letters(i), delay + uint32_t(i) * 60, true);
      if (a.german && !(turns & 1)) {
        place(row[i * 2], 12, FLAG_LEFT, letters(i), delay);
        place(row[i * 2], 13, FLAG_RIGHT, letters(i), delay);
      }
    }
  }

  // ---- A model citizen for each hall whose name leaves room, on the last two flaps beside it

  struct Model {
    const Citizen *small, *large;
  };
  static Model of_hall(Room room) {
    switch (room) {
      case Room::Access: return {&ADAM_48, &ADAM_96};
      case Room::Fork: return {&MONA_48, &MONA_96};
      case Room::Inspect: return {&BARBARA_48, &BARBARA_96};
      case Room::Modify: return {&BIP_48, &BIP_96};
      case Room::Distribute: break;
    }
    return {nullptr, &LUCKY_CAT_96};  // its name leaves no room
  }
  void citizen_enters(Row& hall, Room room) {
    const Citizen* c = of_hall(room).small;
    if (citizen == c) return;
    if (citizen)
      for (int i = 8; i < 10; i++) {  // the flaps turn it away
        hall.flaps[i].bare = true;
        if (hall.flaps[i].still) send(hall, i, BLANK, Plain, 0, 2);
      }
    citizen = c, look = -1;
    citizen_from = t + 1100;
  }
  void paint_citizen(Canvas& canvas, uint8_t c) {
    if (!citizen || t < citizen_from) return;
    const uint32_t age = t - citizen_from;
    const int lid = age < 160 ? 100 - int(age * 100 / 160) : age % 3100 > 2960 ? 100 : 0;
    const int turn = int(age / 700) % 4, look_x = turn == 1 ? -90 : turn == 3 ? 40 : -60, look_y = turn == 2 ? -20 : 80;
    const int as = turn * 101 + lid;
    if (as == look) return;
    look = as;
    canvas.row(row[0].y + row[0].h + row[0].below - 1);
    uint8_t body[16];
    for (int i = 0; i < 16; i++) body[i] = uint8_t(i);
    body[color::Green] = c, body[CLEAR] = SKIP;
    draw(canvas, *citizen, 288 - citizen->body.w / 2, 1, look_x, look_y, lid, body);
  }

  // ---- Every frame

  // Two citizens beside the minutes of the urgent ones, in the colors of the halls.
  // In the second round their flaps fall first, with that of the minutes, and then they open their eyes.
  void paint_company(Canvas& canvas) {
    const uint32_t age = t - begun, cycle = age % 2600;
    if (again && age < BIG_LATER) return;
    const uint32_t fallen = again ? (age - BIG_LATER) * 256 / COUNT_STEP : 256;
    const bool falling = fallen < 256, waking = again && !falling && age < BIG_LATER + COUNT_STEP + 160;
    const int lid = waking || cycle > 2460 ? 100 : 0, turn = age < 900 ? 0 : cycle / 650 == 1 ? 1 : cycle / 650 == 2 ? 2 : 0;
    const int as = falling ? 1000 + int(fallen / 16) : turn * 101 + lid;
    if (as == look) return;
    look = as;
    const Row& big = row[1];
    const int h = big.h - big.gap, w = big.x - big.gap;
    const int lower = !falling ? h - h / 2 : fallen < 128 ? 0 : (h - h / 2) * int(fallen - 128) >> 7;
    canvas.row(big.y + big.h + big.below - 1);
    uint8_t body[16];
    for (int i = 0; i < 16; i++) body[i] = uint8_t(i);
    body[CLEAR] = SKIP;
    for (int i = 0; i < 2; i++) {
      const int x = i ? W - w : 0;
      body[color::Green] = hall_color(talk[i && talks > 1 ? 1 : 0].room);
      canvas.rect(x, big.y, w, h / 2, color_of(Plain, TOP));
      canvas.rect(x, big.y + h / 2, w, lower, color_of(Plain, BOTTOM));
      canvas.rect(x, big.y + h, w, big.gap + big.below, color::Dark);
      if (falling) continue;
      const Citizen& c = *company[i];
      // At the minutes, up at what it's about, and at whoever looks.
      const int look_x = turn == 2 ? 0 : i ? -80 : 80, look_y = turn == 1 ? -90 : turn == 2 ? 0 : 10;
      draw(canvas, c, x + (w - c.body.w) / 2, big.y + (h - c.body.h) / 2, look_x, look_y, lid, body);
    }
  }

  void paint_row(Canvas& canvas, Row& r) {
    bool asked = false;
    for (int i = 0; i < r.count; i++) {
      Flap& f = r.flaps[i];
      if (f.still || t < f.begin) continue;
      const uint32_t age = t - f.begin;
      int step = int(age / r.period), phase = int(age % r.period * 256 / r.period);
      if (step >= f.steps) step = f.steps - 1, phase = 256;
      const uint8_t as = uint8_t(step * 16 + phase / 17);
      if (as == f.painted) continue;
      if (!asked) canvas.row(r.y + r.h + r.below - 1), asked = true;
      const int x = r.x + i * r.w;
      if (f.painted == 255 && f.bare) {  // the gaps
        const int bottom = r.h - r.gap;
        canvas.rect(x, r.y + bottom, r.w, r.gap + r.below, color::Dark);
        canvas.rect(x + r.w - r.gap, r.y, r.gap, r.h, color::Dark);
        if (!i && r.x) canvas.rect(r.x - r.gap, r.y, r.gap, r.h + r.below, color::Dark);  // beside it is the company
        if (i == r.count - 1 && !r.x) {  // the rest of the last row of flaps goes on to the edge
          canvas.rect(x + r.w, r.y, W, r.h + r.below, color::Dark);
          canvas.rect(x + r.w, r.y, W, bottom / 2, r.zoom > 4 ? uint8_t(color::Dark) : color_of(Plain, TOP));
          canvas.rect(x + r.w, r.y + bottom / 2, W, bottom - bottom / 2, r.zoom > 4 ? uint8_t(color::Dark) : color_of(Plain, BOTTOM));
        }
      }
      f.painted = as;
      const auto side = [&](int k) {
        Side s{{}, f.to, f.to_style, false};
        if (k < 0) s.code = f.from, s.style = f.from_style;
        else if (k < f.steps - 1) s.code = r.countdown ? uint16_t('0' + (f.to - '0' + f.steps - 1 - k) % 10) : before_on_drum(f.to, f.steps - 1 - k), s.turning = !r.countdown;
        if (!r.bits) s.letter = letter(s.code);
        return s;
      };
      const Side to = side(step), from = side(step - 1);
      paint_flap(canvas, r, x, from, to, phase, f.bare && !step);
      if (phase == 256 && step == f.steps - 1) f.still = true, f.bare = false;
    }
  }

  void enter(int i) {
    now = i;
    const Scene& s = scene[i];
    if (s.kind != Kind::Page || (i && scene[i - 1].kind != Kind::Page))
      for (Row& r : row) r.on = false;
    switch (s.kind) {
      case Kind::Opening: return open();
      case Kind::Page: return page(s);
      case Kind::Summary: return summary();
    }
  }

  // All of it once more, with the minutes that are left by now.
  void repeat(uint32_t unix_s) {
    again = true, begun = round;
    for (int i = 0; i < talks && !by_hand; i++) {
      const uint32_t left = talk[i].start > unix_s ? (talk[i].start - unix_s + 59) / 60 : 1;
      talk[i].minutes = uint8_t(std::min<uint32_t>(talk[i].minutes, left));
    }
    enter(0);
  }

  void take_turns() {
    const Scene& s = scene[now];
    if (s.kind == Kind::Page && talk[s.talk].urgent()) {
      // The lamp: only its color changes.
      Flap& lamp = row[1].flaps[9];
      if (lamp.still && lamp.to == LAMP) {
        const uint8_t style = ((t - begun) / BLINK) & 1 ? uint8_t(Urgent) : uint8_t(Yellow);
        if (lamp.to_style != style) lamp.from_style = lamp.to_style = style, lamp.from = LAMP, lamp.steps = 1, lamp.still = false, lamp.painted = 254, lamp.begin = t - row[1].period;
      }
    }
    if (s.kind == Kind::Summary && t - turned >= TURN) turned = t, turns++, summary_times(0);
  }
};

static_assert(sizeof(AlertBoard) <= ARENA_BYTES, "the board must fit the arena");

// ---------------------------------------------------------------------------------- When it's due

bool TalkAlert::done(uint32_t start, int stage) const {
  for (const uint32_t d : done_)
    if (d == start * 2 + uint32_t(stage)) return true;
  return false;
}

void TalkAlert::forget_after(uint32_t now) {
  for (uint32_t& d : done_)
    if (d / 2 > now + MINUTES[d % 2] * 60) d = 0;
}

Interruption::Due TalkAlert::look(uint32_t now) const {
  const Schedule& s = talks_schedule();
  Due due = Due::No;
  for (int r = 0; r < schedule::kRooms; r++) {
    for (int i = 0; i < s.count(Room(r)); i++) {
      const uint32_t start = s.talk(Room(r), i).start;
      for (int stage = 0; stage < STAGES; stage++) {
        const uint32_t at = start - MINUTES[stage] * 60;
        if (at > now + SOON_S || now >= at + LATE_S || done(start, stage)) continue;
        if (now >= at) return Due::Now;
        due = Due::Soon;
      }
    }
  }
  return due;
}

Interruption::Due TalkAlert::due(const WallTime& wall) {
  now_ = wall.trust == TimeTrust::None || wall.unix_s < 0 ? 0 : uint32_t(std::min<int64_t>(wall.unix_s, UINT32_MAX - 86400));
  if (wall.trust == TimeTrust::Certain) {
    // The time was wrong: what it brought too early is still to come. After small corrections it isn't.
    if (now_ + FORGET_S < latest_) forget_after(now_), latest_ = now_;
    latest_ = std::max(latest_, now_);
  }
  if (asked_) return Due::Now;
  if (wall.trust != TimeTrust::Certain) return last_ = Due::No, checked_ = 0, Due::No;
  if (now_ != checked_) checked_ = now_, last_ = look(now_);
  return last_;
}

void TalkAlert::ask(int minutes) { asked_ = uint8_t(minutes < 1 ? 1 : minutes > 99 ? 99 : minutes); }

void TalkAlert::add(const Talk& talk, uint32_t minutes) {
  // The sooner first, and then in the order of the halls.
  int at = count_;
  while (at && board_->talk[at - 1].start > talk.start) at--;
  if (at == MOST_TALKS) return;
  if (count_ == MOST_TALKS) count_--;
  memmove(&board_->talk[at + 1], &board_->talk[at], size_t(count_ - at) * sizeof(Announced));
  count_++;
  Announced& a = board_->talk[at];
  copy(a.title, talk.title);
  copy(a.speakers, talk.speakers);
  a.start = talk.start, a.room = talk.room, a.minutes = uint8_t(minutes), a.german = talk.language == "de";
}

void TalkAlert::collect(const Schedule& s) {
  const auto each = [&](auto what) {
    for (int r = 0; r < schedule::kRooms; r++)
      for (int i = 0; i < s.count(Room(r)); i++) what(s.talk(Room(r), i));
  };
  count_ = 0;
  if (asked_) {
    // The next ones, or the first ones when there are none.
    uint32_t next = 0, first = 0;
    each([&](const Talk& t) {
      if (t.start > now_ && (!next || t.start < next)) next = t.start;
      if (!first || t.start < first) first = t.start;
    });
    if (!next) next = first;
    each([&](const Talk& t) {
      if (t.start == next) add(t, asked_);
      if (asked_ == MINUTES[1] && t.start == next + (MINUTES[0] - MINUTES[1]) * 60) add(t, MINUTES[0]);
    });
    asked_ = 0;
    return;
  }
  uint32_t starts[MOST_TALKS * 4];
  int n = 0;
  each([&](const Talk& t) {
    for (int stage = 0; stage < STAGES; stage++) {
      const uint32_t at = t.start - MINUTES[stage] * 60;
      if (now_ < at || now_ >= at + LATE_S || done(t.start, stage)) continue;
      add(t, (t.start - now_ + 59) / 60);
      if (n < int(sizeof starts / sizeof starts[0])) starts[n++] = t.start * 2 + uint32_t(stage);
    }
  });
  for (int i = 0; i < n; i++) {
    if (i && std::find(starts, starts + i, starts[i]) != starts + i) continue;
    done_[next_done_] = starts[i], next_done_ = uint8_t((next_done_ + 1) % REMEMBERED);
  }
}

// ----------------------------------------------------------------------------------- How it looks

void TalkAlert::start(FrameCtx& ctx, Canvas& canvas, Palette& pal) {
  board_ = ctx.arena.make<AlertBoard>();
  AlertBoard& b = *board_;
  b.by_hand = asked_;
  collect(talks_schedule());
  checked_ = 0, cramped_ = false;
  b.talks = count_;
  canvas.fill(color::Dark);
  length_ = 0;
  if (!count_) return;  // the schedule has just changed

  const uint32_t dark = FIXED_RGB[color::Dark], light = FIXED_RGB[color::Light];
  const auto style = [&](int s, uint32_t top, uint32_t bottom, uint32_t ink, int turning) {
    pal.set(color_of(s, TOP), top), pal.set(color_of(s, BOTTOM), bottom), pal.set(color_of(s, INK), ink);
    pal.set(color_of(s, TURNING), mix_rgb(bottom, ink, turning));
  };
  style(Plain, FACE_TOP, FACE_BOTTOM, light, 70);
  style(Urgent, CYBER_YELLOW, mix_rgb(CYBER_YELLOW, dark, 36), dark, 90);
  style(Yellow, FACE_TOP, FACE_BOTTOM, CYBER_YELLOW, 70);
  pal.set(RED, 0xDD0000), pal.set(GOLD, 0xFFCC00);

  uint32_t want[MOST_TALKS], all = 0;
  for (int i = 0; i < count_; i++) {
    Announced& a = b.talk[i];
    lay_out(a);
    cramped_ |= a.cut;
    shown_[i] = {a.start, a.room, a.minutes};
    const uint32_t c = FIXED_RGB[hall_color(a.room)];
    style(full(i), c, mix_rgb(c, dark, 44), dark, 90);
    style(letters(i), FACE_TOP, FACE_BOTTOM, c, 90);
    all += want[i] = 1800 + 60u * a.codes;
  }
  // As long as it takes to read them, within what there is.
  const uint32_t most = count_ == 1 ? 0 : MOST - OPENING - SUMMARY, room = std::min(most, uint32_t(count_) * 5500);
  b.scenes = 0;
  b.scene[b.scenes++] = {0, AlertBoard::Kind::Opening, 0, 0};
  uint32_t at = OPENING;
  for (int i = 0; i < count_; i++) {
    const Announced& a = b.talk[i];
    uint32_t ms = count_ == 1 ? std::max(ONE_TALK - OPENING, want[i])
                  : all > most  ? want[i] * most / all
                  : all < room  ? want[i] + (room - all) / uint32_t(count_)
                                : want[i];
    ms = std::max(ms, LEAST_PAGE * a.pages);
    for (int p = 0; p < a.pages; p++, at += ms / a.pages) b.scene[b.scenes++] = {at, AlertBoard::Kind::Page, uint8_t(i), uint8_t(p)};
  }
  if (count_ > 1) b.scene[b.scenes++] = {at, AlertBoard::Kind::Summary, 0, 0}, at += SUMMARY;
  b.round = at, b.begun = 0, b.again = false;
  length_ = 2 * at;
  b.enter(0);
}

void TalkAlert::frame(FrameCtx& ctx, Canvas& canvas, Palette&) {
  AlertBoard& b = *board_;
  if (!count_) return;
  b.t = ctx.t_ms;
  if (!b.again && b.t >= b.round) {
    b.repeat(now_);
    for (int i = 0; i < count_; i++) shown_[i].minutes = b.talk[i].minutes;
  }
  while (b.now + 1 < b.scenes && b.t - b.begun >= b.scene[b.now + 1].at) b.enter(b.now + 1);
  b.take_turns();
  for (int i = 0; i < b.rows; i++) {
    b.paint_row(canvas, b.row[i]);
    const AlertBoard::Kind kind = b.scene[b.now].kind;
    if (i == 1 && kind == AlertBoard::Kind::Opening && b.company[0]) b.paint_company(canvas);
    if (!i && kind == AlertBoard::Kind::Page) b.paint_citizen(canvas, hall_color(b.talk[b.scene[b.now].talk].room));
  }
}

void TalkAlert::tapped(int, int y) {
  if (!count_ || !board_) return;
  const AlertBoard::Scene& s = board_->scene[board_->now];
  int i = s.talk;
  if (s.kind == AlertBoard::Kind::Summary) i = std::clamp(y / (H / count_), 0, count_ - 1);
  else if (s.kind == AlertBoard::Kind::Opening && count_ > 1) return;  // all halls
  talks_open_at(shown_[i].room, shown_[i].start);
}
