// The fonts, wrapped text, citizens and outlines of src/assets, also with hostile input.
#include <cstring>
#include <string>
#include <vector>

#include "assets/citizens.h"
#include "assets/fonts.h"
#include "assets/logos.h"
#include "check.h"
#include "core/rng.h"

using namespace assets;

namespace {

uint8_t pixels[W * H];
Canvas canvas{pixels};

int inked() {
  int n = 0;
  for (uint8_t p : pixels) n += p != 0;
  return n;
}

const Font* const FONTS[] = {&JERSEY_10, &JERSEY_20, &JERSEY_30, &JERSEY_40, &JERSEY_60, &HACK_12, &HACK_BOLD_12};

void test_fonts() {
  for (const Font* f : FONTS) {
    for (int i = 1; i < f->count; i++) CHECK(f->glyphs[i - 1].code < f->glyphs[i].code);
    auto has = [&](uint32_t c) {
      const Glyph* g = f->find(c);
      return g && g->code == c;
    };
    for (uint32_t c = 0x20; c < 0x180; c++) CHECK(has(c) || (c >= 0x7f && c < 0xa0));
    for (const char* s = "ẞ„“”‚‘’‹›–—…•€™←↑→↓\uFFFD"; *s;) CHECK(has(utf8_next(s)));
    CHECK(text_width(*f, "a\u00ADb\u200B\uFEFF") == text_width(*f, "ab"));
    // Every glyph's bitmap is there: the address sanitizer watches the reads.
    for (int i = 0; i < f->count; i++) {
      const Glyph& g = f->glyphs[i];
      canvas.blit1(4, 4, f->bits + g.offset, g.w, g.h, 1);
    }
  }
  CHECK(JERSEY_60.find('H')->h == 60);
  CHECK(JERSEY_10.find('H')->h == 10);
}

bool only_spaces(const char* p, const char* end) {
  while (p < end) {
    const uint32_t c = utf8_next(p);
    if (c > 0x20 && c != 0x3000) return false;
  }
  return true;
}

// What every wrapping must keep to, whatever the text.
void check_wrap(const Font& f, const std::string& text, int width, int max_lines) {
  std::vector<TextLine> lines(size_t(max_lines) + 1);
  lines[size_t(max_lines)].text = "guard";
  const int n = wrap_text(f, text.c_str(), width, lines.data(), max_lines);
  CHECK(n >= 0 && n <= max_lines);
  CHECK(!strcmp(lines[size_t(max_lines)].text, "guard"));
  const char* at = text.c_str();
  const char* end = at + strlen(at);
  for (int i = 0; i < n; i++) {
    const TextLine& l = lines[size_t(i)];
    CHECK(l.text >= at && l.text + l.bytes <= end);
    // Nothing but spaces is lost between lines.
    CHECK(only_spaces(at, l.text));
    at = l.text + l.bytes;
    // A line is too wide only when a single character is.
    if (width >= 72 * 2) CHECK(l.width <= width);
    CHECK((l.tail == TextLine::Ellipsis) <= (i == n - 1));
    draw_text(canvas, f, 0, 0, l, 1);
  }
  if (n && lines[size_t(n - 1)].tail == TextLine::Ellipsis) return;
  CHECK(only_spaces(at, end));  // without an ellipsis, all of it is there
}

std::string wrapped(const Font& f, const char* text, int width, int max_lines) {
  TextLine lines[8];
  const int n = wrap_text(f, text, width, lines, max_lines);
  std::string s;
  for (int i = 0; i < n; i++) {
    if (i) s += '|';
    s.append(lines[i].text, lines[i].bytes);
    if (lines[i].tail == TextLine::Hyphen) s += '-';
    if (lines[i].tail == TextLine::Ellipsis) s += "...";
  }
  return s;
}

void test_wrap() {
  const Font& f = HACK_12;  // 7 pixels for each character
  CHECK(wrapped(f, "", 100, 3) == "");
  CHECK(wrapped(f, "  \n ", 100, 3) == "");
  CHECK(wrapped(f, "one two three", 70, 3) == "one two|three");
  CHECK(wrapped(f, "one\ntwo", 200, 3) == "one|two");
  CHECK(wrapped(f, "one two three four", 70, 1) == "one two...");
  CHECK(wrapped(f, "well-known things", 100, 3) == "well-known|things");
  CHECK(wrapped(f, "a well-known", 50, 3) == "a well-|known");
  CHECK(wrapped(f, "Datenschutzgrundverordnung", 130, 3) == "Datenschutzgrund-|verordnung");
  CHECK(wrapped(f, "Datenschutzgrundverordnung", 140, 3) == "Datenschutzgrundver-|ordnung");
  CHECK(wrapped(f, "Zeit\u00ADzeichen\u00ADgeber", 100, 3) == "Zeit\u00ADzeichen-|\u00ADgeber");
  CHECK(wrapped(f, "0123456789abcdef", 70, 3) == "0123456789|abcdef" || wrapped(f, "0123456789abcdef", 70, 3) == "012345678|9abcdef");

  // Random mixtures of words, bad UTF-8 and odd characters.
  const char* const parts[] = {" ", " ", "a", "ein", "Überwachung", "schutz", "-", "/", "...", "\n", "\xff", "\xe2\x80", "\xf0\x9f\x98\x80",
                               "\u00AD", "\u200B", "\u2026", "W", "ß", "\t", "\x01", "http://", "\u3000", "\u4e2d", "\xc0\x80"};
  Rng rng(40);
  for (int i = 0; i < 4000; i++) {
    std::string text;
    for (int k = int(rng.below(30)); k > 0; k--) text += parts[rng.below(sizeof parts / sizeof *parts)];
    check_wrap(*FONTS[rng.below(7)], text, int(rng.below(330)), 1 + int(rng.below(6)));
  }
  check_wrap(f, std::string(100000, 'x'), 300, 8);
  check_wrap(f, std::string(100000, ' '), 300, 8);
}

void test_citizens() {
  for (const Citizen* c : {&ADAM_200, &BARBARA_96, &BIP_48, &BEP_200, &MONA_96, &BLAHAJ_48, &LUCKY_CAT_200, &BIG_CAT_96}) {
    CHECK(c->eye_count >= 1);
    for (int look = -200; look <= 200; look += 50)
      for (int lid = -50; lid <= 150; lid += 50) {
        draw(canvas, *c, 60, 20, look, -look, lid);
        draw(canvas, *c, look * 2, look, look, look, lid);  // over every edge
      }
    // Closing the eyes changes the picture, and only where the eyes are.
    canvas.fill(0);
    draw(canvas, *c, 60, 20);
    const std::vector<uint8_t> open(pixels, pixels + W * H);
    draw(canvas, *c, 60, 20, 0, 0, 100);
    int changed = 0;
    for (int i = 0; i < W * H; i++) changed += pixels[i] != open[size_t(i)];
    CHECK(changed > 2 && changed < W * H / 8);
  }
}

void test_pictures() {
  uint8_t pink[16];
  memset(pink, color::Pink, sizeof pink);
  canvas.fill(0);
  draw(canvas, BEP_96.body, 10, 10, pink);
  const int whole = inked();
  for (uint8_t p : pixels) CHECK(p == 0 || p == color::Pink);
  canvas.fill(0);
  draw_scaled(canvas, BEP_96.body, 160, 120, 512, pink);
  CHECK(inked() == whole * 4);
  for (int scale : {-1, 0, 1, 3, 255, 256, 1000, 20000}) {
    draw_scaled(canvas, LOGO_200, 160, 120, scale, 1);
    draw_scaled(canvas, BEP_96.body, -50, 300, scale);
  }
  // The faces make up the cube.
  canvas.fill(0);
  draw(canvas, LOGO_200, 0, 0, 1);
  const int cube = inked();
  canvas.fill(0);
  for (const Piece* p : {&LOGO_200_TOP, &LOGO_200_LEFT, &LOGO_200_RIGHT}) draw(canvas, p->bitmap, p->x, p->y, 1);
  CHECK(inked() == cube);
}

void test_outlines() {
  const Point square[] = {{-160, -160}, {160, -160}, {160, 160}, {-160, 160}};
  const Stroke strokes[] = {{0, 4, 80, true}};
  const Outline outline{square, strokes, 4, 1, 20, 20, 80};
  canvas.fill(0);
  draw(canvas, outline, 100, 100, 256, 1);
  CHECK(inked() == 80);
  canvas.fill(0);
  draw(canvas, outline, 100, 100, 256, 1, 0, 40);
  CHECK(inked() == 41);
  canvas.fill(0);
  draw(canvas, outline, 100, 100, 256, 1, 10, 10);
  CHECK(inked() <= 1);
  draw(canvas, outline, 0, 0, 1 << 20, 1, 0, UINT32_MAX, 3);  // far beyond the screen, and still quick
  Rng rng(3);
  for (int i = 0; i < 20000; i++) {
    auto far = [&] { return int(rng.below(2000000)) - 1000000; };
    draw_line(canvas, far(), far(), far(), far(), 1, 1 + int(rng.below(4)));
  }
}

}  // namespace

int main() {
  test_fonts();
  test_wrap();
  test_citizens();
  test_pictures();
  test_outlines();
  return check_result();
}
