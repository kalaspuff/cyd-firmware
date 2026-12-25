#include "core/palette.h"

uint32_t mix_rgb(uint32_t a, uint32_t b, int amount) {
  uint32_t out = 0;
  for (int shift = 0; shift <= 16; shift += 8) {
    const int from = int(a >> shift & 255), to = int(b >> shift & 255);
    out |= uint32_t(from + (to - from) * amount / 256) << shift;
  }
  return out;
}

void Palette::gradient(int first, int last, uint32_t from, uint32_t to) {
  const int steps = last > first ? last - first : 1;
  for (int i = first; i <= last; i++) set(i, mix_rgb(from, to, (i - first) * 256 / steps));
}

void Palette::set_fixed() {
  for (int i = 0; i < 16; i++) set(i, FIXED_RGB[i]);
}

void Palette::reset() {
  set_fixed();
  for (int i = 16; i < 256; i++) rgb565[i] = rgb565[0];
}

void Palette::blend(const Palette& a, uint32_t rgb, int amount) {
  const int r = int(rgb >> 19 & 31), g = int(rgb >> 10 & 63), b = int(rgb >> 3 & 31);
  for (int i = 0; i < 256; i++) {
    const int c = a.rgb565[i], cr = c >> 11, cg = c >> 5 & 63, cb = c & 31;
    rgb565[i] = uint16_t((cr + (r - cr) * amount / 256) << 11 | (cg + (g - cg) * amount / 256) << 5 |
                         (cb + (b - cb) * amount / 256));
  }
}
