// Does it run that game? Almost: a walk through a maze, with a bottle of Mate in hand. It fires
// hearts at every citizen, until all of them are friends. The screens melt like they did in 1993.
// For every other column, a ray looks for the first wall, in floats. The rows then come from the
// wall's texture, or from the floor and the ceiling: per pair of pixels, that's one multiplication
// and one look into a tile. Citizens are pictures drawn over that, where no wall is before them.
#include <cstring>
#include <initializer_list>

#include "assets/citizens.h"
#include "assets/fonts.h"
#include "assets/icons.h"
#include "assets/tiles.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/ease.h"

namespace {

constexpr int VIEW = 192;           // rows of the view, with the bar below it
constexpr int MIDDLE = VIEW / 2;
constexpr int COLUMNS = W / 2;
constexpr int HAND = W / 2 + 74;     // where it holds the bottle
constexpr float ZOOM = 242;         // pixels for a wall that is one cell away
constexpr float WIDE = W / 2 / ZOOM;  // half the view's width at that distance

// ---- The maze

constexpr int SIZE = 12;
constexpr char MAZE[SIZE][SIZE + 1] = {
    "#K###h##c###",
    "#....##....#",
    "s....##....h",
    "#..........#",
    "#....##....#",
    "##s#####..#s",
    "##c##h###.##",
    "#....##....#",
    "3....##....#",
    "4..........c",
    "#....##....#",
    "##K####s#h##",
};
struct Material {
  char cell;
  const assets::Tile* tile;  // or nullptr for bricks
  uint8_t back, ink;
};
constexpr Material MATERIALS[] = {
    {'#', nullptr, color::Forest, color::Dark},
    {'K', &assets::TILE_CHAOSKNOTEN, color::Dark, color::Green},
    {'h', &assets::TILE_HEART, color::Dark, color::Pink},
    {'c', &assets::TILE_CAT, color::Orange, color::Dark},
    {'s', &assets::TILE_SQUARES, color::Teal, color::Dark},
    {'4', &assets::FACE_LEFT, color::Dark, color::Lavender},
    {'3', &assets::FACE_RIGHT, color::Dark, color::Lavender},
};
constexpr int MATERIAL_COUNT = sizeof MATERIALS / sizeof MATERIALS[0];

// Where it goes. Corners are cut.
struct Spot {
  float x, y;
};
constexpr Spot WAY[] = {{2.5f, 1.7f}, {2.5f, 3.5f}, {9.5f, 3.5f}, {9.5f, 9.0f}, {1.5f, 9.0f}};
constexpr int WAY_COUNT = sizeof WAY / sizeof WAY[0];

// How far along it is at which time.
struct Step {
  uint32_t t;
  float at;
};
constexpr uint32_t TITLE_MS = 1700, MELT_MS = 1100, START_MS = TITLE_MS + MELT_MS;
constexpr Step STEPS[] = {{START_MS + 1500, 0}, {START_MS + 5700, 7.2f}, {START_MS + 7100, 7.5f}, {START_MS + 10600, 12.7f},
                          {START_MS + 12000, 13.0f}, {START_MS + 15800, 19.7f}, {START_MS + 17600, 20.2f}};
constexpr int STEP_COUNT = sizeof STEPS / sizeof STEPS[0];
constexpr uint32_t SCORE_MS = STEPS[STEP_COUNT - 1].t, END_MS = SCORE_MS + 5600;

struct Target {
  const assets::Citizen* citizen;
  Spot spot;
  uint32_t shot;  // when the heart leaves
  const char* message;
};
constexpr uint32_t FLY_MS = 420, GLAD_MS = 1500;
constexpr Target TARGETS[] = {
    {&assets::ADAM_96, {2.5f, 4.0f}, START_MS + 700, "ADAM IS A FRIEND"},
    {&assets::BARBARA_96, {10.4f, 3.5f}, START_MS + 5500, "BARBARA IS A FRIEND"},
    {&assets::BEP_96, {9.5f, 10.2f}, START_MS + 10400, "EVEN BEP IS A FRIEND"},
    {&assets::MONA_96, {1.6f, 9.0f}, START_MS + 15900, "MONA IS A FRIEND"},
};
constexpr int TARGET_COUNT = sizeof TARGETS / sizeof TARGETS[0];

// ---- Colors

constexpr int DEPTHS = 6, INKS = 4;
constexpr int WALLS = color::FirstFree;  // INKS for each of DEPTHS for each material
constexpr int FLOOR = WALLS + MATERIAL_COUNT * DEPTHS * INKS, FLOORS = 10;  // two each
constexpr int CEILING = FLOOR + 2 * FLOORS;                                 // FLOORS of them
constexpr int BAR = CEILING + FLOORS;                                       // light, middle and shadow

constexpr int SHEET_W = 160, SHEET_H = 64;

struct State {
  // For each column of two pixels:
  int16_t top[COLUMNS], bottom[COLUMNS];  // of the wall
  int32_t step[COLUMNS];                  // through the texture for each row, 16.16
  const uint8_t* texture[COLUMNS];        // its column
  uint8_t shade[COLUMNS];                 // its first color
  float depth[COLUMNS];
  uint8_t melt_later[COLUMNS];
  int16_t melted[COLUMNS];                // rows
  uint8_t bricks[64 * 64];
  uint8_t sheet[SHEET_H][SHEET_W];        // the text that melts, in large pixels: 1 where there is ink
  uint8_t sheet_x[COLUMNS], sheet_y[VIEW];
};
static_assert(sizeof(State) <= ARENA_BYTES, "the state must fit the arena");

struct Citizen3d final : Effect {
  State* s = nullptr;
  float x = 0, y = 0, dx = 0, dy = 0;  // where it is, and which way it looks

  const char* name() const override { return "citizen3d"; }
  Group group() const override { return Group::Flight; }
  bool races_beam() const override { return true; }
  uint32_t duration_ms() const override { return END_MS; }

  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    s = ctx.arena.make<State>();
    const uint32_t dark = FIXED_RGB[color::Dark], forest = FIXED_RGB[color::Forest], green = FIXED_RGB[color::Green];
    for (int m = 0; m < MATERIAL_COUNT; m++)
      for (int d = 0; d < DEPTHS; d++)
        for (int i = 0; i < INKS; i++) {
          const uint32_t back = m ? FIXED_RGB[MATERIALS[m].back] : mix_rgb(forest, green, 70);
          pal.set(WALLS + (m * DEPTHS + d) * INKS + i, mix_rgb(mix_rgb(back, FIXED_RGB[MATERIALS[m].ink], i * 85), dark, d * 38));
        }
    for (int i = 0; i < FLOORS; i++) {
      pal.set(FLOOR + i * 2, mix_rgb(dark, FIXED_RGB[color::Taupe], 30 + i * 12));
      pal.set(FLOOR + i * 2 + 1, mix_rgb(dark, FIXED_RGB[color::Taupe], 45 + i * 20));
      pal.set(CEILING + i, mix_rgb(dark, FIXED_RGB[color::Lavender], 8 + i * 8));
    }
    pal.set(BAR, mix_rgb(FIXED_RGB[color::Sage], FIXED_RGB[color::Light], 60));
    pal.set(BAR + 1, mix_rgb(forest, FIXED_RGB[color::Sage], 60));
    pal.set(BAR + 2, mix_rgb(dark, forest, 140));

    for (int v = 0; v < 64; v++)
      for (int u = 0; u < 64; u++) {
        const int along = u + (v / 16 & 1) * 16;
        const bool gap = v % 16 < 2 || along % 32 < 2;
        s->bricks[v * 64 + u] = gap ? 12 : ((along / 32 * 5 + v / 16 * 3) % 4 == 0 ? 4 : 0);
      }
    int later = 60;
    for (int c = 0; c < COLUMNS; c++) {
      if (c % 2 == 0) later += ctx.rng.range(-24, 24);
      later = later < 0 ? 0 : later > 120 ? 120 : later;
      s->melt_later[c] = uint8_t(later);
    }
    write_title();
  }

  // ---- The sheets of text

  void clear_sheet(int zoom) {
    memset(s->sheet, 0, sizeof s->sheet);
    for (int c = 0; c < COLUMNS; c++) s->sheet_x[c] = uint8_t(c * 2 / zoom);
    for (int r = 0; r < VIEW; r++) s->sheet_y[r] = uint8_t(r / zoom < SHEET_H ? r / zoom : SHEET_H - 1);
  }
  static int width(const char* text) { return text_width(assets::JERSEY_10, text); }
  void write(int px, int py, const char* text) {
    const Font& font = assets::JERSEY_10;
    for (; *text; text++) {
      const Glyph& g = *font.find(uint8_t(*text));
      for (int gy = 0; gy < g.h; gy++)
        for (int gx = 0; gx < g.w; gx++) {
          const int cx = px + g.dx + gx, cy = py + g.dy + gy - 3;
          if (unsigned(cx) < SHEET_W && unsigned(cy) < SHEET_H && font.bits[g.offset + uint32_t(gy * ((g.w + 7) / 8) + gx / 8)] & 0x80 >> gx % 8)
            s->sheet[cy][cx] = 1;
        }
      px += g.advance;
    }
  }
  void write_title() {
    clear_sheet(5);
    write((64 - width("CITIZEN")) / 2, 7, "CITIZEN");
    write((64 - width("3D")) / 2, 21, "3D");
  }
  // The numbers count up one after the other.
  void write_score(uint32_t t) {
    clear_sheet(3);
    struct Line {
      const char* what;
      int percent;
    };
    static constexpr Line LINES[] = {{"KILLS", 0}, {"FRIENDS", 100}, {"SECRETS", 42}};
    write(8, 4, "ALL FRIENDS!");
    for (int i = 0; i < 3; i++) {
      const int py = 21 + i * 14;
      write(8, py, LINES[i].what);
      const uint32_t from = 900 + uint32_t(i) * 700;
      if (t < from) continue;
      const int n = int(progress(t, from, 600) * float(LINES[i].percent));
      char digits[5] = {};
      int k = 0;
      if (n >= 100) digits[k++] = char('0' + n / 100);
      if (n >= 10) digits[k++] = char('0' + n / 10 % 10);
      digits[k++] = char('0' + n % 10), digits[k] = '%';
      write(98 - width(digits), py, digits);
    }
  }

  // ---- Walking

  static Spot spot_at(float at) {
    for (int i = 0; i + 1 < WAY_COUNT; i++) {
      const float ax = WAY[i + 1].x - WAY[i].x, ay = WAY[i + 1].y - WAY[i].y;
      const float length = (ax < 0 ? -ax : ax) + (ay < 0 ? -ay : ay);  // they all go along the maze
      if (at <= length) return {WAY[i].x + ax * at / length, WAY[i].y + ay * at / length};
      at -= length;
    }
    return WAY[WAY_COUNT - 1];
  }
  // The mean of the way around a point, which cuts the corners.
  static Spot smooth(float at) {
    Spot sum{0, 0};
    for (int i = -4; i <= 4; i++) {
      const float k = at + float(i) * 0.14f;
      const Spot p = spot_at(k < 0 ? 0 : k);
      sum.x += p.x / 9, sum.y += p.y / 9;
    }
    return sum;
  }
  void walk(uint32_t t) {
    float at = 0;
    for (int i = 0; i + 1 < STEP_COUNT; i++)
      if (t > STEPS[i].t) at = mix(STEPS[i].at, STEPS[i + 1].at, ease_both(progress(t, STEPS[i].t, STEPS[i + 1].t - STEPS[i].t)));
    const Spot here = smooth(at), ahead = smooth(at + 0.7f);
    x = here.x, y = here.y;
    dx = ahead.x - x, dy = ahead.y - y;
    const int square = int((dx * dx + dy * dy) * 1e6f);
    const float length = float(isqrt(uint32_t(square))) / 1000;
    dx /= length, dy /= length;
  }

  void cast() {
    for (int c = 0; c < COLUMNS; c++) {
      const float side = (float(c) + 0.5f - COLUMNS / 2) / (COLUMNS / 2) * WIDE;
      float rx = dx - dy * side, ry = dy + dx * side;
      if (rx > -1e-4f && rx < 1e-4f) rx = 1e-4f;
      if (ry > -1e-4f && ry < 1e-4f) ry = 1e-4f;
      int mx = int(x), my = int(y);
      const float each_x = rx < 0 ? -1 / rx : 1 / rx, each_y = ry < 0 ? -1 / ry : 1 / ry;
      float next_x = (rx < 0 ? x - float(mx) : float(mx + 1) - x) * each_x;
      float next_y = (ry < 0 ? y - float(my) : float(my + 1) - y) * each_y;
      bool across = false;  // whether the wall was met going up or down
      char cell = '.';
      for (int n = 0; n < 2 * SIZE && cell == '.'; n++) {
        across = next_y < next_x;
        if (across) next_y += each_y, my += ry < 0 ? -1 : 1;
        else next_x += each_x, mx += rx < 0 ? -1 : 1;
        cell = unsigned(mx) < SIZE && unsigned(my) < SIZE ? MAZE[my][mx] : '#';
      }
      float depth = across ? next_y - each_y : next_x - each_x;
      if (depth < 0.1f) depth = 0.1f;
      const float hit = across ? x + rx * depth : y + ry * depth;
      int u = int((hit - float(int(hit))) * 64) & 63;
      if (across ? ry > 0 : rx < 0) u = 63 - u;

      int m = MATERIAL_COUNT - 1;
      while (m && MATERIALS[m].cell != cell) m--;
      const int high = int(ZOOM / depth);
      s->depth[c] = depth;
      s->top[c] = int16_t(MIDDLE - high / 2), s->bottom[c] = int16_t(MIDDLE - high / 2 + high);
      s->step[c] = (64 << 16) / high;
      s->texture[c] = (MATERIALS[m].tile ? MATERIALS[m].tile->px : s->bricks) + u;
      int d = int(depth * 0.62f) + across;
      if (d >= DEPTHS) d = DEPTHS - 1;
      s->shade[c] = uint8_t(WALLS + (m * DEPTHS + d) * INKS);
    }
  }

  // ---- Drawing

  // Row `line` of the view. While a sheet melts, it falls off the view, or the view falls off a sheet.
  template <bool Melting>
  void view_row(uint8_t* row, int line, bool sheet_falls) {
    const int far = line < MIDDLE ? MIDDLE - line : line - MIDDLE + 1;
    const float depth = ZOOM / 2 / float(far);
    const int level = far * FLOORS / (MIDDLE + 1);
    const uint8_t ceiling = uint8_t(CEILING + level), floor = uint8_t(FLOOR + level * 2);
    uint32_t u = uint32_t(int((x + (dx + dy * WIDE) * depth) * 65536)), v = uint32_t(int((y + (dy - dx * WIDE) * depth) * 65536));
    const uint32_t du = uint32_t(int(-dy * WIDE * depth * 65536 / (COLUMNS / 2))), dv = uint32_t(int(dx * WIDE * depth * 65536 / (COLUMNS / 2)));
    const uint8_t* sheet = s->sheet[s->sheet_y[line]];
    for (int c = 0; c < COLUMNS; c++, u += du, v += dv, row += 2) {
      int r = line;
      if (Melting) {
        const int off = s->melted[c];
        if (sheet_falls ? line >= off : line < off) {
          const uint8_t* text = sheet_falls ? s->sheet[s->sheet_y[line - off]] : sheet;
          row[0] = row[1] = text[s->sheet_x[c]] ? color::Yellow : color::Dark;
          continue;
        }
        if (!sheet_falls) r -= off;
      }
      uint8_t p;
      if (r < s->top[c]) p = ceiling;
      else if (r >= s->bottom[c]) p = uint8_t(floor + ((u ^ v) >> 15 & 1));
      else p = uint8_t(s->shade[c] + (s->texture[c][uint32_t((r - s->top[c]) * s->step[c]) >> 16 << 6] >> 2));
      row[0] = row[1] = p;
    }
  }

  // Where something that stands in the maze is on the screen.
  bool project(Spot spot, float& depth, int& middle) const {
    const float ax = spot.x - x, ay = spot.y - y;
    depth = ax * dx + ay * dy;
    if (depth < 0.35f) return false;
    middle = W / 2 + int((ay * dx - ax * dy) / depth * ZOOM);
    return true;
  }

  void citizen(Canvas& canvas, const Target& target, uint32_t t, bool sheet_falls) {
    float depth;
    int middle;
    if (!project(target.spot, depth, middle)) return;
    const assets::Image& body = target.citizen->body;
    const float scale = ZOOM / depth * 0.82f / 96;
    const uint32_t hit = target.shot + FLY_MS;
    const bool friendly = t >= hit;
    // Friends hop.
    const uint32_t hop = t - hit;
    int lift = friendly && hop < 1800 ? int(float(sin16(hop * 65536 / 1200 & 0x7FFF)) / 32768 * 26 * scale) : 0;
    if (!friendly) lift = int(float(sin16(t * 60)) / 32768 * 2 * scale);
    const int w = int(float(body.w) * scale), h = int(float(body.h) * scale);
    const int left = middle - w / 2, top = MIDDLE + int(ZOOM / depth / 2) - h - lift;
    if (left >= W || left + w <= 0 || h < 2) return;
    const int step = int(65536 / scale);
    bool whole = true;
    for (int px = 0; px < w; px++) {
      const int sx = left + px;
      if (unsigned(sx) >= unsigned(W)) continue;
      const int c = sx / 2;
      if (s->depth[c] < depth) {
        whole = false;
        continue;
      }
      const int u = px * step >> 16;
      if (u >= body.w) break;
      const int off = s->melted[c], from = sheet_falls ? 0 : off, to = sheet_falls ? off : VIEW;
      const uint8_t* bits = body.px + (u >> 1);
      const int stride = (body.w + 1) >> 1, shift = u & 1 ? 0 : 4;
      int sy = top + (sheet_falls ? 0 : off);
      for (int v = 0; v < body.h * 65536 && sy < to; v += step, sy++) {
        if (sy < from || sy < 0) continue;
        const int p = bits[(v >> 16) * stride] >> shift & 15;
        if (p != assets::CLEAR) canvas.px[sy * W + sx] = uint8_t(p);
      }
    }
    const int off = s->melted[(middle < 0 ? 0 : middle >= W ? W - 1 : middle) / 2];
    if (!whole || off != (sheet_falls ? VIEW : 0)) return;
    const int zoom = int(scale * 256);
    for (int i = 0; i < target.citizen->eye_count; i++) {
      const assets::Eye& e = target.citizen->eyes[i];
      auto put = [&](const assets::Bitmap& b, int bx, int by, uint8_t color) {
        assets::draw_scaled(canvas, b, left + int((float(bx) + float(b.w) / 2) * scale), top + int((float(by) + float(b.h) / 2) * scale), zoom, color);
      };
      if (e.white.w) put(e.white, e.x, e.y, e.white_color);
      put(e.pupil, e.x + e.px, e.y + e.py, e.pupil_color);
    }
    if (friendly && hop < GLAD_MS) {
      // Hearts go up around a new friend.
      for (int i = 0; i < 7; i++) {
        const uint32_t age = hop - uint32_t(i) * 110;
        if (age > 900) continue;
        const int hx = middle + (sin16(uint32_t(i) * 25000 + age * 20) * w * 5 / 8 >> 15);
        const int hy = top + h / 3 - int(age) * h / 1100;
        if (hy > 24) heart(canvas, hx, hy, 70 + int((900 - age) / 8));
      }
    }
  }

  void heart(Canvas& canvas, int cx, int cy, int zoom) {
    assets::draw_scaled(canvas, assets::BLINKENHEART_46, cx, cy, zoom, color::Pink);
  }

  void weapon(Canvas& canvas, uint32_t t, uint32_t shot, float moving) {
    const assets::Bitmap& mate = assets::MATE_200;
    const float in = ease_out(progress(t, START_MS, 500)) * (1 - ease_in(progress(t, SCORE_MS - 500, 450)));
    if (in <= 0) return;
    const uint32_t since = t - shot;
    const int kick = since < 260 ? int(26 * (1 - progress(since, 0, 260))) : 0;
    const int bx = HAND - mate.w / 2 + int(moving * float(sin16(t * 60)) / 32768 * 14);
    const int by = VIEW - int(104 * in) + kick + int(moving * float(sin16(t * 120)) / 32768 * 5) + 5;
    // A bottle of glass, with a label, seen up to the edge of the bar.
    if (since < 130) assets::draw_scaled(canvas, assets::STAR_48, bx + mate.w / 2, by - 4, 420, color::Yellow);
    for (int r = 0; r < mate.h && by + r < VIEW; r++) {
      const uint8_t* bits = mate.bits + r * ((mate.w + 7) / 8);
      int first = -1, last = -1;
      for (int u = 0; u < mate.w; u++)
        if (bits[u >> 3] & 0x80 >> (u & 7)) last = u, first = first < 0 ? u : first;
      if (first < 0 || by + r < 0) continue;
      uint8_t* p = canvas.px + (by + r) * W + bx;
      for (int u = first - 2; u <= last + 2; u++)
        p[u] = u < first || u > last ? uint8_t(color::Dark) : bits[u >> 3] & 0x80 >> (u & 7) ? uint8_t(color::Orange) : uint8_t(color::Light);
    }
  }

  void bar(Canvas& canvas, uint32_t t, int friends) {
    canvas.rect(0, VIEW, W, H - VIEW, BAR + 1);
    canvas.rect(0, VIEW, W, 2, BAR);
    canvas.rect(0, H - 2, W, 2, BAR + 2);
    for (const int line : {132, 186}) canvas.rect(line, VIEW + 2, 2, H - VIEW - 4, BAR + 2);
    auto entry = [&](int left, int right, const char* label, const char* value) {
      canvas.text((left + right - text_width(assets::JERSEY_10, label)) / 2, VIEW + 29, assets::JERSEY_10, label, color::Light);
      const int vx = (left + right - text_width(assets::JERSEY_20, value)) / 2;
      canvas.text(vx + 2, VIEW + 2, assets::JERSEY_20, value, color::Dark);
      canvas.text(vx, VIEW, assets::JERSEY_20, value, color::Yellow);
    };
    char mate[3] = {'4', char('4' - friends), 0};
    entry(0, 66, "MATE", mate);
    entry(62, 132, "LOVE", "100%");
    const char some[4] = {char('0' + friends), '/', char('0' + TARGET_COUNT), 0};
    entry(188, 320, "FRIENDS", some);
    // The face in the middle looks around, as it must.
    const uint32_t beat = t / 700;
    static constexpr int8_t LOOKS[] = {0, 0, -100, -100, 0, 100, 100, 0};
    const int blink = t % 2900 < 120 ? 100 : 0;
    canvas.rect(134, VIEW + 2, 52, H - VIEW - 4, color::Dark);
    assets::draw(canvas, assets::BARBARA_48, 136, VIEW, LOOKS[beat & 7], 0, blink);
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette&) override {
    const uint32_t t = ctx.t_ms;
    const bool title = t < START_MS, score = t >= SCORE_MS;
    const float before_x = x, before_y = y;
    walk(t);
    float moving = 0;
    if (ctx.dt_ms && t > ctx.dt_ms) {
      const float ax = x - before_x, ay = y - before_y;
      moving = ((ax < 0 ? -ax : ax) + (ay < 0 ? -ay : ay)) * 1000 / float(ctx.dt_ms) / 1.5f;
      if (moving > 1) moving = 1;
    }
    cast();
    if (score) write_score(t - SCORE_MS);

    // The sheet with the title falls off the view, and later the view off the sheet with the score.
    const uint32_t melt = title ? (t > TITLE_MS ? t - TITLE_MS : 0) : score ? t - SCORE_MS : 0;
    bool melting = false;
    for (int c = 0; c < COLUMNS; c++) {
      const int late = int(melt) - s->melt_later[c] * 4;
      int off = late <= 0 ? 0 : late < 200 ? late * late / 700 : 57 + (late - 200) * 9 / 25;
      if (off > VIEW) off = VIEW;
      if (!title && !score) off = 0;
      s->melted[c] = int16_t(off);
      melting |= title || score;
    }
    for (int r = 0; r < VIEW; r++) {
      uint8_t* row = canvas.row(r);
      if (melting) view_row<true>(row, r, title);
      else view_row<false>(row, r, false);
    }

    int friends = 0;
    uint32_t shot = 0;
    const Target* now = nullptr;  // the last one that was fired at
    for (const Target& target : TARGETS) {
      if (t >= target.shot) now = &target, shot = target.shot;
      friends += t >= target.shot + FLY_MS;
      if (!score || t < SCORE_MS + 1100) citizen(canvas, target, t, title);
    }
    if (!title && !score) {
      if (now && t < shot + FLY_MS) {
        float depth;
        int middle;
        if (project(now->spot, depth, middle)) {
          const float k = progress(t, shot, FLY_MS);
          const float aim = float(MIDDLE) + ZOOM / depth * 0.2f;
          heart(canvas, iround(mix(HAND, float(middle), k)), iround(mix(92, aim, k) - 30 * k * (1 - k)), iround(mix(420, 150, k)));
        }
      }
      weapon(canvas, t, now ? shot : t + 1000, moving);
      if (now && t >= shot + FLY_MS && t < shot + FLY_MS + 1900) {
        canvas.text(10, 2, assets::JERSEY_20, now->message, color::Dark);
        canvas.text(8, 0, assets::JERSEY_20, now->message, color::Light);
      }
    }
    canvas.row(H - 1);
    bar(canvas, t, friends);
  }
} citizen3d;

}  // namespace

Effect& fx_citizen3d = citizen3d;
