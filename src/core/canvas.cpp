#include "core/canvas.h"

#include <cstring>

namespace {

// The part of a w x h box at (x, y) that is on the canvas, in the box's own coordinates.
struct Clip {
  int x0, y0, x1, y1;
  Clip(int x, int y, int w, int h)
      : x0(x < 0 ? -x : 0), y0(y < 0 ? -y : 0), x1(x + w > W ? W - x : w), y1(y + h > H ? H - y : h) {}
};

}  // namespace

void Canvas::fill(uint8_t c) { memset(px, c, size_t(W) * H); }

void Canvas::rect(int x, int y, int w, int h, uint8_t c) {
  const Clip k(x, y, w, h);
  if (k.x1 <= k.x0) return;
  for (int j = k.y0; j < k.y1; j++) memset(px + (y + j) * W + x + k.x0, c, size_t(k.x1 - k.x0));
}

void Canvas::frame(int x, int y, int w, int h, uint8_t c) {
  if (w <= 0 || h <= 0) return;
  hline(x, y, w, c);
  hline(x, y + h - 1, w, c);
  vline(x, y, h, c);
  vline(x + w - 1, y, h, c);
}

void Canvas::line(int x0, int y0, int x1, int y1, uint8_t c) {
  // Nothing to see when both ends are past the same edge.
  if ((x0 < 0 && x1 < 0) || (y0 < 0 && y1 < 0) || (x0 >= W && x1 >= W) || (y0 >= H && y1 >= H)) return;
  const int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
  const int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
  for (int err = dx + dy;;) {
    pixel(x0, y0, c);
    if (x0 == x1 && y0 == y1) return;
    const int e2 = 2 * err;
    if (e2 >= dy) err += dy, x0 += sx;
    if (e2 <= dx) err += dx, y0 += sy;
  }
}

void Canvas::disc(int cx, int cy, int r, uint8_t c) {
  if (r < 0) return;
  int x = r;
  for (int y = 0; y <= r; y++) {
    while (x > 0 && x * x + y * y > r * r + r) x--;
    hline(cx - x, cy + y, 2 * x + 1, c);
    if (y) hline(cx - x, cy - y, 2 * x + 1, c);
  }
}

void Canvas::blit1(int x, int y, const uint8_t* bits, int w, int h, uint8_t fg, int bg) {
  const Clip k(x, y, w, h);
  const int stride = (w + 7) / 8;
  for (int j = k.y0; j < k.y1; j++) {
    const uint8_t* src = bits + j * stride;
    uint8_t* dst = px + (y + j) * W + x;
    for (int i = k.x0; i < k.x1; i++) {
      if (src[i >> 3] & (0x80 >> (i & 7))) dst[i] = fg;
      else if (bg >= 0) dst[i] = uint8_t(bg);
    }
  }
}

void Canvas::blit8(int x, int y, const uint8_t* src, int w, int h, int key) {
  const Clip k(x, y, w, h);
  if (k.x1 <= k.x0) return;
  for (int j = k.y0; j < k.y1; j++) {
    const uint8_t* s = src + j * w;
    uint8_t* dst = px + (y + j) * W + x;
    if (key < 0) {
      memcpy(dst + k.x0, s + k.x0, size_t(k.x1 - k.x0));
      continue;
    }
    for (int i = k.x0; i < k.x1; i++)
      if (s[i] != key) dst[i] = s[i];
  }
}

void Canvas::blit4(int x, int y, const uint8_t* src, int w, int h, int key, uint8_t base) {
  const Clip k(x, y, w, h);
  const int stride = (w + 1) / 2;
  for (int j = k.y0; j < k.y1; j++) {
    const uint8_t* s = src + j * stride;
    uint8_t* dst = px + (y + j) * W + x;
    for (int i = k.x0; i < k.x1; i++) {
      const int v = i & 1 ? s[i >> 1] & 15 : s[i >> 1] >> 4;
      if (v != key) dst[i] = uint8_t(v + base);
    }
  }
}

const Glyph* Font::find(uint32_t code) const {
  for (;;) {
    int lo = 0, hi = count;
    while (lo < hi) {
      const int mid = (lo + hi) / 2;
      if (glyphs[mid].code < code) lo = mid + 1;
      else hi = mid;
    }
    if (lo < count && glyphs[lo].code == code) return &glyphs[lo];
    if (code == '?') return nullptr;
    code = '?';
  }
}

uint32_t utf8_next(const char*& s) {
  const uint8_t first = uint8_t(*s);
  if (!first) return 0;
  s++;
  if (first < 0x80) return first;
  const int more = first >= 0xF0 && first < 0xF5 ? 3 : first >= 0xE0 && first < 0xF0 ? 2 : first >= 0xC2 && first < 0xE0 ? 1 : 0;
  if (!more) return 0xFFFD;
  uint32_t code = first & (0x3Fu >> more);
  for (int i = 0; i < more; i++) {
    if ((uint8_t(*s) & 0xC0) != 0x80) return 0xFFFD;
    code = code << 6 | (uint8_t(*s++) & 0x3F);
  }
  return code;
}

int Canvas::text(int x, int y, const Font& font, const char* utf8, uint8_t c) {
  while (const uint32_t code = utf8_next(utf8)) {
    const Glyph* g = font.find(code);
    if (!g) continue;
    blit1(x + g->dx, y + g->dy, font.bits + g->offset, g->w, g->h, c);
    x += g->advance;
  }
  return x;
}

int text_width(const Font& font, const char* utf8) {
  int width = 0;
  while (const uint32_t code = utf8_next(utf8))
    if (const Glyph* g = font.find(code)) width += g->advance;
  return width;
}
