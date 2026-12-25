// Green flames that lick around "40C3", with sparks.
// The fire is a field of heat with a cell for each 2x2 pixels. Per cell and step: the mean of
// four cells below it, less what a drifting cloud of cold takes. Per cell and frame: a dither
// lookup, and four pixels to store.
#include <cstring>

#include "assets/fonts.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/dither.h"

namespace {

constexpr int CW = W / 2, CH = H / 2;
constexpr int ROWS = CH + 3;      // the fire is fed below the canvas
constexpr int COLD = 64;          // the cloud of cold is a seamless square of this size
constexpr int BASE = color::FirstFree;
constexpr int LEVELS = 11;
constexpr uint32_t STEP_MS = 16;
constexpr int SPARKS = 48;

constexpr int CELL = 4;           // cells to a pixel of the font's drawing
constexpr int TEXT_W = 30, TEXT_H = 10;  // in the drawing's pixels
constexpr int TEXT_X = (CW - TEXT_W * CELL) / 2 + 2, TEXT_Y = 52;

constexpr uint8_t CLEAR = 255;

struct Spark {
  int16_t x, y;    // sixteenths of a cell
  int16_t vx, vy;  // per step
  uint8_t life;    // steps left
};

struct State {
  uint8_t heat[ROWS][CW];
  uint8_t cold[COLD * COLD];
  uint32_t letters[TEXT_H];
  uint8_t text[TEXT_H * CELL + 2][TEXT_W * CELL + 2];  // a color for each cell, or CLEAR
  Spark sparks[SPARKS];
  uint32_t steps;
};

struct Fire final : Effect {
  State* s = nullptr;

  const char* name() const override { return "fire"; }
  bool races_beam() const override { return true; }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    read_letters();
    make_cold(ctx.rng);
    static constexpr uint32_t C[] = {FIXED_RGB[color::Dark], 0x10260F, 0x1E3A17, FIXED_RGB[color::Forest], 0x4C7A3A, 0x5E9A41,
                                     FIXED_RGB[color::Green], 0x92C552, 0xB6D45A, 0xDDE27A, 0xF4F3C0};
    static_assert(sizeof C / sizeof C[0] == LEVELS, "a color for each level");
    for (int i = 0; i < LEVELS; i++) pal.set(BASE + i, C[i]);
    pal.set(BASE + LEVELS, C[LEVELS - 1]);
    for (int i = 0; i < 70; i++) step(ctx.rng);  // it burns already when it comes on
  }

  // The letters as bits, from the font's smallest size, which has a pixel for each of its drawing.
  void read_letters() {
    int pen = 0;
    for (const char* c = "40C3"; *c; c++) {
      const Glyph* g = assets::JERSEY_10.find(uint32_t(*c));
      for (int y = 0; y < g->h; y++)
        for (int x = 0; x < g->w; x++) {
          const int row = y + g->dy - (assets::JERSEY_10.ascent - TEXT_H), column = pen + g->dx + x;
          if (assets::JERSEY_10.bits[g->offset + uint32_t(y * ((g->w + 7) / 8) + x / 8)] & 0x80 >> x % 8 && row >= 0 && row < TEXT_H)
            s->letters[row] |= 1u << column;
        }
      pen += g->advance;
    }
    // Light, with a dark line around it.
    for (int j = 0; j < TEXT_H * CELL + 2; j++)
      for (int i = 0; i < TEXT_W * CELL + 2; i++) {
        const int x = TEXT_X - 1 + i, y = TEXT_Y - 1 + j;
        const bool beside = letter(x - 1, y) || letter(x + 1, y) || letter(x, y - 1) || letter(x, y + 1);
        s->text[j][i] = letter(x, y) ? uint8_t(color::Light) : beside ? uint8_t(color::Dark) : CLEAR;
      }
  }

  // Random points, smoothed until they are clouds. Its edges join.
  void make_cold(Rng& rng) {
    uint8_t* c = s->cold;
    for (int i = 0; i < COLD * COLD; i++) c[i] = uint8_t(rng.below(100) < 9 ? 255 : 0);
    for (int pass = 0; pass < 5; pass++)
      for (int i = 0; i < COLD * COLD; i++) {
        const int x = i % COLD, y = i / COLD, m = COLD - 1;
        const int sum = c[y * COLD + ((x + 1) & m)] + c[y * COLD + ((x - 1) & m)] + c[((y + 1) & m) * COLD + x] + c[((y - 1) & m) * COLD + x];
        c[i] = uint8_t(sum / 4);
      }
    int most = 1;
    for (int i = 0; i < COLD * COLD; i++) most = c[i] > most ? c[i] : most;
    for (int i = 0; i < COLD * COLD; i++) c[i] = uint8_t(c[i] * 12 / most);
  }

  bool letter(int x, int y) const {  // cells
    x -= TEXT_X, y -= TEXT_Y;
    return x >= 0 && y >= 0 && x < TEXT_W * CELL && y < TEXT_H * CELL && s->letters[y / CELL] >> x / CELL & 1;
  }

  void step(Rng& rng) {
    const uint32_t n = s->steps++;
    // Every 4.4 seconds it flares up: less cold and more sparks for 0.6 seconds.
    const bool flare = n % 275 >= 180 && n % 275 < 218;
    // The ground: hot spots that wander.
    for (int x = 0; x < CW; x++) {
      const int glow = 150 + sin8(uint32_t(x * 5) + n * 2) / 3 + sin8(uint32_t(x * 11) - n * 3) / 3 + int(rng.below(90)) - 20;
      const uint8_t h = uint8_t(glow < 0 ? 0 : glow > 255 ? 255 : glow);
      s->heat[ROWS - 1][x] = s->heat[ROWS - 2][x] = h;
    }
    // The letters burn along their tops and sides.
    for (int j = 0; j < TEXT_H; j++)
      for (int i = 0; i < TEXT_W; i++) {
        if (!(s->letters[j] >> i & 1)) continue;
        const bool top = !j || !(s->letters[j - 1] >> i & 1);
        const int h = top ? 150 + int(rng.below(106)) : flare ? 170 : 70 + int(rng.below(60));
        for (int y = 0; y < CELL; y++) memset(&s->heat[TEXT_Y + j * CELL + y][TEXT_X + i * CELL], h, CELL);
      }
    // Everything rises by a cell.
    const int calm = flare ? 1 : 0;
    for (int y = 0; y < ROWS - 2; y++) {
      uint8_t* to = s->heat[y];
      const uint8_t* a = s->heat[y + 1];
      const uint8_t* b = s->heat[y + 2];
      const uint8_t* cold = &s->cold[((uint32_t(y) + n) & (COLD - 1)) * COLD];
      const uint32_t drift = uint32_t(sin8(n / 2 + uint32_t(y)) / 24 + 64);
      for (int x = 0; x < CW; x++) {
        const int left = x ? a[x - 1] : a[x], right = x + 1 < CW ? a[x + 1] : a[x];
        const int h = ((left + a[x] + right + b[x]) >> 2) - (cold[(uint32_t(x) + drift) & (COLD - 1)] >> calm);
        to[x] = uint8_t(h < 0 ? 0 : h);
      }
    }
    for (Spark& p : s->sparks) {
      if (p.life) {
        p.life--;
        p.vx = int16_t(p.vx + rng.range(-2, 2));
        p.x = int16_t(p.x + p.vx), p.y = int16_t(p.y + p.vy);
      } else if (rng.below(flare ? 12 : 60) == 0) {
        p = Spark{int16_t(rng.range(8, CW - 8) * 16), int16_t(rng.range(TEXT_Y, CH) * 16), int16_t(rng.range(-6, 6)),
                  int16_t(-rng.range(9, 22)), uint8_t(rng.range(40, 110))};
      }
    }
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    // Steps of 16 ms, but no more than 4 after a late frame: the rest is forgotten.
    const uint32_t due = ctx.dt_ms ? (ctx.t_ms / STEP_MS) - ((ctx.t_ms - ctx.dt_ms) / STEP_MS) : 0;
    for (uint32_t i = 0; i < due && i < 4; i++) step(ctx.rng);

    // A level for each heat, and how far it is to the next one, in sixteenths.
    uint8_t level[256];
    for (int h = 0; h < 256; h++) {
      const int l = h * (LEVELS - 1) * 16 / 255, within = l & 15;
      level[h] = uint8_t(l >> 4 << 4 | (within < 5 ? 0 : within > 11 ? 15 : (within - 5) * 5 / 2));
    }
    for (int y = 0; y < CH; y++) {
      canvas.row(2 * y + 1);
      uint8_t* row = canvas.px + 2 * y * W;
      uint8_t* out = row;
      const uint8_t* heat = s->heat[y];
      const uint8_t* threshold = BAYER4[y & 3];
      for (int x = 0; x < CW; x++, out += 2) {
        const int l = level[heat[x]];
        out[0] = out[1] = uint8_t(BASE + (l >> 4) + ((l & 15) > threshold[x & 3]));
      }
      if (y >= TEXT_Y - 1 && y <= TEXT_Y + TEXT_H * CELL) {
        const uint8_t* text = s->text[y - TEXT_Y + 1];
        out = row + 2 * (TEXT_X - 1);
        for (int x = 0; x < TEXT_W * CELL + 2; x++, out += 2)
          if (text[x] != CLEAR) out[0] = out[1] = text[x];
      }
      for (const Spark& p : s->sparks) {
        const int up = y - (p.y >> 4), x = p.x >> 4;
        if (!p.life || up < 0 || up > 1 || x < 0 || x > CW - 2) continue;
        memset(row + 2 * x, p.life > 40 ? color::Yellow : p.life > 15 ? color::Orange : color::Forest, p.life > 25 ? 4 : 2);
      }
      memcpy(row + W, row, W);
    }
  }
} fire;

}  // namespace

Effect& fx_fire = fire;
