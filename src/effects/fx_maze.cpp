// A maze carves itself. Then a citizen looks for the way out, while a camera with a cone of light looks
// for the citizen, who stands still with closed eyes until the light has passed. In the end the camera
// does notice, too late: 404, citizen not found.
// The canvas keeps the maze, and only what changes is painted. Every color has a lit one, 64 indices
// further on, so the cone is made by setting that bit in four pixels at once.
#include <cmath>
#include <initializer_list>

#include "assets/assets.h"
#include "assets/fonts.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/ease.h"

namespace {

constexpr int CELL = 32, COLUMNS = W / CELL, ROWS = 7, CELLS = COLUMNS * ROWS;
constexpr int TOP = (H - ROWS * CELL) / 2, WALL = 4;  // the half of a wall that is in each cell
constexpr int LIT = 64;
enum Paint : uint8_t {
  Hedge = color::FirstFree, Edge, Face, Floor, Trail, Back, Head,  // the maze: walls from above and from the front, and paths
  Skin, Rim, Eye, Pupil,                                           // the citizen
  Case, Shade, Lens,                                               // the camera
  PAINTS
};

constexpr uint32_t CARVE_MS = 3000, WALK_MS = 3500, OUT_MS = 16200, TEXT_MS = 17400, END_MS = 21500;
constexpr int EYE_X = 296, EYE_Y = 16;  // where the camera hangs
constexpr float HALF = 0.2f;            // of the cone, as an angle

enum Way : uint8_t { Right = 1, Down = 2, Left = 4, Up = 8 };
constexpr int8_t STEP_X[4] = {1, 0, -1, 0}, STEP_Y[4] = {0, 1, 0, -1};

struct State {
  uint8_t open[CELLS];                // the ways that lead out of each cell
  uint8_t look[CELLS];                // the color of its floor
  uint8_t carve[CELLS * 2], carve_from[CELLS * 2];  // the cells in the order they were dug, and where from
  uint8_t walk[CELLS * 2];
  int16_t from[H], to[H];             // the cone's rows
  int carves, carved, steps, walked;  // walked: the cells that are behind the citizen
  float way;                          // how far the citizen is, in cells
  uint32_t still_ms;                  // for how long the citizen has stood still
  float angle;                        // of the camera
};

typedef uint32_t __attribute__((may_alias)) Four;  // pixels at once

struct Maze final : Effect {
  State* s = nullptr;

  const char* name() const override { return "maze"; }
  Group group() const override { return Group::Citizens; }
  uint32_t duration_ms() const override { return END_MS; }

  void start(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    s = ctx.arena.make<State>();
    // Not too short a search, and not too long.
    for (int i = 0; i < 40; i++) {
      dig(ctx.rng);
      search(ctx.rng);
      if (s->steps >= 38 && s->steps <= 56) break;
    }
    for (int i = 0; i < CELLS; i++) s->open[i] = s->look[i] = 0;
    colors(pal, 0);
    canvas.fill(Hedge);
    s->angle = 2.2f;
  }

  // `alarm` is 0 to 256.
  static void colors(Palette& pal, int alarm) {
    const uint32_t dark = FIXED_RGB[color::Dark], light = FIXED_RGB[color::Light], green = FIXED_RGB[color::Green];
    const uint32_t beam = mix_rgb(FIXED_RGB[color::Yellow], FIXED_RGB[color::Pink], alarm);
    auto set = [&](int i, uint32_t off, uint32_t on) { pal.set(i, off), pal.set(i + LIT, on); };
    set(Hedge, mix_rgb(dark, green, 120), mix_rgb(green, beam, 90));
    set(Edge, mix_rgb(dark, green, 190), mix_rgb(light, beam, 60));
    set(Face, mix_rgb(dark, green, 62), mix_rgb(dark, mix_rgb(green, beam, 90), 150));
    set(Floor, mix_rgb(dark, green, 14), mix_rgb(beam, light, 90));
    set(Trail, mix_rgb(dark, FIXED_RGB[color::Teal], 110), mix_rgb(beam, light, 30));
    set(Back, mix_rgb(dark, FIXED_RGB[color::Purple], 100), mix_rgb(beam, light, 60));
    set(Head, light, light);
    set(Skin, FIXED_RGB[color::Pink], mix_rgb(FIXED_RGB[color::Pink], light, alarm));
    set(Rim, dark, dark), set(Eye, FIXED_RGB[color::White], FIXED_RGB[color::White]), set(Pupil, dark, dark);
    set(Case, light, light), set(Shade, mix_rgb(dark, light, 130), mix_rgb(dark, light, 130));
    set(Lens, beam, beam);
  }

  // Goes in a random direction until it's stuck, then back to where there is another one.
  void dig(Rng& rng) {
    uint8_t stack[CELLS];
    int depth = 1;
    for (int i = 0; i < CELLS; i++) s->open[i] = 0, s->look[i] = 0;
    stack[0] = uint8_t((ROWS - 1) * COLUMNS);
    s->look[stack[0]] = 1;
    s->carves = 0;
    s->carve[s->carves] = s->carve_from[s->carves] = stack[0], s->carves++;
    while (depth) {
      const int here = stack[depth - 1], x = here % COLUMNS, y = here / COLUMNS;
      int ways[4], count = 0;
      for (int d = 0; d < 4; d++) {
        const int nx = x + STEP_X[d], ny = y + STEP_Y[d];
        if (nx >= 0 && nx < COLUMNS && ny >= 0 && ny < ROWS && !s->look[ny * COLUMNS + nx]) ways[count++] = d;
      }
      if (!count) {
        depth--;
        continue;
      }
      const int d = ways[rng.below(uint32_t(count))], next = here + STEP_Y[d] * COLUMNS + STEP_X[d];
      s->open[here] = uint8_t(s->open[here] | 1 << d), s->open[next] = uint8_t(s->open[next] | 1 << (d ^ 2));
      s->look[next] = 1;
      s->carve[s->carves] = uint8_t(next), s->carve_from[s->carves++] = uint8_t(here);
      stack[depth++] = uint8_t(next);
    }
  }

  // The citizen's way from the lower left to the exit at the lower right, dead ends and all.
  void search(Rng& rng) {
    uint8_t stack[CELLS];
    int depth = 1;
    for (uint8_t& l : s->look) l = 0;
    stack[0] = uint8_t((ROWS - 1) * COLUMNS);
    s->look[stack[0]] = 1;
    s->steps = 0;
    s->walk[s->steps++] = stack[0];
    while (depth && stack[depth - 1] != CELLS - 1 && s->steps < CELLS * 2) {
      const int here = stack[depth - 1];
      int ways[4], count = 0;
      for (int d = 0; d < 4; d++)
        if (s->open[here] & 1 << d && !s->look[here + STEP_Y[d] * COLUMNS + STEP_X[d]]) ways[count++] = d;
      if (count) {
        const int d = ways[rng.below(uint32_t(count))], next = here + STEP_Y[d] * COLUMNS + STEP_X[d];
        s->look[next] = 1;
        stack[depth++] = uint8_t(next);
      } else {
        depth--;
      }
      s->walk[s->steps++] = stack[depth - 1];
    }
  }

  void paint(Canvas& canvas, int i) const {
    const int x = i % COLUMNS * CELL, y = TOP + i / COLUMNS * CELL, open = s->open[i], in = CELL - 2 * WALL;
    constexpr int DEEP = 6;  // how much of a wall's front shows
    canvas.rect(x, y, CELL, CELL, Hedge);
    if (!s->look[i]) return;
    const uint8_t c = s->look[i];
    canvas.rect(x + WALL, y + WALL, in, in, c);
    if (open & Up) canvas.rect(x + WALL, y, in, WALL, c);
    else canvas.rect(x + WALL, y + WALL, in, DEEP, Face), canvas.rect(x + WALL, y + WALL - 2, in, 2, Edge);
    if (open & Down) canvas.rect(x + WALL, y + CELL - WALL, in, WALL, c);
    for (int side = 0; side < 2; side++) {
      if (!(open & (side ? Left : Right))) continue;
      const int at = side ? x : x + CELL - WALL;
      canvas.rect(at, y + WALL, WALL, in, c), canvas.rect(at, y + WALL, WALL, DEEP, Face), canvas.rect(at, y + WALL - 2, WALL, 2, Edge);
    }
  }

  // Sets or clears the light in a part of a row.
  static void light(uint8_t* p, uint8_t* end, bool on) {
    constexpr uint32_t ALL = LIT * 0x01010101u;
    auto one = [on](uint8_t v) { return uint8_t(on ? v | LIT : v & ~LIT); };
    for (; p < end && uintptr_t(p) & 3; p++) *p = one(*p);
    if (on)
      for (; p + 4 <= end; p += 4) *reinterpret_cast<Four*>(p) |= ALL;
    else
      for (; p + 4 <= end; p += 4) *reinterpret_cast<Four*>(p) &= ~ALL;
    for (; p < end; p++) *p = one(*p);
  }

  void citizen(Canvas& canvas, int x, int y, int look_x, int look_y, bool hiding) const {
    canvas.disc(x, y, 12, Rim), canvas.disc(x, y, 11, Skin);
    for (int side = -1; side <= 1; side += 2) {
      const int ex = x + side * 5 + look_x, ey = y - 2 + look_y;
      if (hiding) {
        canvas.rect(ex - 4, ey, 8, 2, Pupil);
      } else {
        canvas.disc(ex, ey, 4, Eye), canvas.disc(ex + look_x, ey + look_y, 2, Pupil);
      }
    }
  }

  void camera(Canvas& canvas) const {
    const float cx = cosf(s->angle), cy = sinf(s->angle);
    auto line = [&](float a, float b, uint8_t c, int pen) {
      assets::draw_line(canvas, iround(EYE_X + cx * a), iround(EYE_Y + cy * a), iround(EYE_X + cx * b), iround(EYE_Y + cy * b), c, pen);
    };
    canvas.rect(EYE_X - 4, 0, 8, EYE_Y, Shade);
    line(-13, 15, Rim, 21), line(-12, 14, Case, 17), line(16, 20, Rim, 17), line(16, 19, Lens, 13);
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    const uint32_t t = ctx.t_ms;
    // The maze, cell by cell.
    if (s->carved < s->carves) {
      const int target = int(float(s->carves) * progress(t, 0, CARVE_MS) + 0.999f);
      while (s->carved < target) {
        const int i = s->carve[s->carved], from = s->carve_from[s->carved];
        for (int d = 0; d < 4; d++)
          if (from + STEP_Y[d] * COLUMNS + STEP_X[d] == i && i != from) s->open[from] = uint8_t(s->open[from] | 1 << d), s->open[i] = uint8_t(s->open[i] | 1 << (d ^ 2));
        s->look[from] = Floor, s->look[i] = Head;
        if (s->carved) {
          const int last = s->carve[s->carved - 1];
          if (last != i) s->look[last] = Floor;
          paint(canvas, last);
        }
        paint(canvas, from), paint(canvas, i);
        s->carved++;
      }
      if (s->carved == s->carves) {
        const int last = s->carve[s->carves - 1];
        s->look[last] = Floor;
        s->open[CELLS - 1] |= Right;  // the exit
        paint(canvas, last), paint(canvas, CELLS - 1);
      }
      return;
    }
    if (t < WALK_MS - 300) return;

    // What the last frame painted over goes away.
    const int here = s->walk[s->walked], next = s->walk[s->walked + 1 < s->steps ? s->walked + 1 : s->walked];
    for (int i : {int(s->walk[s->walked ? s->walked - 1 : 0]), here, next, COLUMNS - 1, COLUMNS - 2, 2 * COLUMNS - 1, 2 * COLUMNS - 2}) paint(canvas, i);
    canvas.rect(W - 2 * CELL, 0, 2 * CELL, TOP, Hedge);
    for (int y = 0; y < H; y++)
      if (s->to[y] > s->from[y]) light(canvas.px + y * W + s->from[y], canvas.px + y * W + s->to[y], false);

    // The citizen walks so that the exit is reached in time, but for the light.
    const float last = float(s->steps - 1) + 1.2f;  // out of the picture
    const int cell = int(s->way), after = cell + 1 < s->steps ? cell + 1 : s->steps - 1;
    const float k = s->way - float(cell);
    auto place = [&](int i, float& x, float& y) {
      x = float(s->walk[i < s->steps ? i : s->steps - 1] % COLUMNS * CELL + CELL / 2) + (i >= s->steps ? float((i - s->steps + 1) * CELL) : 0);
      y = float(TOP + s->walk[i < s->steps ? i : s->steps - 1] / COLUMNS * CELL + CELL / 2 + 2);
    };
    float ax, ay, bx, by;
    place(cell, ax, ay), place(cell + 1, bx, by);
    const float x = mix(ax, bx, k), y = mix(ay, by, k);

    const bool noticed = s->way > last * 0.86f;
    const float to_citizen = atan2f(y - EYE_Y, x - EYE_X);
    const bool out = s->way >= last;
    if (noticed && !out) {
      s->angle += (to_citizen - s->angle) * clamp01(float(ctx.dt_ms) * 0.012f);
    } else {
      const float swing = out ? 0.0032f : 0.00115f;
      const float aim = 2.3f + 0.72f * sinf(float(t - WALK_MS) * swing);
      s->angle += (aim - s->angle) * clamp01(float(ctx.dt_ms) * 0.006f);
    }
    s->angle = s->angle < 1.62f ? 1.62f : s->angle > 3.0f ? 3.0f : s->angle;
    const float off = to_citizen - s->angle;
    const bool seen = off < HALF + 0.1f && off > -HALF - 0.1f;
    const bool hiding = seen && !noticed && s->still_ms < 1100 && t > WALK_MS + 600;
    s->still_ms = hiding ? s->still_ms + ctx.dt_ms : seen ? s->still_ms : 0;
    if (t >= WALK_MS && !hiding && !out) {
      const float left = last - s->way, time = t + 400 < OUT_MS ? float(OUT_MS - t) : 400;
      s->way += left / time * float(ctx.dt_ms) * (noticed ? 1 : 1.12f);
      if (s->way > last) s->way = last;
      while (s->walked + 1 < s->steps && s->walked < int(s->way)) {
        // Where the citizen had to turn back, the floor says so.
        const int gone = s->walk[s->walked];
        bool again = false;
        for (int i = 0; i < s->walked; i++) again |= s->walk[i] == s->walk[s->walked + 1];
        s->look[gone] = again ? Back : Trail;
        paint(canvas, gone);
        s->walked++;
      }
    }

    if (!out && t >= WALK_MS - 300) {
      const int dx = s->walk[after] % COLUMNS - s->walk[cell < s->steps ? cell : s->steps - 1] % COLUMNS;
      const int dy = s->walk[after] / COLUMNS - s->walk[cell < s->steps ? cell : s->steps - 1] / COLUMNS;
      citizen(canvas, iround(x), iround(y), cell + 1 >= s->steps ? 1 : dx, dy, hiding);
    }
    colors(pal, int(256 * (out ? 1 - progress(t, OUT_MS + 200, 800) : clamp01((s->way / last - 0.86f) * 40))));

    // The cone.
    const bool on = t > WALK_MS + 300;
    const float a = s->angle - HALF, b = s->angle + HALF, right = cosf(a) / sinf(a > 0.05f ? a : 0.05f);
    const float sb = sinf(b), left = sb > 0.02f ? cosf(b) / sb : -50;
    for (int row = 0; row < H; row++) {
      const float down = float(row - EYE_Y) + 0.5f;
      int x0 = 0, x1 = 0;
      if (on && down > 0) x0 = iround(EYE_X + left * down), x1 = iround(EYE_X + right * down);
      x0 = x0 < 0 ? 0 : x0, x1 = x1 > W ? W : x1;
      s->from[row] = int16_t(x0), s->to[row] = int16_t(x1 > x0 ? x1 : x0);
      if (x1 > x0) light(canvas.px + row * W + x0, canvas.px + row * W + x1, true);
    }
    camera(canvas);

    if (t < TEXT_MS) return;
    canvas.rect(20, 78, W - 40, 128, color::Dark), canvas.frame(20, 78, W - 40, 128, color::Pink), canvas.frame(21, 79, W - 42, 126, color::Pink);
    auto say = [&](const Font& font, int size, const char* c, int top, uint8_t ink) {
      canvas.text((W - text_width(font, c)) / 2, top + size - font.ascent, font, c, ink);
    };
    say(assets::JERSEY_60, 60, "404", 88, color::Pink);
    say(assets::JERSEY_20, 20, "CITIZEN NOT FOUND", 170, color::Light);
  }
} maze;

}  // namespace

Effect& fx_maze = maze;
