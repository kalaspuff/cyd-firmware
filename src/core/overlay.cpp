#include "core/overlay.h"

#include <algorithm>
#include <cstring>

#include "assets/cyber.h"
#include "assets/fonts.h"
#include "assets/logos.h"
#include "core/sine.h"

namespace {

// One row of the screen, whatever its pixels are.
template <typename Pixel>
struct Row {
  Pixel* px;
  const Pixel* colors;
  // Paints x0 to x1 - 1, as far as it's on the screen.
  void span(int x0, int x1, uint8_t c) const {
    if (x0 < 0) x0 = 0;
    if (x1 > W) x1 = W;
    if (x0 < x1) std::fill(px + x0, px + x1, colors[c]);
  }
  void all(uint8_t c) const { span(0, W, c); }
};

int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// The order in which blocks dissolve: 0 to 255, spread evenly, and the same for the same block.
int noise(int x, int y) {
  uint32_t v = uint32_t(x) * 0x9E3779B1u ^ uint32_t(y) * 0x85EBCA77u;
  v = (v ^ v >> 15) * 0x2C1B3C6Du;
  return int((v ^ v >> 13) >> 24);
}

template <typename Pixel>
void iris(int y, const Row<Pixel>& row, const Overlay& o) {
  constexpr int FAR = 201, EDGE = 14;  // the corners are 200 px from the middle
  const int size = (FAR + EDGE) * (o.leaving ? int(o.amount) : 256 - o.amount) / 256;
  const int dy = y - H / 2, hole = size - EDGE;
  auto half = [&](int r) { return r > 0 && dy * dy < r * r ? int(isqrt(uint32_t(r * r - dy * dy))) : 0; };
  const int out = half(size), in = half(hole);
  row.span(0, W / 2 - out, o.color);
  row.span(W / 2 - out, W / 2 - in, o.edge);
  row.span(W / 2 + in, W / 2 + out, o.edge);
  row.span(W / 2 + out, W, o.color);
}

// Eight slats, which close and open one after the other.
template <typename Pixel>
void blinds(int y, const Row<Pixel>& row, const Overlay& o) {
  constexpr int SLAT = H / 8, EDGE = 4;
  const int slat = y / SLAT, reach = int(o.amount) * (SLAT + EDGE + 7 * 3) / 256 - slat * 3;
  const int at = y % SLAT;
  if (o.leaving) {
    if (at >= reach) row.all(o.color);
    else if (at >= reach - EDGE) row.all(o.edge);
  } else {
    if (at < reach - EDGE) row.all(o.color);
    else if (at < reach) row.all(o.edge);
  }
}

// A slope in steps of 10 px, like the letters, that crosses from the left to the right.
template <typename Pixel>
void wipe(int y, const Row<Pixel>& row, const Overlay& o) {
  constexpr int STEP = 10, EDGE = 30, LEAN = H * 2 / 3;
  const int at = int(o.amount) * (W + LEAN + EDGE) / 256 - y / STEP * STEP * LEAN / H;
  if (o.leaving) {
    row.span(at - EDGE, at, o.edge);
    row.span(at < 0 ? 0 : at, W, o.color);
  } else {
    row.span(0, at - EDGE, o.color);
    row.span(at - EDGE, at, o.edge);
  }
}

// Tiles in two colors that grow and shrink from the top left to the bottom right.
template <typename Pixel>
void tiles(int y, const Row<Pixel>& row, const Overlay& o) {
  constexpr int TILE = 40, LAST = (W + H) / TILE - 2;
  const int ty = y / TILE, dy = y % TILE;
  for (int tx = 0; tx < W / TILE; tx++) {
    int size = clamp((int(o.amount) * 2 - (tx + ty) * 256 / LAST) * TILE / 256, 0, TILE);
    if (o.leaving) size = TILE - size;
    const int from = (TILE - size) / 2;
    if (dy < from || dy >= from + size) continue;
    row.span(tx * TILE + from, tx * TILE + from + size, (tx + ty) & 1 ? o.edge : o.color);
  }
}

template <typename Pixel>
void dissolve(int y, const Row<Pixel>& row, const Overlay& o) {
  constexpr int BLOCK = 20, EDGE = 48;
  const int now = int(o.amount) * (256 + EDGE) / 256;
  for (int bx = 0; bx < W / BLOCK; bx++) {
    const int age = now - noise(bx + (o.leaving ? 32 : 0), y / BLOCK);
    if (o.leaving ? age >= EDGE : age <= 0) continue;
    const bool fresh = o.leaving ? age > 0 : age < EDGE;
    row.span(bx * BLOCK, (bx + 1) * BLOCK, fresh ? o.edge : o.color);
  }
}

// Half the width of the logo's cube, `dy` below its middle, at `zoom` / 256 of 200 px. The cube is
// 152 px wide, and its sides go from 38 px above to 55 px below the middle.
int cube_half(int dy, int zoom) {
  if (zoom <= 0) return 0;
  const int v = dy * 256 / zoom;
  if (v < -100 || v >= 100) return 0;
  const int half = v < -38 ? 5 + (v + 100) * 71 / 62 : v < 55 ? 76 : 76 - (v - 55) * 71 / 45;
  return half * zoom / 256;
}

// The logo on its cube flies at the viewer until it's all there is. Then the next cube is a hole.
template <typename Pixel>
void cube(int y, const Row<Pixel>& row, const Overlay& o) {
  constexpr int FULL = 256 * 13 / 4, RING = 14;  // at FULL the cube is larger than the screen
  const int a = o.amount, dy = y - H / 2;
  const int logo = o.leaving ? FULL + a * 4 : a * a / 256 * FULL / 256;
  if (logo < 16) return;

  const assets::Bitmap& b = assets::LOGO_200;
  const int step = 65536 * 256 / logo;  // in 1 / 65536 of the logo's pixels, for each of the screen's
  const int v = b.h / 2 + ((dy * step) >> 16);
  const uint8_t* bits = v >= 0 && v < b.h ? b.bits + v * ((b.w + 7) / 8) : nullptr;
  auto side = [&](int from, int to) {
    if (from < 0) from = 0;
    if (to > W) to = W;
    row.span(from, to, o.color);
    if (!bits) return;
    const Pixel ink = row.colors[o.edge];
    int u = b.w / 2 * 65536 + (from - W / 2) * step;
    for (int x = from; x < to; x++, u += step) {
      const int i = u >> 16;
      if (unsigned(i) < b.w && bits[i >> 3] & 0x80 >> (i & 7)) row.px[x] = ink;
    }
  };
  if (!o.leaving) {
    const int half = a >= 256 ? W / 2 : cube_half(dy, logo);
    side(W / 2 - half, W / 2 + half);
    return;
  }
  const int hole = a * a / 256 * FULL / 256, in = cube_half(dy, hole);
  const int out = a ? cube_half(dy, hole + hole / 8 + RING) : 0;
  side(0, W / 2 - out);
  row.span(W / 2 - out, W / 2 - in, o.edge);
  row.span(W / 2 + in, W / 2 + out, o.edge);
  side(W / 2 + out, W);
}

// --- Texts --------------------------------------------------------------------------------------

constexpr int MOST_WORDS = 12, CAPITALS_TOP = 3, CAPITALS_END = 13;  // rows of JERSEY_10
constexpr int SPACE = 4;

// How many pixels a dot gets, for a line of w x h dots when there are `lines` of them. The letters
// may be stretched to fill the screen, but stay letters.
void fit(int w, int h, int lines, int& sx, int& sy) {
  sx = (W - 10) / w, sy = (H / lines - 8) / h;
  if (sy > sx * 5 / 2) sy = sx * 5 / 2;
  if (sx > sy * 2) sx = sy * 2;
}

// The width in dots, without the gap after the last letter.
int dots(const char* word) {
  int pen = 0, end = 0;
  while (const uint32_t code = utf8_next(word)) {
    const Glyph* g = assets::JERSEY_10.find(code);
    if (!g) continue;
    end = pen + g->dx + g->w, pen += g->advance;
  }
  return end;
}

void put_word(BigText::Line& line, int x, const char* word, int& lo, int& hi) {
  const Font& font = assets::JERSEY_10;
  while (const uint32_t code = utf8_next(word)) {
    const Glyph* g = font.find(code);
    if (!g) continue;
    const uint8_t* bits = font.bits + g->offset;
    for (int gy = 0; gy < g->h; gy++, bits += (g->w + 7) / 8) {
      const int y = g->dy + gy;
      if (y < 0 || y >= BigText::ROWS) continue;
      if (y < lo) lo = y;
      if (y >= hi) hi = y + 1;
      for (int gx = 0; gx < g->w; gx++) {
        const int at = x + g->dx + gx;
        if (bits[gx >> 3] & 0x80 >> (gx & 7) && unsigned(at) < unsigned(BigText::COLUMNS))
          line.dots[y][at >> 3] |= uint8_t(0x80 >> (at & 7));
      }
    }
    x += g->advance;
  }
}

}  // namespace

bool BigText::set(const char* utf8) {
  lines = 0;
  // A copy in capitals, cut into words.
  char copy[72];
  const char* word[MOST_WORDS];
  int width[MOST_WORDS], words = 0;
  size_t n = 0;
  bool inside = false;
  for (; *utf8; utf8++) {
    if (n + 1 >= sizeof copy) return false;
    char c = *utf8;
    if (c == ' ') {
      if (inside) copy[n++] = 0;
      inside = false;
      continue;
    }
    if (!inside) {
      if (words == MOST_WORDS) return false;
      word[words++] = copy + n;
      inside = true;
    }
    if (c >= 'a' && c <= 'z') c = char(c - 32);
    // The small letters of Latin-1, such as the umlauts, are C3 A0 to C3 BE.
    const uint8_t u = uint8_t(c), last = n ? uint8_t(copy[n - 1]) : 0;
    if (last == 0xC3 && u >= 0xA0 && u <= 0xBE && u != 0xB7) c = char(u - 32);
    copy[n++] = c;
  }
  copy[n] = 0;
  if (!words) return false;
  for (int i = 0; i < words; i++) width[i] = dots(word[i]);

  const assets::Bitmap& logo = assets::CYBER_304;
  auto is_logo = [&](int from, int to) { return to - from == 1 && !strcmp(word[from], "CYBER"); };

  // Try every way to break it: the one whose thinnest line is the thickest reads from farthest.
  auto size = [&](int from, int to, int of) {
    if (is_logo(from, to)) return logo.w / dots("CYBER");
    int w = (to - from - 1) * SPACE, sx, sy;
    for (int i = from; i < to; i++) w += width[i];
    if (w <= 0 || w > COLUMNS) return 0;
    fit(w, CAPITALS_END - CAPITALS_TOP, of, sx, sy);
    return sx < sy ? sx : sy;
  };
  int best = 0, ends[LINES] = {};
  for (int a = 1; a <= words; a++) {
    for (int b = a; b <= words; b++) {
      if (a == b && b < words) continue;  // the second line may only be empty if the third is
      const int of = b < words ? 3 : a < words ? 2 : 1;
      int least = size(0, a, of);
      for (const int s : {of > 1 ? size(a, b, of) : least, of > 2 ? size(b, words, of) : least}) least = s < least ? s : least;
      if (least > best) best = least, lines = uint8_t(of), ends[0] = a, ends[1] = b, ends[2] = words;
    }
  }
  if (best < 3) return lines = 0, false;

  for (int i = 0, from = 0; i < lines; from = ends[i++]) {
    Line& l = line[i];
    l.logo = nullptr;
    if (is_logo(from, ends[i])) {
      l.logo = &logo, l.w = logo.w, l.h = logo.h, l.sx = l.sy = 1;
      continue;
    }
    memset(l.dots, 0, sizeof l.dots);
    int x = 0, lo = CAPITALS_TOP, hi = CAPITALS_END, sx, sy;
    for (int k = from; k < ends[i]; k++) put_word(l, x, word[k], lo, hi), x += width[k] + SPACE;
    l.w = uint16_t(x - SPACE), l.h = uint16_t(hi - lo);
    if (lo) memmove(l.dots, l.dots + lo, size_t(ROWS - lo) * sizeof l.dots[0]);
    fit(l.w, l.h, lines, sx, sy);
    l.sx = uint8_t(sx), l.sy = uint8_t(sy);
  }
  return true;
}

namespace {

template <typename Pixel>
void text(int y, const Row<Pixel>& row, const Overlay& o) {
  if (y < o.top || y >= o.top + o.height || !o.text.lines) return;
  // The row of the sheet. A whole one that comes or goes takes its text along at half its speed.
  const int v = o.height == H ? y - o.top / 2 : (y - o.top) * H / o.height;
  const int i = v * o.text.lines / H;
  const Overlay::Band& b = o.band[i];
  if (b.from >= b.to) return;
  row.span(b.from, b.to, o.paper);

  const BigText::Line& l = o.text.line[i];
  const int middle = (2 * i + 1) * H / (2 * o.text.lines), w = l.w * l.sx, h = l.h * l.sy;
  const int at = (v - middle) * 256 / b.zoom + h / 2;
  if (at < 0 || at >= h) return;
  const uint8_t* bits = l.logo ? l.logo->bits + at * ((l.w + 7) / 8) : l.dots[at / l.sy];
  auto lit = [&](int c) { return c < l.w && bits[c >> 3] & 0x80 >> (c & 7); };
  auto pixel = [&](int c) { return clamp(W / 2 + (c * l.sx - w / 2) * b.zoom / 256, b.from, b.to); };
  for (int c = 0; c < l.w; c++) {
    if (!lit(c)) continue;
    const int from = c;
    while (lit(c)) c++;
    row.span(pixel(from), pixel(c), o.ink);
  }
}

}  // namespace

template <typename Pixel>
void Overlay::paint(int y, Pixel* px, const Pixel* colors) const {
  const Row<Pixel> row{px, colors};
  switch (kind) {
    case None: return;
    case Iris: return iris(y, row, *this);
    case Blinds: return blinds(y, row, *this);
    case Wipe: return wipe(y, row, *this);
    case Tiles: return tiles(y, row, *this);
    case Dissolve: return dissolve(y, row, *this);
    case Cube: return cube(y, row, *this);
    case Text: return ::text(y, row, *this);
  }
}
template void Overlay::paint(int, uint8_t*, const uint8_t*) const;
template void Overlay::paint(int, uint16_t*, const uint16_t*) const;

uint16_t Overlay::rgb565(int color) {
  const uint32_t rgb = color == LOGO_YELLOW ? LOGO_YELLOW_RGB : FIXED_RGB[color];
  return Palette::pack(uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb));
}

const char* overlay_name(int kind) {
  static const char* const NAMES[] = {"none", "iris", "blinds", "wipe", "tiles", "dissolve", "cube", "flash"};
  return kind >= 0 && kind <= Overlay::Text ? NAMES[kind] : nullptr;
}
