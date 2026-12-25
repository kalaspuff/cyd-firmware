// Draws the contact sheets of src/assets with the code that effects use, on the device's screen
// size and colors. tools/assets/build.py --sheets runs it: sheets <folder> writes PPM files.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "assets/citizens.h"
#include "assets/cyber.h"
#include "assets/fonts.h"
#include "assets/icons.h"
#include "assets/logos.h"
#include "assets/outlines.h"
#include "assets/tiles.h"
#include "core/canvas.h"
#include "core/palette.h"

using namespace assets;

namespace {

uint8_t pixels[W * H];
Canvas screen{pixels};
std::string folder;

// Puts screens side by side, each enlarged `zoom` times.
struct Sheet {
  int columns, rows, zoom, next = 0;
  std::vector<uint8_t> rgb;
  static constexpr int GAP = 4;

  Sheet(int c, int r, int z = 1) : columns(c), rows(r), zoom(z), rgb(size_t(width()) * height() * 3, 60) {}
  int width() const { return columns * (W * zoom + GAP) - GAP; }
  int height() const { return rows * (H * zoom + GAP) - GAP; }

  void add() {
    const int left = next % columns * (W * zoom + GAP), top = next / columns * (H * zoom + GAP);
    next++;
    for (int y = 0; y < H * zoom; y++)
      for (int x = 0; x < W * zoom; x++) {
        const int p = pixels[y / zoom * W + x / zoom];
        const uint32_t c = p < 16 ? FIXED_RGB[p] : mix_rgb(FIXED_RGB[0], FIXED_RGB[color::Green], (p - 16) * 256 / 15);
        uint8_t* out = &rgb[(size_t(top + y) * width() + left + x) * 3];
        out[0] = uint8_t(c >> 16), out[1] = uint8_t(c >> 8), out[2] = uint8_t(c);
      }
    screen.fill(0);
  }
  void write(const char* name) const {
    FILE* f = fopen((folder + "/" + name + ".ppm").c_str(), "wb");
    if (!f) exit(1);
    fprintf(f, "P6 %d %d 255\n", width(), height());
    fwrite(rgb.data(), 1, rgb.size(), f);
    fclose(f);
  }
};

void every_glyph(Sheet& sheet, const Font& font) {
  int x = 2, y = 2;
  for (int i = 0; i < font.count; i++) {
    const Glyph& g = font.glyphs[i];
    if (!g.w) continue;
    if (x + g.advance > W - 2) x = 2, y += font.line_height + 4;
    if (y + font.line_height > H) sheet.add(), y = 2;
    screen.blit1(x + g.dx, y + g.dy, font.bits + g.offset, g.w, g.h, 1);
    x += g.advance + 3;
  }
  sheet.add();
}

void paragraph(const Font& font, int& y, int width, int lines, const char* text, uint8_t c) {
  TextLine line[12];
  const int n = wrap_text(font, text, width, line, lines);
  for (int i = 0; i < n; i++, y += font.line_height) draw_text(screen, font, 4, y, line[i], c);
  screen.vline(4 + width, y - n * font.line_height, n * font.line_height, color::Brown);
  y += 6;
}

void fonts() {
  Sheet all(3, 1, 2);
  every_glyph(all, JERSEY_10);
  every_glyph(all, HACK_12);
  every_glyph(all, HACK_BOLD_12);
  all.write("fonts-glyphs");

  Sheet use(3, 2, 2);
  int y = 0;
  for (const Font* f : {&JERSEY_10, &JERSEY_20, &JERSEY_30, &JERSEY_40, &JERSEY_60}) {
    screen.text(4, y, *f, "Größe 40C3 äÖü", color::Green);
    y += f->line_height;
  }
  use.add();
  y = 0;
  paragraph(JERSEY_20, y, 300, 3, "Donaudampfschifffahrtsgesellschaft: ein Überwachungsgesamtrechnungsprojekt für alle", 1);
  paragraph(JERSEY_30, y, 240, 3, "Künstliche Intelligenz und Vorratsdatenspeicherung – „Déjà-vu“ im Bundestag", color::Yellow);
  use.add();
  y = 0;
  paragraph(HACK_12, y, 280, 5,
            "The quick brown fox → jumps over the lazy dog. Zwölf Boxkämpfer jagen Viktor quer über den großen Sylter "
            "Deich; “quoted”, ‘single’, „deutsch“ – and an em dash — 5 € • done…",
            1);
  paragraph(HACK_BOLD_12, y, 280, 5,
            "The quick brown fox → jumps over the lazy dog. Zwölf Boxkämpfer jagen Viktor quer über den großen Sylter "
            "Deich; ÄÖÜ äöü ßẞ ŠšŽž Łódź",
            color::Green);
  paragraph(HACK_12, y, 130, 3, "Donaudampfschifffahrtsgesellschaft und Grundrechtseingriffe", 1);
  use.add();
  y = 0;
  paragraph(JERSEY_40, y, 312, 4, "Demoscene on a CYD: pixels, plasma & rotozoomers", color::Pink);
  use.add();
  y = 0;
  for (int w : {40, 90, 140, 190})
    paragraph(HACK_12, y, w, 3, "Datenschutzgrundverordnung https://events.ccc.de/congress/2026", 1);
  use.add();
  y = 0;
  for (int w : {60, 120, 180, 250})
    paragraph(JERSEY_10, y, w, 3, "Selbstbestimmungsgesetz, Plattformregulierung und Verbraucherschutzorganisationen", 1);
  use.add();
  use.write("fonts");
}

void logos() {
  Sheet s(2, 2, 2);
  draw(screen, LOGO_200, 4, 20, 1);
  draw(screen, LOGO_96, 170, 20, color::Green);
  draw(screen, LOGO_48, 256, 20, color::Pink);
  draw(screen, LOGO_24, 294, 20, color::Yellow);
  int i = 0;
  for (const Piece* p : {&LOGO_96_TOP, &LOGO_96_LEFT, &LOGO_96_RIGHT})
    draw(screen, p->bitmap, 180 + p->x + (i == 1 ? -8 : i == 2 ? 8 : 0), 130 + p->y + (i ? 5 : -5), uint8_t(color::Green + i++));
  s.add();
  draw(screen, LOGO_TEXT_304, 8, 40, 1);
  s.add();
  draw(screen, LOGO_TEXT_200, 8, 10, color::Orange);
  i = 0;
  for (const Piece* p : {&LOGO_200_TOP, &LOGO_200_LEFT, &LOGO_200_RIGHT}) draw(screen, p->bitmap, 160 + p->x, 40 + p->y, uint8_t(color::Teal + i++));
  s.add();
  for (int k = 0; k < 8; k++) draw_scaled(screen, LOGO_200, 30 + k * 38, 120 + (k & 1) * 40, 20 + k * 20, uint8_t(2 + k));
  s.add();
  s.write("logos");
}

struct Sizes {
  const Citizen *big, *middle, *small;
};
const Sizes ALL[] = {
    {&ADAM_200, &ADAM_96, &ADAM_48},          {&BARBARA_200, &BARBARA_96, &BARBARA_48},
    {&BIP_200, &BIP_96, &BIP_48},             {&BEP_200, &BEP_96, &BEP_48},
    {&MONA_200, &MONA_96, &MONA_48},          {&BLAHAJ_200, &BLAHAJ_96, &BLAHAJ_48},
    {&LUCKY_CAT_200, &LUCKY_CAT_96, &LUCKY_CAT_48}, {&BIG_CAT_200, &BIG_CAT_96, &BIG_CAT_48},
};

void citizens() {
  Sheet s(3, 3, 2), eyes(3, 3, 2);
  for (const Sizes& c : ALL) {
    draw(screen, *c.big, 4, 20);
    draw(screen, *c.middle, 212, 20);
    draw(screen, *c.small, 212, 150);
    screen.text(212, 205, HACK_12, c.big->name, 1);
    s.add();
    // Looking left, right, up and down, half and fully closed.
    const int looks[6][3] = {{-100, 0, 0}, {100, 0, 0}, {0, -100, 0}, {100, 100, 0}, {0, 0, 50}, {0, 0, 100}};
    for (int i = 0; i < 6; i++) draw(screen, *c.middle, 4 + i % 3 * 105, 10 + i / 3 * 115, looks[i][0], looks[i][1], looks[i][2]);
    eyes.add();
  }
  s.write("citizens");
  eyes.write("citizens-eyes");
  Sheet small(2, 1, 3);
  int n = 0;
  for (const Sizes& c : ALL) {
    draw(screen, *c.small, 4 + n % 4 * 56, 4 + n / 4 * 56);
    draw(screen, *c.small, 4 + n % 4 * 56, 120 + n / 4 * 56, 0, 0, 100);
    if (n++ == 7) small.add();
  }
  draw(screen, LOGO_24, 4, 4, 1);
  draw(screen, LOGO_48, 40, 4, 1);
  draw(screen, LOGO_96, 100, 4, 1);
  draw(screen, LOGO_TEXT_200, 4, 110, 1);
  small.add();
  small.write("small-enlarged");
}

void icons() {
  Sheet s(3, 3, 2);
  draw(screen, ROCKET_200, 4, 20);
  draw(screen, ROCKET_96, 160, 20);
  draw(screen, ROCKET_48, 240, 20);
  draw(screen, ROCKET_BADGE_96, 160, 130);
  draw(screen, ROCKET_BADGE_48, 264, 130);
  s.add();
  draw(screen, CHAOSKNOTEN_200, 4, 20, color::Green);
  draw(screen, CHAOSKNOTEN_96, 210, 20, color::Pink);
  draw(screen, CHAOSKNOTEN_48, 210, 130, 1);
  draw(screen, SWIRL_48, 264, 180, 1);
  s.add();
  draw(screen, BLINKENHEART_168, 4, 4, color::Coral);
  draw(screen, BLINKENHEART_84, 200, 4, color::Green);
  draw(screen, BLINKENHEART_46, 200, 100, color::Pink);
  draw(screen, BLINKENROCKET_96, 200, 144, 1);
  draw(screen, BLINKENROCKET_48, 264, 144, color::Yellow);
  draw(screen, TICKS_96, 296, 100, color::Green);
  draw(screen, ARROW_48, 4, 190, color::Green);
  draw(screen, ARROW_24, 60, 190, color::Green);
  s.add();
  draw(screen, PHONE_132, 4, 4, color::Green);
  draw(screen, PHONE_66, 4, 150, 1);
  draw(screen, PHONE_44, 130, 150, color::Yellow);
  draw(screen, PHONE_22, 230, 150, 1);
  draw(screen, STAR_48, 260, 4, color::Yellow);
  draw(screen, STAR_24, 260, 70, 1);
  s.add();
  draw(screen, KEYBOARD_240, 4, 4, 1);
  draw(screen, KEYBOARD_120, 4, 120, color::Green);
  draw(screen, KEY_128, 140, 120, color::Green);
  draw(screen, KEY_64, 140, 190, 1);
  draw(screen, KEY_32, 230, 190, color::Yellow);
  s.add();
  draw(screen, MATE_200, 4, 20, 1);
  draw(screen, MATE_96, 80, 20, color::Yellow);
  draw(screen, MATE_64, 130, 20, color::Orange);
  draw(screen, LOCK_96, 170, 20, color::Green);
  draw(screen, LOCK_48, 260, 20, 1);
  draw(screen, LOCK_24, 260, 90, color::Yellow);
  draw(screen, BITSPIDER_96, 170, 130, 1);
  draw(screen, BITSPIDER_48, 220, 130, color::Green);
  s.add();
  draw(screen, TROJAN_240, 4, 4, color::Green);
  draw(screen, TROJAN_120, 4, 120, 1);
  draw(screen, TROJAN_60, 140, 120, color::Pink);
  s.add();
  draw(screen, HELLO_128, 4, 4);
  draw(screen, HELLO_64, 140, 4);
  draw(screen, CAT_64, 220, 4);
  draw(screen, SMILEY_48, 4, 100);
  draw(screen, TV_64, 70, 100);
  draw(screen, USB_48, 150, 100);
  draw(screen, CHAOSPOST_128, 4, 160);
  draw(screen, CHAOSPOST_64, 150, 170);
  s.add();
  s.write("icons");
}

void outlines() {
  Sheet s(3, 3, 2);
  // Each stroke in another color, so that wrong joins and gaps show.
  auto strokes = [](const Outline& o, int cx, int cy, int scale, int pen) {
    uint32_t at = 0;
    for (int i = 0; i < o.stroke_count; i++) {
      draw(screen, o, cx, cy, scale, uint8_t(1 + i % 10), at, at + o.strokes[i].length, pen);
      at += o.strokes[i].length;
    }
  };
  strokes(OUTLINE_LOGO, 80, 120, 256, 1);
  draw(screen, OUTLINE_LOGO, 235, 120, 200, color::Green, 0, OUTLINE_LOGO.length / 2, 3);
  s.add();
  strokes(OUTLINE_ROCKET, 80, 120, 256, 1);
  draw(screen, OUTLINE_ROCKET_HULL, 235, 120, 256, 1, 0, UINT32_MAX, 2);
  draw(screen, OUTLINE_ROCKET_FLAME, 235, 120, 256, color::Orange, 0, UINT32_MAX, 2);
  s.add();
  strokes(OUTLINE_CHAOSKNOTEN, 100, 120, 256, 1);
  draw(screen, OUTLINE_CHAOSKNOTEN, 260, 120, 140, color::Green, 0, UINT32_MAX, 4);
  s.add();
  for (const Outline* o : {&OUTLINE_PATTERN_0, &OUTLINE_PATTERN_1, &OUTLINE_PATTERN_2, &OUTLINE_PATTERN_3}) {
    strokes(*o, 160, 60, 256, 1);
    draw(screen, *o, 160, 180, 256, color::Green, 0, o->length * 2 / 3, 2);
    s.add();
  }
  int x = 50;
  for (const Outline* o : {&OUTLINE_FLAT_TOP, &OUTLINE_FLAT_LEFT, &OUTLINE_FLAT_RIGHT}) {
    strokes(*o, x, 60, 256, 1);
    screen.frame(x - 32, 28, 65, 65, color::Brown);
    x += 100;
  }
  x = 60;
  for (const Outline* o : {&OUTLINE_LOGO_TOP, &OUTLINE_LOGO_LEFT, &OUTLINE_LOGO_RIGHT}) {
    draw(screen, *o, x, 170, 128, color::Green);
    x += 90;
  }
  s.add();
  s.write("outlines");
  Sheet big(2, 2, 3);
  int i = 0;
  for (const Outline* o : {&OUTLINE_PATTERN_0, &OUTLINE_PATTERN_1, &OUTLINE_PATTERN_2, &OUTLINE_PATTERN_3}) {
    strokes(*o, i & 1 ? 0 : 320, 120, 512, 1);
    i++;
    big.add();
  }
  big.write("outlines-enlarged");
}

void tiles() {
  Sheet s(4, 2, 2);
  auto fill = [](const Tile& t, int x0, int y0, int w, int h) {
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) screen.pixel(x0 + x, y0 + y, uint8_t(16 + t.at(x, y)));
  };
  for (const Tile* t : {&TILE_PATTERN_0, &TILE_PATTERN_1, &TILE_PATTERN_2, &TILE_PATTERN_3}) {
    fill(*t, 0, 0, W, H);
    s.add();
  }
  int i = 0;
  for (const Tile* t : {&TILE_SQUARES, &TILE_STARS, &TILE_CROSSES, &TILE_DIAMONDS, &TILE_LOGO, &TILE_CHAOSKNOTEN, &TILE_CAT, &TILE_SWIRL,
                        &TILE_HEART, &TILE_BARBARA}) {
    fill(*t, i % 2 * 162, i % 4 / 2 * 122, 158, 118);
    if (++i % 4 == 0) s.add();
  }
  i = 0;
  for (const Tile* t : {&FACE_TOP, &FACE_LEFT, &FACE_RIGHT}) fill(*t, 10 + i++ * 80, 150, 64, 64);
  s.add();
  // A rotozoomer.
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) screen.pixel(x, y, uint8_t(16 + TILE_PATTERN_1.at((x * 200 + y * 90) >> 9, (y * 200 - x * 90) >> 9)));
  s.add();
  s.write("tiles");
}

void cyber() {
  Sheet s(1, 1, 3);
  screen.fill(color::Yellow);
  for (int y : {4, 84, 164}) draw(screen, CYBER_304, 8, y, color::Black);
  s.add();
  s.write("cyber");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 1;
  folder = argv[1];
  fonts();
  logos();
  citizens();
  icons();
  outlines();
  tiles();
  cyber();
}
