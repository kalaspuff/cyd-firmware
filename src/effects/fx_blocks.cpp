// Falling blocks that play by themselves, faster and faster, until they have built the logo.
// At the start, the picture is cut into pieces from the bottom up: each one lies flat on what is
// there already, so it can fall into place from above. A frame draws only the pieces that move.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "assets/fonts.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/ease.h"

namespace {

constexpr int COLUMNS = 23, ROWS = 30, BLOCK = 8, LEFT = W - COLUMNS * BLOCK - 2;

// T, L and R are the cube's faces: the eye, "40" and "C3". To change the picture, change this.
constexpr const char* PICTURE[ROWS] = {
    "...........T...........",
    "...........T...........",
    "...TT......T......TT...",
    "....TT....TTT....TT....",
    ".....T..TTTTTTT..T.....",
    ".....TTTTTTTTTTTTT.....",
    ".....TTTTT...TTTTT.....",
    "...TTTTTT.....TTTTTT...",
    ".TTTTTTT.......TTTTTTT.",
    "TTTTTTTT.......TTTTTTTT",
    "..TTTTTT.......TTTTTT..",
    "....TTTTT.....TTTTT....",
    "LL....TTTTT.TTTTT....RR",
    "LLL.....TTTTTTT.....RRR",
    "LL........TTT.....RRRRR",
    "LL....L.........RRRRRRR",
    "LL....LLL.....RRR.RR.RR",
    "LL....LLLL...RRRR....RR",
    "LL....LLLLL.RRRRR...RRR",
    "LL.LL.LL.LL.RRR....RRRR",
    "LLLLL.LL.LL.RR.....RR.R",
    "LLLLL.LL.LL.RR.......RR",
    "LLLLL.LL.LL.RR....R..RR",
    ".LLLL.LL.LL.RR....RRRRR",
    "...LL.LL.LL.RR..R.RRRR.",
    "...LL.LL.LL.RR.RR.RR...",
    "......LLLLL.RRRRR......",
    "......LLLLL.RRRRR......",
    "........LLL.RRR........",
    "..........L.R..........",
};

// The blocks' colors: for each face eight, along the diagonals, so that a shine can pass, and one
// for what is around the logo. Each has its middle and two edges.
constexpr int FACES = 3, STRIPES = 8, AROUND = FACES * STRIPES;
constexpr int BASE = color::FirstFree;  // then index * 3 + (0 middle, 1 bright edge, 2 dark edge)
constexpr int WELL = BASE + (AROUND + 1) * 3;

constexpr int MOST = 230;               // pieces
constexpr uint32_t BUILD_MS = 18000, CLEAR_AT = BUILD_MS + 500, CLEAR_MS = 900, LENGTH = 25500;

struct Piece {
  uint8_t x, y;        // of its top left in the picture
  uint8_t cells[4];    // x and y from there, 4 bits each
  uint8_t count;
};

struct State {
  Piece pieces[MOST];
  uint16_t lands[MOST];  // when, in milliseconds
  int count, first, last;  // from the first one that still falls, up to the last one on the screen
  uint8_t height[COLUMNS];
  struct Drawn {
    int8_t x, y, turns;
    bool on;
  } drawn[MOST];
  int score, next;
};
static_assert(sizeof(State) <= ARENA_BYTES, "the state must fit the arena");

// Every way that up to four blocks hang together, by the columns they have: where each column
// starts above the lowest block, and how many there are.
struct Form {
  uint8_t width;
  uint8_t from[4], count[4];
};
constexpr Form FORMS[] = {
    {4, {0, 0, 0, 0}, {1, 1, 1, 1}}, {1, {0}, {4}},                                                               // I
    {2, {0, 0}, {2, 2}},                                                                                          // O
    {3, {0, 0, 0}, {1, 2, 1}}, {3, {1, 0, 1}, {1, 2, 1}}, {2, {0, 1}, {3, 1}}, {2, {1, 0}, {1, 3}},               // T
    {3, {0, 0, 1}, {1, 2, 1}}, {3, {1, 0, 0}, {1, 2, 1}}, {2, {1, 0}, {2, 2}}, {2, {0, 1}, {2, 2}},               // S, Z
    {3, {0, 0, 0}, {2, 1, 1}}, {3, {0, 0, 0}, {1, 1, 2}}, {3, {1, 1, 0}, {1, 1, 2}}, {3, {0, 1, 1}, {2, 1, 1}},   // L, J
    {2, {0, 0}, {3, 1}}, {2, {0, 0}, {1, 3}}, {2, {0, 2}, {3, 1}}, {2, {2, 0}, {1, 3}},
    {3, {0, 0, 0}, {1, 1, 1}}, {1, {0}, {3}}, {2, {0, 0}, {2, 1}}, {2, {0, 0}, {1, 2}}, {2, {0, 1}, {2, 1}}, {2, {1, 0}, {1, 2}},
    {2, {0, 0}, {1, 1}}, {1, {0}, {2}}, {1, {0}, {1}},
};

int face(int x, int y) {
  const char c = PICTURE[y][x];
  return c == 'T' ? 0 : c == 'L' ? 1 : c == 'R' ? 2 : 3;
}
int ink(int x, int y) {
  const int f = face(x, y);
  return BASE + 3 * (f == 3 ? AROUND : f * STRIPES + (x + y) % STRIPES);
}

struct Blocks final : Effect {
  State* s = nullptr;

  const char* name() const override { return "blocks"; }
  uint32_t duration_ms() const override { return LENGTH; }

  // Whether a form fits with its left at x and its lowest block `up` rows above the ground.
  bool fits(const Form& f, int x, int up, int of) const {
    if (x + f.width > COLUMNS) return false;
    for (int i = 0; i < f.width; i++) {
      if (s->height[x + i] != up + f.from[i]) return false;
      for (int k = 0; k < f.count[i]; k++) {
        const int y = ROWS - 1 - up - f.from[i] - k;
        if (y < 0 || face(x + i, y) != of) return false;
      }
    }
    return true;
  }

  void cut() {
    Rng rng(5);
    for (s->count = 0; s->count < MOST; s->count++) {
      // The lowest place that a piece fits, and there the largest piece.
      int best = -1, best_x = 0, best_up = 0;
      const Form* form = nullptr;
      for (const Form& f : FORMS) {
        int size = 0;
        for (int i = 0; i < f.width; i++) size += f.count[i];
        for (int x = 0; x + f.width <= COLUMNS; x++) {
          const int up = s->height[x] - f.from[0];
          if (up < 0 || up >= ROWS) continue;
          const int y = ROWS - 1 - s->height[x];
          if (y < 0 || !fits(f, x, up, face(x, y))) continue;
          const int rank = (ROWS - up) * 14 + size * 40 + int(rng.below(24));
          if (rank > best) best = rank, form = &f, best_x = x, best_up = up;
        }
      }
      if (!form) break;
      Piece& p = s->pieces[s->count];
      int high = 0;
      for (int i = 0; i < form->width; i++) high = form->from[i] + form->count[i] > high ? form->from[i] + form->count[i] : high;
      p.x = uint8_t(best_x), p.y = uint8_t(ROWS - best_up - high), p.count = 0;
      for (int i = 0; i < form->width; i++) {
        for (int k = 0; k < form->count[i]; k++) p.cells[p.count++] = uint8_t(i << 4 | (high - 1 - form->from[i] - k));
        s->height[best_x + i] = uint8_t(s->height[best_x + i] + form->count[i]);
      }
    }
  }

  void start(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    s = ctx.arena.make<State>();
    cut();
    for (int i = 0; i < s->count; i++) s->lands[i] = uint16_t(1200 + float(BUILD_MS - 1200) * powf(float(i) / float(s->count - 1), 0.53f));
    colors(0, pal);
    canvas.fill(color::Dark);
    canvas.rect(LEFT, 0, COLUMNS * BLOCK, H, WELL);
    for (int y = 0; y < H; y += 4) canvas.rect(LEFT - 3, y, 2, 2, color::Sage);
    canvas.text(12, 6, assets::JERSEY_20, "SCORE", color::Sage);
    canvas.text(12, 118, assets::JERSEY_20, "NEXT", color::Sage);
    s->score = s->next = -1;
  }

  void colors(uint32_t t, Palette& pal) const {
    static constexpr uint8_t OF[FACES] = {color::Pink, color::Green, color::Teal};
    const uint32_t dark = FIXED_RGB[color::Dark], light = FIXED_RGB[color::Light];
    for (int i = 0; i < AROUND; i++) {
      // In the end, a shine passes over the logo again and again.
      int shine = 0;
      if (t > CLEAR_AT) {
        const int at = int((t - CLEAR_AT) / 70 % 24) - i % STRIPES;
        shine = at == 0 ? 190 : at == 1 || at == -1 ? 90 : 0;
      }
      const uint32_t c = mix_rgb(FIXED_RGB[OF[i / STRIPES]], light, shine);
      pal.set(BASE + i * 3, c), pal.set(BASE + i * 3 + 1, mix_rgb(c, light, 130)), pal.set(BASE + i * 3 + 2, mix_rgb(dark, c, 130));
    }
    const uint32_t forest = FIXED_RGB[color::Forest], c = mix_rgb(forest, FIXED_RGB[color::Sage], 50);
    const int gone = int(256 * progress(t, CLEAR_AT, CLEAR_MS));
    pal.set(WELL, mix_rgb(0x0B140A, dark, gone));
    pal.set(BASE + AROUND * 3, mix_rgb(c, dark, gone));
    pal.set(BASE + AROUND * 3 + 1, mix_rgb(mix_rgb(forest, FIXED_RGB[color::Sage], 190), dark, gone));
    pal.set(BASE + AROUND * 3 + 2, mix_rgb(mix_rgb(dark, c, 140), dark, gone));
  }

  static void block(Canvas& canvas, int px, int py, int c) {
    if (py <= -BLOCK) return;
    canvas.rect(px, py, BLOCK, BLOCK, uint8_t(c + 2));
    canvas.rect(px, py, BLOCK - 1, BLOCK - 1, uint8_t(c + 1));
    canvas.rect(px + 1, py + 1, BLOCK - 2, BLOCK - 2, uint8_t(c));
  }

  // A cell of a piece that is turned a few quarters to the right.
  static void turned(const Piece& p, int turns, int cell, int& x, int& y) {
    x = p.cells[cell] >> 4, y = p.cells[cell] & 15;
    int wide = 0, high = 0;
    for (int i = 0; i < p.count; i++) {
      wide = (p.cells[i] >> 4) > wide ? p.cells[i] >> 4 : wide;
      high = (p.cells[i] & 15) > high ? p.cells[i] & 15 : high;
    }
    for (; turns > 0; turns--) {
      const int before = x;
      x = high - y, y = before;
      const int swap = wide;
      wide = high, high = swap;
    }
  }

  void draw(Canvas& canvas, int i, const State::Drawn& at, bool erase) const {
    const Piece& p = s->pieces[i];
    for (int k = 0; k < p.count; k++) {
      int x, y;
      turned(p, at.turns, k, x, y);
      x += at.x, y += at.y;
      if (y < 0 || x < 0 || x >= COLUMNS) continue;
      const int px = LEFT + x * BLOCK, py = y * BLOCK;
      if (erase) canvas.rect(px, py, BLOCK, BLOCK, WELL);
      else block(canvas, px, py, ink(p.x + (p.cells[k] >> 4), p.y + (p.cells[k] & 15)));
    }
  }

  // Where a piece is now. The first ones take their time, and turn and move over as they fall.
  State::Drawn where(int i, uint32_t t) const {
    const Piece& p = s->pieces[i];
    const int left = int(s->lands[i]) - int(t);
    if (left <= 0) return {int8_t(p.x), int8_t(p.y), 0, true};
    const int row_ms = i < 22 ? 58 - i * 2 : 14;
    const int up = (left + row_ms - 1) / row_ms;
    const int y = p.y - up;
    int x = p.x, turns = 0;
    if (i < 14) {
      const int still = up - 7;  // the last rows it falls straight
      if (still > 0) {
        const int away = COLUMNS / 2 - 1 - p.x, most = still / 2;
        x += away > most ? most : away < -most ? -most : away;
        turns = (still + 3) / 5 % 4;
        if (turns && x > COLUMNS - 4) x = COLUMNS - 4;
      }
    }
    return {int8_t(x), int8_t(y), int8_t(turns), y > -4};
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    const uint32_t t = ctx.t_ms;
    if (t > CLEAR_AT) colors(t, pal);
    const int first = s->first;
    int last = first;
    while (last < s->count && int(s->lands[last]) - int(t) < 2000) last++;
    // All of them leave their old places before any takes a new one.
    for (int i = first; i < last; i++) {
      const State::Drawn to = where(i, t);
      State::Drawn& at = s->drawn[i];
      if (at.on && (at.x != to.x || at.y != to.y || at.turns != to.turns)) draw(canvas, i, at, true), at.on = false;
    }
    for (int i = first; i < last; i++) {
      const State::Drawn to = where(i, t);
      if (to.on && !s->drawn[i].on) draw(canvas, i, to, false), s->drawn[i] = to;
      if (i == s->first && t >= s->lands[i]) s->first++;
    }

    // The score is in hex, as it ends at 40C3.
    const int score = int(int64_t(0x40C3) * s->first / s->count);
    if (score != s->score) {
      s->score = score;
      char text[8];
      snprintf(text, sizeof text, "%04X", unsigned(score));
      canvas.rect(0, 40, LEFT - 4, 52, color::Dark);
      int x = 10;
      for (const char* c = text; *c; c++, x += 28) {
        const char one[2] = {*c, 0};
        canvas.text(x + (28 - text_width(assets::JERSEY_40, one)) / 2, 34, assets::JERSEY_40, one, s->first == s->count ? color::Yellow : color::Light);
      }
    }
    int next = s->first;
    while (next < s->count && where(next, t).on) next++;
    if (next != s->next) {
      s->next = next;
      canvas.rect(0, 156, LEFT - 4, 80, color::Dark);
      if (next < s->count) {
        const Piece& p = s->pieces[next];
        for (int k = 0; k < p.count; k++) {
          const int c = ink(p.x + (p.cells[k] >> 4), p.y + (p.cells[k] & 15)), x = 14 + (p.cells[k] >> 4) * 2 * BLOCK, y = 162 + (p.cells[k] & 15) * 2 * BLOCK;
          canvas.rect(x, y, 2 * BLOCK, 2 * BLOCK, uint8_t(c + 2));
          canvas.rect(x, y, 2 * BLOCK - 2, 2 * BLOCK - 2, uint8_t(c + 1));
          canvas.rect(x + 2, y + 2, 2 * BLOCK - 4, 2 * BLOCK - 4, uint8_t(c));
        }
      } else {
        canvas.rect(0, 118, LEFT - 4, 122, color::Dark);
      }
    }
  }
} blocks;

}  // namespace

Effect& fx_blocks = blocks;
