// Draws the contact sheets of src/assets with the code that effects use, on the device's screen
// size and colors. tools/assets/build.py --sheets runs it: sheets <folder> writes PPM files.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "assets/citizens.h"
#include "assets/fonts.h"
#include "assets/logos.h"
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

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 1;
  folder = argv[1];
  fonts();
  logos();
  citizens();
}
