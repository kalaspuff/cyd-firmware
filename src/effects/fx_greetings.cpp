// Greetings, the part that every demo has. A swarm of chunky pixels flies in and forms the names in
// GREETED one after another, and then all of them together. To greet someone else, add a line there.
//
// Where a pixel of the swarm is follows from the time alone. Per frame, all of them go into a list
// for each band of 16 rows, so that a band is drawn in one go behind the beam. Per pixel: what was
// there before fades one step towards the dark, four pixels at a time, which leaves the trails.
#include <cstring>

#include "assets/fonts.h"
#include "core/effect.h"
#include "core/sine.h"

namespace {

enum Arrive : uint8_t { Spiral, Rain, Implode, Wave, Scramble };
enum Leave : uint8_t { Explode, Melt, Vortex, Wind, Glitch };

struct Greeting {
  const char* text;  // breaks into two lines at a space, where that makes it larger
  uint8_t color;     // Green to Sage
  Arrive arrive;
  Leave leave;
};

// ---- Who is greeted. The effect gets longer with each name, up to MAX_MS: beyond that it shows some
// of them, and goes on with the others the next time.
constexpr Greeting GREETED[] = {
    {"maskerad", color::Pink, Spiral, Explode},
    {"kiwi", color::Green, Implode, Glitch},
    {"xixa", color::Teal, Scramble, Vortex},
    {"offer", color::Orange, Wave, Melt},
    {"pysen", color::Yellow, Spiral, Wind},
    {"cold north", color::Lavender, Rain, Explode},
    {"kalaspuff", color::Coral, Wave, Glitch},
};
constexpr int GREETED_COUNT = sizeof GREETED / sizeof GREETED[0];
constexpr Greeting INTRO = {"GREETINGS TO", color::Light, Rain, Explode};

constexpr uint32_t MAX_MS = 40000;
constexpr uint32_t ARRIVE_MS = 1100;                // until the last pixel is in its place
constexpr uint32_t INTRO_MS = ARRIVE_MS + 1500;     // from one text to the next
constexpr uint32_t NAME_MS = ARRIVE_MS + 2500;
constexpr uint32_t OVERLAP_MS = 250;                // the next one comes while the last one leaves
constexpr uint32_t ALL_MS = 6000;
constexpr int ROOM = int((MAX_MS - INTRO_MS - ALL_MS) / NAME_MS);
constexpr int SHOWN = GREETED_COUNT < ROOM ? GREETED_COUNT : ROOM;
constexpr int ALL = SHOWN + 1;                      // the stage with all of them, after the intro and SHOWN names

// ---- The palette: ramps from dark (0) to a color (15), so that a pixel fades by counting down.
constexpr int LEVELS = 16, TOP = LEVELS - 1;
constexpr int RAMP_LIGHT = 16;
constexpr int DUST = 6, SHADOW = 7;                 // how bright those are
constexpr int ramp(int c) { return c == color::Light ? RAMP_LIGHT : RAMP_LIGHT + LEVELS * (c - color::Green + 1); }

constexpr int BAND = 16, BANDS = H / BAND;
constexpr int MAX_DOTS = 1400, MAX_SQUARES = 2200, MAX_WORDS = 24, MAX_DUST = 110;
constexpr int GONE = 9999;

struct Dot {
  int16_t x, y;    // where it belongs: its top left
  int16_t px, py;  // its middle in the last frame, or GONE
  uint8_t word, shape;  // shape: bit 0 for two pixels wide, bit 1 for two high
  uint8_t r1, r2;
};

struct Word {
  int16_t x, y, w, h;
  int16_t later;  // ms after the stage begins
  uint8_t zoom, tall;  // the width and height of a dot
  uint8_t color, arrive, leave;
};

// A text in the air: its dots lie in the pool from first to last.
struct Swarm {
  int stage;
  int first, count, words;
  bool up;  // fills the pool from its start rather than its end
  Word word[MAX_WORDS];
};

struct Square {
  int16_t x, y;
  uint8_t w, h, c;
  uint16_t next;  // in the same band, 0 for none
};

struct Ink {
  int left, right, top, bottom;  // the last ones not included
};

struct State {
  Swarm swarm[2];
  int now;  // which of them came last
  uint32_t faded;
  Dot pool[MAX_DOTS];
  uint16_t head[BANDS], tail[BANDS];
  int squares;
  Square square[MAX_SQUARES];
};

int ease_out(int u) {
  const int r = 4096 - u;
  return 4096 - (r * r >> 12) * r / 4096;
}
int ease_in(int u) { return u * u >> 12; }
int ease_both(int u) { return u < 2048 ? u * u >> 11 : 4096 - ((4096 - u) * (4096 - u) >> 11); }
// Falls, and bounces twice.
int bounce(int u) {
  if (u < 2400) return u * u / 1406;
  const int middle = u < 3500 ? 2950 : 3798, half = u < 3500 ? 550 : 298, depth = u < 3500 ? 420 : 90;
  const int d = (u - middle) * 256 / half;
  return 4096 - depth + depth * (d * d >> 8) / 256;
}
// Goes past its aim and comes back.
int overshoot(int u) {
  const int r = 4096 - u, cube = (r * r >> 12) * r >> 12;
  return 4096 - cube + (r * sin16(uint32_t(u) * 8) >> 15) * 5 / 8;
}

uint32_t stage_start(int stage) { return stage ? INTRO_MS + uint32_t(stage - 1) * NAME_MS : 0; }

const uint8_t* next_glyph(const char*& c, const Glyph*& g) {
  const uint32_t code = utf8_next(c);
  g = code ? assets::JERSEY_10.find(code) : nullptr;
  return g ? assets::JERSEY_10.bits + g->offset : nullptr;
}
bool inked(const Glyph& g, const uint8_t* bits, int x, int y) {
  return x < g.w && y < g.h && bits[y * ((g.w + 7) / 8) + x / 8] & 0x80 >> x % 8;
}

// The part of a line that has ink, in the font's pixels.
Ink measure(const char* from, const char* to) {
  Ink ink{999, 0, 999, 0};
  const Glyph* g;
  int pen = 0;
  for (const char* c = from; c < to && next_glyph(c, g);) {
    if (g->w) {
      if (pen + g->dx < ink.left) ink.left = pen + g->dx;
      if (pen + g->dx + g->w > ink.right) ink.right = pen + g->dx + g->w;
      if (g->dy < ink.top) ink.top = g->dy;
      if (g->dy + g->h > ink.bottom) ink.bottom = g->dy + g->h;
    }
    pen += g->advance;
  }
  return ink;
}

static_assert(sizeof(State) <= ARENA_BYTES, "the state must fit the arena");

struct Greetings final : Effect {
  State* s = nullptr;
  uint8_t from = 255;  // the name that comes first, 255 before the first time

  const char* name() const override { return "greetings"; }
  Group group() const override { return Group::Text; }
  bool races_beam() const override { return true; }
  uint32_t duration_ms() const override { return stage_start(ALL) + ALL_MS; }

  void start(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    s = ctx.arena.make<State>();
    if (from == 255) from = uint8_t(ctx.rng.below(GREETED_COUNT));
    else if (SHOWN == GREETED_COUNT) from = uint8_t((from + 1 + int(ctx.rng.below(GREETED_COUNT - 1))) % GREETED_COUNT);
    else from = uint8_t((from + SHOWN) % GREETED_COUNT);
    const uint32_t dark = FIXED_RGB[color::Dark];
    for (int c = color::Light; c <= color::Sage; c++)
      for (int i = 0; i < LEVELS; i++) pal.set(ramp(c) + i, mix_rgb(dark, FIXED_RGB[c], i == TOP ? 256 : i * i));
    canvas.fill(RAMP_LIGHT);
    for (Swarm& w : s->swarm) w.stage = -1;
    s->now = 1;
  }

  // ---- What stands where

  static const Greeting& greeting(int i, int first) { return GREETED[(first + i) % GREETED_COUNT]; }

  // Adds the dots of a line, with its ink's top left at (x, y). As large blocks, it needs fewer.
  void add_line(Swarm& w, const char* c, const char* to, const Ink& ink, int x, int y, bool blocks, Rng& rng) {
    const int zoom = w.word[w.words - 1].zoom, tall = w.word[w.words - 1].tall;
    const Swarm& other = s->swarm[&w == s->swarm];
    const int most = MAX_DOTS - (other.stage < 0 ? 0 : other.count);
    int pen = -ink.left;
    const Glyph* g;
    while (c < to) {
      const uint8_t* bits = next_glyph(c, g);
      if (!bits) break;
      uint32_t done[2] = {};  // of this row and the next
      for (int gy = 0; gy < g->h; gy++, done[0] = done[1], done[1] = 0) {
        for (int gx = 0; gx < g->w; gx++) {
          auto free = [&](int px, int py) { return inked(*g, bits, px, py) && !(done[py - gy] >> px & 1); };
          if (!free(gx, gy)) continue;
          int shape = 0;
          if (blocks) {
            if (free(gx + 1, gy)) shape |= 1;
            if (free(gx, gy + 1) && (!shape || free(gx + 1, gy + 1))) shape |= 2;
            const uint32_t both = (shape & 1 ? 3u : 1u) << gx;
            done[0] |= both;
            if (shape & 2) done[1] |= both;
          }
          if (w.count >= most) return;
          Dot& d = s->pool[w.up ? w.count : MAX_DOTS - 1 - w.count];
          w.count++;
          d.x = int16_t(x + (pen + g->dx + gx) * zoom), d.y = int16_t(y + (g->dy - ink.top + gy) * tall);
          d.px = GONE;
          d.word = uint8_t(w.words - 1), d.shape = uint8_t(shape);
          d.r1 = uint8_t(rng.next()), d.r2 = uint8_t(rng.next() >> 9);
        }
      }
      pen += g->advance;
    }
  }

  void add_word(Swarm& w, const Greeting& g, int x, int y, int width, int height, int zoom, int tall, int later) {
    w.word[w.words++] = {int16_t(x), int16_t(y), int16_t(width), int16_t(height), int16_t(later), uint8_t(zoom), uint8_t(tall), g.color, g.arrive, g.leave};
  }

  // One text, as large as fits, in one line or two.
  void one(Swarm& w, const Greeting& g, Rng& rng) {
    const char* end = g.text + strlen(g.text);
    const char* space = strchr(g.text, ' ');
    const Ink whole = measure(g.text, end);
    auto fit = [](int width, int height) {
      const int a = (W - 4) / width, b = (H - 24) / height;
      return a < b ? a : b;
    };
    // The width is what limits most of them, so the letters are taller than in the font.
    auto stretch = [](int zoom, int height) {
      const int most = (H - 40) / height, tall = zoom * 3 / 2;
      return tall < most ? tall : most > zoom ? most : zoom;
    };
    int zoom = fit(whole.right - whole.left, whole.bottom - whole.top);
    if (space) {
      constexpr int GAP = 2;
      const Ink a = measure(g.text, space), b = measure(space + 1, end);
      const int aw = a.right - a.left, bw = b.right - b.left, ah = a.bottom - a.top, bh = b.bottom - b.top;
      const int two = fit(aw > bw ? aw : bw, ah + GAP + bh);
      if (two > zoom) {
        zoom = two;
        const int tall = stretch(zoom, ah + GAP + bh), height = (ah + GAP + bh) * tall, y = (H - height) / 2;
        add_word(w, g, 0, y, W, height, zoom, tall, 0);
        add_line(w, g.text, space, a, (W - aw * zoom) / 2, y, false, rng);
        add_line(w, space + 1, end, b, (W - bw * zoom) / 2, y + (ah + GAP) * tall, false, rng);
        return;
      }
    }
    const int tall = stretch(zoom, whole.bottom - whole.top);
    const int width = (whole.right - whole.left) * zoom, height = (whole.bottom - whole.top) * tall;
    const int x = (W - width) / 2, y = (H - height) / 2;
    add_word(w, g, x, y, width, height, zoom, tall, 0);
    add_line(w, g.text, end, whole, x, y, false, rng);
  }

  // All names, as large as they fit together: the widest first, each in the first row with room.
  void all(Swarm& w, int first, Rng& rng) {
    constexpr int COUNT = GREETED_COUNT < MAX_WORDS ? GREETED_COUNT : MAX_WORDS;
    constexpr int GAP = 5;
    Ink ink[COUNT];
    uint8_t order[COUNT], row[COUNT];
    for (int i = 0; i < COUNT; i++) {
      const char* text = greeting(i, first).text;
      ink[i] = measure(text, text + strlen(text));
      const int width = ink[i].right - ink[i].left;
      int k = i;
      for (; k > 0 && ink[order[k - 1]].right - ink[order[k - 1]].left < width; k--) order[k] = order[k - 1];
      order[k] = uint8_t(i);
    }
    for (int zoom = 8; zoom > 0; zoom--) {
      int used[COUNT] = {}, top[COUNT], bottom[COUNT], rows = 0, height = 0;
      for (const uint8_t i : order) {
        const int width = ink[i].right - ink[i].left;
        int r = 0;
        while (r < rows && (used[r] + GAP + width) * zoom > W - 4) r++;
        if (r == rows) used[rows] = -GAP, top[rows] = 99, bottom[rows] = 0, rows++;
        used[r] += GAP + width;
        if (ink[i].top < top[r]) top[r] = ink[i].top;
        if (ink[i].bottom > bottom[r]) bottom[r] = ink[i].bottom;
        row[i] = uint8_t(r);
      }
      bool fits = true;
      for (int r = 0; r < rows; r++) height += bottom[r] - top[r], fits &= used[r] * zoom <= W - 4;
      if (zoom > 1 && (!fits || (height + rows - 1) * zoom > H - 8)) continue;

      int space = rows > 1 ? (H - 8 - height * zoom) / (rows - 1) : 0;
      if (space > 6 * zoom) space = 6 * zoom;
      int y = (H - height * zoom - space * (rows - 1)) / 2;
      for (int r = 0; r < rows; r++) {
        int x = (W - used[r] * zoom) / 2;
        for (int i = 0; i < COUNT; i++) {
          if (row[i] != r) continue;
          const Greeting& g = greeting(i, first);
          const int width = (ink[i].right - ink[i].left) * zoom, wy = y + (ink[i].top - top[r]) * zoom;
          add_word(w, g, x, wy, width, (ink[i].bottom - ink[i].top) * zoom, zoom, zoom, i * 700 / COUNT);
          add_line(w, g.text, g.text + strlen(g.text), ink[i], x, wy, true, rng);
          x += width + GAP * zoom;
        }
        y += (bottom[r] - top[r]) * zoom + space;
      }
      return;
    }
  }

  void build(int stage, Rng& rng) {
    s->now ^= 1;
    Swarm& w = s->swarm[s->now];
    w.stage = stage, w.count = w.words = 0;
    w.up = s->now;
    if (stage == ALL) all(w, from, rng);
    else one(w, stage ? greeting(stage - 1, from) : INTRO, rng);
  }

  // ---- How it moves

  // Where the middle of a dot is, t ms after its flight began, on its way to (x, y). Returns how
  // far it has come, up to 4096.
  static int arrive(const Word& w, const Dot& d, uint32_t t, int& x, int& y) {
    const int cx = w.x + w.w / 2, cy = w.y + w.h / 2;
    const int dx = x - cx, dy = y - cy;
    const int along = (d.x - w.x) * 256 / (w.w + 1), down = (d.y - w.y) * 256 / (w.h + 1);  // 0 to 255
    int delay = 0, flight = 700;
    switch (w.arrive) {
      case Spiral: delay = d.r1 * 300 / 256, flight = 800; break;
      case Rain: delay = (along * 7 & 127) + (255 - down) * 300 / 256, flight = 650; break;
      case Implode: delay = d.r1 * 200 / 256, flight = 800; break;
      case Wave: delay = along * 400 / 256, flight = 700; break;
      default: delay = d.r1 * 350 / 256, flight = 700; break;
    }
    const int passed = int(t) - delay;
    if (passed <= 0) return 0;
    if (passed >= flight) return 4096;
    const int u = passed * 4096 / flight;
    switch (w.arrive) {
      case Spiral: {
        const int rest = 4096 - ease_out(u);
        const uint32_t turn = uint32_t(rest * 18), at = turn + uint32_t(d.r2) * 256;
        const int c = cos16(turn), n = sin16(turn), r = rest * 230 >> 12;
        x = cx + ((dx * c - dy * n) >> 15) + (r * cos16(at) >> 15);
        y = cy + ((dx * n + dy * c) >> 15) + (r * sin16(at) >> 15);
        break;
      }
      case Rain: y -= (4096 - bounce(u)) * 260 >> 12; break;
      case Implode: {
        const int r = (4096 - overshoot(u)) * 250 >> 12;
        const uint32_t at = uint32_t(d.r2) * 256;
        x += r * cos16(at) >> 15, y += r * sin16(at) >> 15;
        break;
      }
      case Wave: {
        const int rest = 4096 - ease_out(u);
        x += rest * 340 >> 12;
        y += (((cy - y) + (d.r1 - 128) / 4 + (sin16(uint32_t(x * 260) + t * 40) * 80 >> 15)) * rest) >> 12;
        break;
      }
      default: {  // along the grid: across first, and then up or down
        const int z = w.zoom;
        const int from_x = ((d.r2 * 7 & 255) - 128) * 150 / 128 / z * z, from_y = (d.r1 - 128) * 105 / 128 / z * z;
        const int a = 4096 - ease_both(u < 2048 ? u * 2 : 4096), b = 4096 - ease_both(u < 2048 ? 0 : u * 2 - 4096);
        x += (W / 2 + from_x - x) * a >> 12, y += (H / 2 + from_y - y) * b >> 12;
        break;
      }
    }
    return u;
  }

  // The same for its way out. False when it's gone.
  static bool leave(const Word& w, const Dot& d, uint32_t t, int& x, int& y, int& size) {
    const int cx = w.x + w.w / 2, cy = w.y + w.h / 2;
    const int dx = x - cx, dy = y - cy;
    const int along = (d.x - w.x) * 256 / (w.w + 1), down = (d.y - w.y) * 256 / (w.h + 1);
    switch (w.leave) {
      case Explode: {
        const int v = int(t);
        const uint32_t at = uint32_t(d.r1) * 256;
        const int speed = 90 + d.r2;
        x += (dx * 3 + (speed * cos16(at) >> 15)) * v / 1000;
        y += (dy * 4 + (speed * sin16(at) >> 15) - 90) * v / 1000 + v * v / 1700;
        break;
      }
      case Melt: {
        const int v = int(t) - (along * 5 & 255) * 220 / 256 - (255 - down) * 120 / 256;
        if (v > 0) y += v * v / 700;
        break;
      }
      case Vortex: {
        const int v = int(t) - d.r1 / 3;
        if (v <= 0) break;
        const int u = v >= 560 ? 4096 : v * 4096 / 560, rest = 4096 - ease_in(u);
        const uint32_t turn = uint32_t(ease_in(u) * 20);
        const int c = cos16(turn) * rest >> 12, n = sin16(turn) * rest >> 12;
        x = cx + ((dx * c - dy * n) >> 15), y = cy + ((dx * n + dy * c) >> 15);
        size = size * (1024 + rest) / 5120;
        return u < 4096;
      }
      case Wind: {
        const int v = int(t) - (255 - along) * 300 / 256 - d.r1 / 4;
        if (v <= 0) break;
        x += v * v / 420;
        y += sin16(uint32_t(v * 110 + d.r2 * 40)) * (v < 300 ? v : 300) / 300 * 26 >> 15;
        break;
      }
      default: {  // rows that slide apart, each a little later
        const int r = (d.y - w.y) / w.tall, v = int(t) - (r * 5 & 7) * 35;
        if (v > 0) x += (r & 1 ? v * v : -v * v) / 520;
        break;
      }
    }
    return x > -20 && x < W + 20 && y < H + 20;
  }

  // ---- Drawing

  // Puts a rectangle around (x, y) into the lists of the bands it touches.
  void put(int x, int y, int w, int h, int c) {
    x -= w >> 1, y -= h >> 1;
    if (x >= W || y >= H || x + w <= 0 || y + h <= 0) return;
    const int last = (y + h - 1) / BAND;
    for (int b = y < 0 ? 0 : y / BAND; b <= last && b < BANDS; b++) {
      if (s->squares >= MAX_SQUARES) return;
      const int i = s->squares++;
      s->square[i] = {int16_t(x), int16_t(y), uint8_t(w), uint8_t(h), uint8_t(c), 0};
      if (s->head[b]) s->square[s->tail[b]].next = uint16_t(i);
      else s->head[b] = uint16_t(i);
      s->tail[b] = uint16_t(i);
    }
  }

  void dust(uint32_t t) {
    for (int i = 0; i < MAX_DUST; i++) {
      const uint32_t n = uint32_t(i) * 40503u;
      const int near = 1 + i % 3;
      const int x = int((n + t * uint32_t(near) * 12 / 16) & 0x1FFFF) * (W + 16) >> 17;
      const int y = int((n >> 3 & 1023) * H >> 10) + (sin16(t * 9 + n) * 6 * near >> 15);
      put(x - 8, y, 1 + near, 1 + near, ramp(color::Sage) + DUST + near * 2);
    }
  }

  static int swell(int x, uint32_t since) { return sin16(uint32_t(x * 170) - since * 40) * 3 >> 15; }

  // Below a dot that has arrived.
  void shadow(const Swarm& w, int i, uint32_t since) {
    const Dot& d = s->pool[w.up ? i : MAX_DOTS - 1 - i];
    const Word& word = w.word[d.word];
    const int wide = word.zoom << (d.shape & 1), high = word.tall << (d.shape >> 1), off = word.zoom < 8 ? 4 : 6;
    int x = d.x + (wide >> 1), y = d.y + (high >> 1);
    if (since < uint32_t(word.later) || arrive(word, d, since - uint32_t(word.later), x, y) < 4096) return;
    put(x + off, y + off + swell(x, since), wide, high, ramp(word.color) + SHADOW);
  }

  void draw(Swarm& w, uint32_t t) {
    const uint32_t since = t - stage_start(w.stage);
    const uint32_t stay = w.stage ? NAME_MS : INTRO_MS;
    const bool leaves = w.stage != ALL && since >= stay - OVERLAP_MS;
    // Many names need all the room in the lists for themselves.
    const bool shadows = !leaves && w.count * 10 < MAX_SQUARES * 3, trails = w.count * 4 < MAX_SQUARES;
    for (int i = 0; shadows && i < w.count; i++) shadow(w, i, since);
    for (int i = 0; i < w.count; i++) {
      Dot& d = s->pool[w.up ? i : MAX_DOTS - 1 - i];
      const Word& word = w.word[d.word];
      const int wide = word.zoom << (d.shape & 1), high = word.tall << (d.shape >> 1);
      int x = d.x + (wide >> 1), y = d.y + (high >> 1);
      int size = 4096;  // of its full size
      int c = ramp(word.color) + TOP;
      if (leaves) {
        size = 2900;
        if (!leave(word, d, since - (stay - OVERLAP_MS), x, y, size)) {
          d.px = GONE;
          continue;
        }
      } else {
        const int u = since < uint32_t(word.later) ? 0 : arrive(word, d, since - uint32_t(word.later), x, y);
        if (!u) continue;
        if (u < 4096) {
          size = 2600;
          if (word.arrive == Scramble && u < 700) size = 2600 * u / 700;
        } else {
          // A light that sweeps over the text, and a soft swell.
          const int sweep = int(since * 2 / 5 % 960) - 480 - x - y / 2;
          if (unsigned(sweep) < 36) c = RAMP_LIGHT + TOP;
          y += swell(x, since);
        }
      }
      int dw = wide, dh = high;
      if (size < 4096) {
        dw = dw * size >> 12, dh = dh * size >> 12;
        if (dw < 2) dw = 2;
        if (dh < 2) dh = 2;
        // The way since the last frame, so that the trail has no holes.
        if (d.px != GONE) {
          const int mx = x - d.px, my = y - d.py, far = (mx < 0 ? -mx : mx) + (my < 0 ? -my : my);
          if (far > dw && (trails || s->squares < MAX_SQUARES / 3)) {
            put(d.px + mx / 3, d.py + my / 3, dw, dh, c - 4);
            put(d.px + mx * 2 / 3, d.py + my * 2 / 3, dw, dh, c - 2);
          }
        }
      } else {
        // A shadow makes the letters solid, and gaps show the pixels where they are large.
        if (word.zoom >= 7) dw--, dh--;
      }
      d.px = int16_t(x), d.py = int16_t(y);
      put(x, y, dw, dh, c);
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms;
    int stage = s->swarm[s->now].stage;
    while (stage < ALL && t >= stage_start(stage + 1)) build(++stage, ctx.rng);

    memset(s->head, 0, sizeof s->head);
    s->squares = 1;  // 0 is the end of a list
    dust(t);
    Swarm& before = s->swarm[s->now ^ 1];
    if (before.stage >= 0) draw(before, t);
    draw(s->swarm[s->now], t);

    // Trails take a third of a second to fade.
    const uint32_t step = t / 22;
    int fades = int(step - s->faded);
    s->faded = step;
    if (fades > TOP) fades = TOP;

    for (int b = 0; b < BANDS; b++) {
      canvas.row(b * BAND + BAND - 1);
      uint8_t* top = canvas.px + b * BAND * W;
      uint32_t* px = reinterpret_cast<uint32_t*>(top);
      for (int i = 0; i < BAND * W / 4; i++) {
        uint32_t v = px[i];
        for (int k = 0; k < fades; k++) v -= ((v & 0x0F0F0F0F) + 0x0F0F0F0F) >> 4 & 0x01010101;
        px[i] = v;
      }
      for (int i = s->head[b]; i; i = s->square[i].next) {
        const Square& q = s->square[i];
        const int y0 = q.y > b * BAND ? q.y - b * BAND : 0, y1 = q.y + q.h - b * BAND < BAND ? q.y + q.h - b * BAND : BAND;
        const int x0 = q.x > 0 ? q.x : 0, x1 = q.x + q.w < W ? q.x + q.w : W;
        for (int y = y0; y < y1; y++)
          for (uint8_t *p = top + y * W + x0, *end = top + y * W + x1; p < end; p++) *p = q.c;
      }
    }
  }
} greetings;

}  // namespace

Effect& fx_greetings = greetings;
