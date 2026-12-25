// Rotozoomer over a sheet of the style guide's icons. It dives into one icon after another, each
// upright when it fills the screen, and turns the other way after each.
// Per pixel: two additions and one lookup in the sheet, which lies in the arena.
#include <cmath>

#include "assets/tiles.h"
#include "core/effect.h"

namespace {

constexpr int CELL = 64, COLUMNS = 4, ROWS = 2;
constexpr int SHEET_W = CELL * COLUMNS, SHEET_H = CELL * ROWS;  // 32 KB
constexpr int BASE = color::FirstFree;

// Four pairs of ground and ink, with 16 colors from one to the other.
enum Look : uint8_t { GreenInk, GreenGround, PinkInk, LightInk, LOOKS };

struct Cell {
  const assets::Tile* tile;
  Look look;
};
const Cell CELLS[ROWS][COLUMNS] = {
    {{&assets::TILE_LOGO, GreenGround}, {&assets::TILE_HEART, PinkInk}, {&assets::TILE_CAT, GreenGround}, {&assets::TILE_SWIRL, LightInk}},
    {{&assets::TILE_STARS, GreenInk}, {&assets::TILE_BARBARA, GreenGround}, {&assets::TILE_LOGO, LightInk}, {&assets::TILE_CHAOSKNOTEN, GreenGround}},
};

// The icons it dives into: column and row. The next one may be beyond the sheet's edge, which repeats.
constexpr int8_t STOPS[][2] = {{0, 0}, {1, 0}, {2, -1}, {1, -1}, {3, 0}};
constexpr int STOP_COUNT = sizeof STOPS / sizeof STOPS[0];
constexpr uint32_t DIVE_MS = 7000, FIRST_MS = 1700;  // from one icon to the next, and to the first

float smooth(float k) { return k * k * k * (k * (k * 6 - 15) + 10); }

struct Rotozoom final : Effect {
  uint8_t* sheet = nullptr;

  const char* name() const override { return "rotozoom"; }
  Group group() const override { return Group::Pattern; }
  bool races_beam() const override { return true; }
  uint32_t duration_ms() const override { return FIRST_MS + 3 * DIVE_MS + 1500; }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    sheet = ctx.arena.make<uint8_t>(SHEET_W * SHEET_H);
    for (int y = 0; y < SHEET_H; y++)
      for (int x = 0; x < SHEET_W; x++) {
        const Cell& c = CELLS[y / CELL][x / CELL];
        sheet[y * SHEET_W + x] = uint8_t(BASE + c.look * 16 + c.tile->at(x, y));
      }
    const uint32_t dark = FIXED_RGB[color::Dark], green = FIXED_RGB[color::Green];
    pal.gradient(BASE + GreenInk * 16, BASE + GreenInk * 16 + 15, dark, green);
    pal.gradient(BASE + GreenGround * 16, BASE + GreenGround * 16 + 15, green, dark);
    pal.gradient(BASE + PinkInk * 16, BASE + PinkInk * 16 + 15, dark, FIXED_RGB[color::Pink]);
    pal.gradient(BASE + LightInk * 16, BASE + LightInk * 16 + 15, dark, FIXED_RGB[color::Light]);
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    constexpr float TURN = 6.2831853f;
    const uint32_t at = ctx.t_ms + DIVE_MS - FIRST_MS;
    const int stop = int(at / DIVE_MS);
    const float part = float(at % DIVE_MS) / float(DIVE_MS), k = smooth(part);
    const auto &from = STOPS[(stop + STOP_COUNT - 1) % STOP_COUNT], &to = STOPS[stop % STOP_COUNT];
    const float x = (float(from[0]) + float(to[0] - from[0]) * k + 0.5f) * CELL;
    const float y = (float(from[1]) + float(to[1] - from[1]) * k + 0.5f) * CELL;
    const float sway = 0.12f * sinf(float(ctx.t_ms) * 0.0016f - 2.72f);  // 0 at the first icon
    const float angle = (stop & 1 ? k : -k) * TURN + sway;
    // Pixels of the sheet for each on the screen: a quarter in an icon, 1.7 on the way.
    const float zoom = exp2f(-0.62f - 1.38f * cosf(part * TURN));

    const float c = cosf(angle) * zoom * 65536, s = sinf(angle) * zoom * 65536;
    const uint32_t ux = uint32_t(int32_t(c)), vx = uint32_t(int32_t(s));  // per pixel, 16.16
    uint32_t left_u = uint32_t(int32_t(x * 65536 - c * (W / 2) + s * (H / 2)));
    uint32_t left_v = uint32_t(int32_t(y * 65536 - s * (W / 2) - c * (H / 2)));
    const uint8_t* from_sheet = sheet;
    for (int row_y = 0; row_y < H; row_y++) {
      uint8_t* row = canvas.row(row_y);
      uint32_t u = left_u, v = left_v;
      for (int i = 0; i < W; i++) {
        row[i] = from_sheet[(v >> 8 & (SHEET_H - 1) << 8) | (u >> 16 & (SHEET_W - 1))];
        u += ux, v += vx;
      }
      left_u -= vx, left_v += ux;
    }
  }
} rotozoom;

static_assert(SHEET_W == 256, "a row of the sheet is found by shifting by 8");

}  // namespace

Effect& fx_rotozoom = rotozoom;
