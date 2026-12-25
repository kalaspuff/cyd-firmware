// The 40C3 logo, flat as in the style guide: the cube slams together from its three faces, its eye
// opens and looks around, and "MODEL_CITIZENS" types itself. New colors spread from the eye.
//
// A picture is drawn in one set of eight colors. Where a new page of colors has reached, a second
// set shows instead, so a page turns by setting one bit in the pixels of a growing circle.
#include <cmath>
#include <cstring>

#include "assets/logos.h"
#include "core/effect.h"
#include "core/sine.h"
#include "effects/ease.h"

namespace {

enum Ink : uint8_t { Paper = 16, Top, Left, Right, Text, Deco, NEXT = 8 };

struct Page {
  uint32_t at;  // when it starts to spread
  uint32_t colors[6];
};
constexpr uint32_t rgb(int c) { return FIXED_RGB[c]; }
constexpr uint32_t DARK = rgb(color::Dark), LIGHT = rgb(color::Light);
constexpr Page PAGES[] = {
    {0, {DARK, LIGHT, LIGHT, LIGHT, LIGHT, rgb(color::Green)}},
    {3000, {rgb(color::Pink), LIGHT, LIGHT, LIGHT, LIGHT, DARK}},
    {7000, {rgb(color::Green), DARK, DARK, DARK, DARK, LIGHT}},
    {8800, {rgb(color::Yellow), DARK, DARK, DARK, DARK, rgb(color::Pink)}},
    {10600, {rgb(color::Teal), LIGHT, LIGHT, LIGHT, LIGHT, DARK}},
    {12400, {DARK, rgb(color::Pink), rgb(color::Green), rgb(color::Teal), LIGHT, rgb(color::Yellow)}},
};
constexpr int PAGE_COUNT = sizeof PAGES / sizeof PAGES[0];
constexpr uint32_t SPREAD_MS = 520;

// When each face lands, and the color it comes in.
constexpr uint32_t FLIGHT_MS = 380;
constexpr uint32_t LANDS[3] = {380, 640, 900};
constexpr uint8_t COMES_IN[3] = {color::Pink, color::Green, color::Teal};
constexpr uint32_t OPENS = 1150, MOVES = 3750, MOVE_MS = 650, TYPES = 4500, LETTER_MS = 95;

// The logo's measures at 200 px: the eye's middle is this far above the cube's, and so on.
constexpr float EYE_UP = 38.5f, IRIS = 23, EYE_HALF_W = 76, EYE_HALF_H = 43.5f;
// The logo with its text, in the middle of the screen. Its cube is 120 px wide.
constexpr int LOCKUP_X = 8, LOCKUP_Y = 41, CUBE_W = 120;
constexpr float SMALL = 0.789f;

constexpr int LETTERS = 14;
constexpr int16_t LETTER_X[LETTERS][2] = {{142, 159}, {164, 181}, {186, 202}, {208, 223}, {229, 244}, {249, 265}, {143, 158},
                                          {164, 178}, {183, 200}, {205, 219}, {225, 241}, {247, 262}, {267, 283}, {289, 304}};
constexpr int LINE_Y[2] = {60, 101}, LETTER_H = 30;
constexpr int FIRST_LINE = 6;

// Where it looks, from -100 to 100, from a time on.
struct Look {
  uint16_t at;
  int8_t x, y;
};
constexpr Look LOOKS[] = {{0, 0, 0},       {1450, -100, 0},   {2000, 100, 0},   {2600, 0, 0},   {4400, 100, 0},
                          {5150, 90, 50},  {6200, 0, 0},      {7700, -90, 20},  {8450, 0, 0},   {9450, 100, 20},
                          {10250, 0, 0},   {11250, -70, -50}, {11750, 70, -50}, {12250, 0, 0}};
constexpr uint16_t BLINKS[] = {1900, 2750, 3650, 6150, 6750, 8400, 10200, 12150, 13600, 13850};

struct Logo final : Effect {
  const char* name() const override { return "logo"; }
  uint32_t duration_ms() const override { return 14800; }
  void start(FrameCtx&, Canvas&, Palette&) override {}

  static float blink(uint32_t t) {  // 0 open to 1 closed
    float lid = 1 - ease_both(progress(t, OPENS, 260));
    for (const uint32_t at : BLINKS)
      if (t > at && t < at + 240) lid = t < at + 90 ? float(t - at) / 90 : 1 - float(t - at - 90) / 150;
    return lid;
  }

  static void look(uint32_t t, float& x, float& y) {
    x = y = 0;
    for (const Look& l : LOOKS) {
      const float k = ease_out(progress(t, l.at, 220));
      x = mix(x, float(l.x) / 100, k), y = mix(y, float(l.y) / 100, k);
    }
  }

  // The eye, in the top face: its iris is a hole that moves, and its lid comes down from the
  // upper edges of the face.
  static void draw_eye(Canvas& canvas, float cx, float cy, float scale, float lid, float look_x, float look_y) {
    const float half_w = EYE_HALF_W * scale, half_h = EYE_HALF_H * scale, r = IRIS * scale;
    canvas.disc(iround(cx - 0.5f), iround(cy - 0.5f), iround(r) + 1, Top);
    const float ix = cx + look_x * 26 * scale, iy = cy + look_y * 9 * scale;
    const float bow = half_h * (lid * 1.5f - 1);  // the lid's height over the middle, down is positive
    const int lash = lid > 0.05f ? iround(5 * scale) : 0;
    const int reach = int(half_w - 9 * scale);
    for (int dx = -reach; dx <= reach; dx++) {
      const int x = int(floorf(cx)) + dx;
      const float along = 1 - fabsf(float(dx)) / half_w;
      const float lid_y = cy + bow * along;
      const float across = float(x) + 0.5f - ix;
      if (across > -r && across < r) {
        const float half = sqrtf(r * r - across * across);
        // It stays inside the face, which it leaves a rim of.
        const float rim = half_h * along - 6 * scale;
        const int y0 = iround(fmaxf(fmaxf(iy - half, cy - rim), lid > 0 ? lid_y : 0)), y1 = iround(fminf(iy + half, cy + rim));
        if (y1 > y0) canvas.vline(x, y0, y1 - y0, Paper);
      }
      if (lash) canvas.vline(x, iround(lid_y), lash, Paper);
    }
  }

  static void draw_faces(Canvas& canvas, uint32_t t, float cx, float cy, float scale) {
    static constexpr const assets::Piece* PIECES[3] = {&assets::LOGO_200_TOP, &assets::LOGO_200_LEFT, &assets::LOGO_200_RIGHT};
    static constexpr float FROM[3][2] = {{0, -190}, {-250, 144}, {250, 144}};
    for (int i = 0; i < 3; i++) {
      const float away = 1 - ease_in(progress(t, LANDS[i] - FLIGHT_MS, FLIGHT_MS));
      const assets::Piece& p = *PIECES[i];
      const float x = cx + away * FROM[i][0], y = cy + away * FROM[i][1];
      if (scale == 1) {
        assets::draw(canvas, p.bitmap, iround(x) - 76 + p.x, iround(y) - 100 + p.y, uint8_t(Top + i));
      } else {
        assets::draw_scaled(canvas, p.bitmap, iround(x + float(p.x + p.bitmap.w / 2 - 76) * scale),
                            iround(y + float(p.y + p.bitmap.h / 2 - 100) * scale), iround(scale * 256), uint8_t(Top + i));
      }
    }
  }

  // The cube of the logo with text, in which the faces are not apart: the gap below the top face
  // says which is which.
  static void draw_small_cube(Canvas& canvas, int x0, int y0) {
    const assets::Bitmap& b = assets::LOGO_TEXT_304;
    const int stride = (b.w + 7) / 8;
    for (int y = 0; y < b.h; y++) {
      const uint8_t* bits = b.bits + y * stride;
      uint8_t* row = canvas.px + (y0 + y) * W + x0;
      const int half = y < 54 ? CUBE_W : (89 - y) * 60 / 35;  // of the top face
      for (int x = 0; x < CUBE_W; x++) {
        if (!(bits[x >> 3] & 0x80 >> (x & 7))) continue;
        const int dx = x - CUBE_W / 2;
        row[x] = dx < half && -dx < half ? Top : dx < 0 ? Left : Right;
      }
    }
  }

  static void draw_letter(Canvas& canvas, int i, int lift) {
    const assets::Bitmap& b = assets::LOGO_TEXT_304;
    const int stride = (b.w + 7) / 8, top = LINE_Y[i >= FIRST_LINE] - 5;
    for (int y = top; y < top + LETTER_H + 5; y++) {
      uint8_t* row = canvas.px + (LOCKUP_Y + y - lift) * W + LOCKUP_X;
      for (int x = LETTER_X[i][0]; x < LETTER_X[i][1]; x++)
        if (b.bits[y * stride + (x >> 3)] & 0x80 >> (x & 7)) row[x] = Text;
    }
  }

  // Around the logo, as on the cover of the style guide: a strip that fills up, and a ruler.
  static void draw_deco(Canvas& canvas, uint32_t t, int typed) {
    const int w = iround(ease_both(progress(t, MOVES, 900)) * 304);
    if (!w) return;
    constexpr int CELL = 304 / LETTERS;
    const int strip = CELL * LETTERS;
    canvas.rect(LOCKUP_X, 12, w < strip ? w : strip, 2, Deco);
    canvas.rect(LOCKUP_X, 28, w < strip ? w : strip, 2, Deco);
    for (int i = 0; i <= LETTERS; i++)
      if (i * CELL <= w) canvas.rect(LOCKUP_X + i * CELL, 12, 2, 18, Deco);
    for (int i = 0; i < typed; i++) canvas.rect(LOCKUP_X + i * CELL + 4, 16, CELL - 6, 10, Deco);
    canvas.rect(LOCKUP_X + 304 - w, 226, w, 2, Deco);
    for (int i = 0; i <= 8; i++)
      if (i * 37 <= w) canvas.rect(LOCKUP_X + 302 - i * 37 - (i == 8 ? 6 : 0), i & 1 ? 220 : 212, 2, i & 1 ? 6 : 14, Deco);
  }

  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    const uint32_t t = ctx.t_ms;

    int page = 0;
    while (page + 1 < PAGE_COUNT && t >= PAGES[page + 1].at) page++;
    const float spread = page ? progress(t, PAGES[page].at, SPREAD_MS) : 1;
    const Page &now = PAGES[spread < 1 ? page - 1 : page], &next = PAGES[page];
    for (int i = 0; i < 6; i++) pal.set(Paper + i, now.colors[i]), pal.set(Paper + NEXT + i, next.colors[i]);
    // The faces come in colors, and turn light one after the other once the cube is whole.
    for (int i = 0; i < 3; i++) {
      const int k = iround(progress(t, LANDS[2] + 60 + uint32_t(i) * 70, 180) * 256);
      if (k < 256) pal.set(Top + i, mix_rgb(FIXED_RGB[COMES_IN[i]], now.colors[1 + i], k));
    }

    // Each face that lands shakes the cube, less and less.
    float shake_x = 0, shake_y = 0;
    for (int i = 0; i < 3; i++) {
      if (t < LANDS[i] || t > LANDS[i] + 200) continue;
      const float left = 1 - float(t - LANDS[i]) / 200, swing = cosf(float(t - LANDS[i]) * 0.055f) * left * 8;
      shake_x -= i == 0 ? 0 : i == 1 ? -swing : swing;
      shake_y += i == 0 ? swing : -swing / 2;
    }
    const float move = ease_both(progress(t, MOVES, MOVE_MS));
    const float scale = mix(1, SMALL, move);
    const float cx = mix(W / 2, LOCKUP_X + CUBE_W / 2, move) + shake_x;
    // The cube jumps when the colors change.
    float jump = 0;
    if (page > 1 && t < PAGES[page].at + 400) jump = 14 * sinf(float(t - PAGES[page].at) / 400 * 3.14159f);
    const float cy = mix(H / 2, LOCKUP_Y + 78.5f, move) + shake_y - jump;

    canvas.fill(Paper);
    int typed = t < TYPES ? 0 : int((t - TYPES) / LETTER_MS) + 1;
    if (typed > LETTERS) typed = LETTERS;
    draw_deco(canvas, t, typed);

    float look_x, look_y;
    look(t, look_x, look_y);
    if (move < 1) {
      draw_faces(canvas, t, cx, cy, scale);
      if (t >= LANDS[0]) draw_eye(canvas, cx, cy - EYE_UP * scale, scale, blink(t), look_x, look_y);
      else if (t > LANDS[0] - FLIGHT_MS)
        draw_eye(canvas, cx, cy - 190 * (1 - ease_in(progress(t, LANDS[0] - FLIGHT_MS, FLIGHT_MS))) - EYE_UP, 1, 1, 0, 0);
    } else {
      draw_small_cube(canvas, LOCKUP_X, LOCKUP_Y - iround(jump));
      draw_eye(canvas, float(LOCKUP_X) + 60, float(LOCKUP_Y - iround(jump)) + 48.7f, SMALL, blink(t), look_x, look_y);
    }

    for (int i = 0; i < typed; i++) {
      int lift = 0;
      const uint32_t wave = PAGES[page].at + 160 + uint32_t(i % FIRST_LINE + i / FIRST_LINE) * 45;
      if (page > 1 && t > wave && t < wave + 260) lift = iround(10 * sinf(float(t - wave) / 260 * 3.14159f));
      draw_letter(canvas, i, lift);
    }
    if (t >= MOVES + MOVE_MS && (typed < LETTERS || t % 800 < 400) && t < PAGES[2].at) {
      const bool second = typed >= FIRST_LINE;
      const int column = second ? typed - FIRST_LINE : typed;
      const int x = LOCKUP_X + (column < 8 ? 142 + column * 21 : 0);
      if (column < 8) canvas.rect(x, LOCKUP_Y + LINE_Y[second], 15, 24, Deco);
    }

    if (spread < 1) {
      // The new page: a circle around the eye, whose pixels all get the bit of the other colors.
      const float ex = cx, ey = cy - EYE_UP * scale;
      const float r = ease_in(spread) * 60 + spread * spread * 290;
      const int top = iround(fmaxf(ey - r, 0)), bottom = iround(fminf(ey + r, H));
      for (int y = top; y < bottom; y++) {
        const float dy = float(y) + 0.5f - ey, half = sqrtf(fmaxf(r * r - dy * dy, 0));
        const int x0 = iround(fmaxf(ex - half, 0)), x1 = iround(fminf(ex + half, W));
        uint8_t* row = canvas.px + y * W;
        for (int x = x0; x < x1; x++) row[x] |= NEXT;
      }
    }
  }
} logo;

}  // namespace

Effect& fx_logo = logo;
