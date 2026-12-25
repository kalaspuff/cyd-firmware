#include <cstring>
#include <vector>

#include "check.h"
#include "core/overlay.h"
#include "core/rng.h"

namespace {

constexpr uint8_t LIVE = 200;  // no color of an overlay
std::vector<uint8_t> picture(size_t(W) * H);

// Paints over a live picture, and returns how many pixels of it are left. Rows are exactly as long
// as they are, so that the sanitizer sees what goes past them.
int left(const Overlay& o) {
  uint8_t colors[Overlay::COLORS];
  uint16_t wide[Overlay::COLORS];
  for (int i = 0; i < Overlay::COLORS; i++) colors[i] = uint8_t(i), wide[i] = uint16_t(i * 1000 + 1);
  int n = 0;
  for (int y = 0; y < H; y++) {
    std::vector<uint8_t> row(W, LIVE);
    std::vector<uint16_t> shown(W, 0);
    o.paint(y, row.data(), colors);
    o.paint(y, shown.data(), wide);
    for (int x = 0; x < W; x++) {
      n += row[size_t(x)] == LIVE;
      if (shown[size_t(x)] != (row[size_t(x)] == LIVE ? 0 : row[size_t(x)] * 1000 + 1)) check_failures++;
    }
    memcpy(&picture[size_t(y) * W], row.data(), W);
  }
  return n;
}

void masks() {
  for (int k = 1; k <= Overlay::MASKS; k++) {
    Overlay o;
    o.kind = Overlay::Kind(k), o.color = color::Teal, o.edge = color::Pink;
    int before = W * H + 1;
    for (int a = 0; a <= 256; a += 4) {
      o.amount = uint16_t(a);
      const int n = left(o);
      if (a == 0) CHECK(n == W * H);
      if (a == 256) CHECK(n == 0);
      CHECK(n <= before);
      before = n;
    }
    o.leaving = true, before = -1;
    for (int a = 0; a <= 256; a += 4) {
      o.amount = uint16_t(a);
      const int n = left(o);
      if (a == 0) CHECK(n == 0);
      if (a == 256) CHECK(n == W * H);
      CHECK(n >= before);
      before = n;
    }
    if (check_failures) return void(printf("%s\n", overlay_name(k)));
  }
}

void texts() {
  Overlay o;
  o.kind = Overlay::Text;
  auto fits = [&](const char* s) { return o.text.set(s); };
  CHECK(!fits("") && !fits("   ") && !fits("MISSISSIPPISTEAMBOAT") && !o.text.lines);
  CHECK(!fits("a b c d e f g h i j k l m n") && !fits("one text that is much longer than anything that could ever be put on a small screen"));
  CHECK(left(o) == W * H);

  CHECK(fits("  hack the   planet ") && o.text.lines == 3 && o.text.line[1].w > 15);
  for (auto& b : o.band) b = {0, W, 256};
  CHECK(left(o) == 0);
  // The lines fill the screen, with an even margin.
  auto extent = [&](int& x0, int& x1, int& y0, int& y1) {
    x0 = W, y0 = H, x1 = y1 = 0;
    for (int y = 0; y < H; y++)
      for (int x = 0; x < W; x++)
        if (picture[size_t(y) * W + size_t(x)] == color::Black)
          x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1, y0 = y < y0 ? y : y0, y1 = y > y1 ? y : y1;
  };
  int x0, x1, y0, y1;
  for (const char* s : {"CCC", "40C3", "CYBER CYBER CYBER", "USE MORE BANDWIDTH", "BE EXCELLENT", "DON'T PANIC", "MODEL CITIZEN", "\xC3\xA4\xC3\xB6\xC3\xBC?"}) {
    CHECK(fits(s) && left(o) == 0);
    extent(x0, x1, y0, y1);
    CHECK(x0 >= 0 && x0 <= 22 && x1 >= W - 22 && y0 >= 2 && y0 <= 12 && y1 >= H - 12 && y1 < H - 2);
  }
  CHECK(fits("Cyber") && o.text.line[0].logo && left(o) == 0);
  extent(x0, x1, y0, y1);
  CHECK(x0 == 8 && x1 == 311 && y1 - y0 == 72);

  // Anything the console may send, in any place.
  Rng rng(3);
  for (int i = 0; i < 1500; i++) {
    char s[81];
    const uint32_t n = rng.below(sizeof s);
    for (uint32_t k = 0; k < n; k++) s[k] = char(rng.below(4) ? rng.range('A', 'Z') : rng.below(3) ? ' ' : rng.range(1, 255));
    s[rng.below(3) ? n % 12 : n] = 0;
    fits(s);
    o.top = int16_t(rng.range(-H, H)), o.height = int16_t(rng.below(2) ? H : rng.range(1, H));
    for (auto& b : o.band) b = {int16_t(rng.range(0, W)), int16_t(rng.range(0, W)), uint16_t(rng.range(1, 2000))};
    left(o);
  }
}

}  // namespace

int main() {
  masks();
  texts();
  return check_result();
}
