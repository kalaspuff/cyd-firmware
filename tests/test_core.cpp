#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "check.h"
#include "core/arena.h"
#include "core/canvas.h"
#include "core/palette.h"
#include "core/rng.h"
#include "core/sine.h"

namespace {

std::vector<uint8_t> pixels(size_t(W) * H);  // on the heap, so that the sanitizer sees each edge
Canvas canvas{pixels.data()};

int count(uint8_t c) {
  int n = 0;
  for (uint8_t p : pixels) n += p == c;
  return n;
}

void drawing() {
  canvas.fill(3);
  CHECK(count(3) == W * H);
  canvas.rect(-5, -5, 10, 10, 4);
  CHECK(count(4) == 25);
  canvas.rect(W - 2, H - 3, 100, 100, 5);
  CHECK(count(5) == 6);
  canvas.rect(W, 0, 5, 5, 6);
  canvas.rect(0, 0, -5, 5, 6);
  canvas.rect(-9, 4, 5, 5, 6);
  CHECK(count(6) == 0);
  canvas.fill(0);
  canvas.frame(10, 10, 5, 4, 1);
  CHECK(count(1) == 14);
  canvas.fill(0);
  canvas.line(-10, -10, H + 200, H + 200, 1);
  CHECK(canvas.px[0] == 1 && canvas.px[100 * W + 100] == 1);
  canvas.fill(0);
  canvas.line(5, 9, 5, 5, 1);
  CHECK(count(1) == 5);
  canvas.fill(0);
  canvas.disc(160, 120, 2, 1);
  CHECK(count(1) == 21);
  canvas.disc(0, H, 500, 2);
  CHECK(count(0) == 0);
}

void blits() {
  const uint8_t bits[] = {0x80, 0x40, 0xFF, 0xC0};  // 10 x 2
  canvas.fill(0);
  canvas.blit1(0, 0, bits, 10, 2, 1);
  CHECK(canvas.px[0] == 1 && canvas.px[1] == 0 && canvas.px[9] == 1 && count(1) == 12);
  canvas.fill(0);
  canvas.blit1(-9, H - 1, bits, 10, 2, 1, 2);
  CHECK(canvas.px[(H - 1) * W] == 1 && count(1) == 1);
  const uint8_t indexed[] = {1, 2, 3, 4, 5, 6};  // 3 x 2
  canvas.fill(0);
  canvas.blit8(W - 2, -1, indexed, 3, 2, 5);
  CHECK(canvas.px[W - 2] == 4 && canvas.px[W - 1] == 0 && count(0) == W * H - 1);
  const uint8_t nibbles[] = {0x12, 0x30, 0x45, 0x60};  // 3 x 2
  canvas.fill(0);
  canvas.blit4(-1, 0, nibbles, 3, 2, 2, 16);
  CHECK(canvas.px[0] == 0 && canvas.px[1] == 19 && canvas.px[W] == 21 && canvas.px[W + 1] == 22);
}

void text() {
  const uint8_t bits[] = {0x80, 0x40};
  const Glyph glyphs[] = {{'?', 0, 1, 1, 0, 0, 2}, {'A', 1, 2, 1, 0, 3, 3}, {0xE4, 0, 1, 1, 1, 0, 4}};
  const Font font{bits, glyphs, 3, 8, 6};
  CHECK(text_width(font, "Aä✨") == 9);
  canvas.fill(0);
  CHECK(canvas.text(10, 20, font, "Aä", 7) == 17);
  CHECK(canvas.px[23 * W + 11] == 7 && canvas.px[20 * W + 14] == 7 && count(7) == 2);

  const char* s = "a\xC3\xA4\xE2\x9C\xA8\xF0\x9F\x98\x80";
  CHECK(utf8_next(s) == 'a' && utf8_next(s) == 0xE4 && utf8_next(s) == 0x2728 && utf8_next(s) == 0x1F600 && utf8_next(s) == 0);
  const char* bad = "\xFF\xC3";  // must not read past the end
  CHECK(utf8_next(bad) == 0xFFFD && utf8_next(bad) == 0xFFFD && utf8_next(bad) == 0);
}

void palette() {
  Palette p;
  p.reset();
  CHECK(p.rgb565[color::White] == 0xFFFF && p.rgb565[color::Black] == 0);
  CHECK(p.rgb565[color::Light] == Palette::pack(0xDF, 0xEE, 0xD5) && color::Light == 1);
  CHECK(p.rgb565[color::Pink] == Palette::pack(0xEB, 0x5D, 0x9D) && color::Style11 == 13);
  p.gradient(16, 20, 0x000000, 0xFFFFFF);
  CHECK(p.rgb565[16] == 0 && p.rgb565[20] == 0xFFFF);
  Palette q;
  q.blend(p, 0xEB5D9D, 256);
  CHECK(q.rgb565[16] == p.rgb565[color::Pink] && q.rgb565[20] == p.rgb565[color::Pink]);
  q.blend(p, 0xEB5D9D, 0);
  CHECK(!memcmp(&p, &q, sizeof p));
}

void numbers() {
  for (int i = 0; i < 65536; i += 64) CHECK(std::fabs(sin16(uint32_t(i)) - 32767 * std::sin(i * M_PI / 32768)) <= 1);
  CHECK(cos16(0) == 32767 && sin8(64) == 127 && sin8(192) == -127 && cos8(128) == -127);
  CHECK(sin16(0x10000 + 0x4000) == 32767 && sin16(uint32_t(-0x4000)) == -32767);
  for (uint32_t i = 0; i < 100000; i += 7) CHECK(isqrt(i) == uint32_t(std::sqrt(double(i))));
  CHECK(isqrt(0xFFFFFFFF) == 65535);
  Rng rng(7), same(7);
  for (int i = 0; i < 1000; i++) {
    const int v = rng.range(-3, 3);
    CHECK(v >= -3 && v <= 3 && v == same.range(-3, 3));
  }
}

void arena() {
  void* memory = malloc(ARENA_BYTES);
  Arena a(memory, ARENA_BYTES);
  auto* p = a.make<uint32_t>(100);
  CHECK(p && p[0] == 0 && p[99] == 0);
  p[99] = 1;
  CHECK(!a.overflowed && !a.alloc(ARENA_BYTES) && a.overflowed && !a.alloc(SIZE_MAX));
  a.reset();
  CHECK(!a.overflowed && a.alloc(ARENA_BYTES) == memory);
  a.reset();
  free(memory);
}

}  // namespace

int main() {
  drawing();
  blits();
  text();
  palette();
  numbers();
  arena();
  return check_result();
}
