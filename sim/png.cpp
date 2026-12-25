// A PNG writer without dependencies: LZ77 with a one-entry hash and the fixed Huffman codes, which
// is plenty for flat colors.
#include "png.h"

#include <cstdio>
#include <cstring>

namespace {

struct Bits {
  std::vector<uint8_t>& out;
  uint32_t acc = 0;
  int n = 0;
  void put(uint32_t v, int count) {  // least significant bit first
    acc |= v << n;
    for (n += count; n >= 8; n -= 8, acc >>= 8) out.push_back(uint8_t(acc));
  }
  void code(uint32_t v, int count) {  // Huffman codes go most significant bit first
    uint32_t r = 0;
    for (int i = 0; i < count; i++) r |= (v >> i & 1) << (count - 1 - i);
    put(r, count);
  }
  void symbol(int s) {
    if (s < 144) code(uint32_t(0x30 + s), 8);
    else if (s < 256) code(uint32_t(0x190 + s - 144), 9);
    else if (s < 280) code(uint32_t(s - 256), 7);
    else code(uint32_t(0xC0 + s - 280), 8);
  }
  // DEFLATE's tables of lengths (4 codes per extra bit) and distances (2 per extra bit).
  void match(int length, int distance) {
    if (length == 258) {
      symbol(285);
    } else {
      const int l = length - 3;
      int extra = 0;
      while (l >> (extra + 3)) extra++;
      symbol(257 + extra * 4 + (l >> extra));
      put(uint32_t(l) & ((1u << extra) - 1), extra);
    }
    const int d = distance - 1;
    int extra = 0;
    while (d >> (extra + 2)) extra++;
    code(uint32_t(extra * 2 + (d >> extra)), 5);
    put(uint32_t(d) & ((1u << extra) - 1), extra);
  }
};

std::vector<uint8_t> zlib(const std::vector<uint8_t>& in) {
  std::vector<uint8_t> out = {0x78, 0x01};
  Bits bits{out};
  bits.put(3, 3);  // the last block, fixed codes
  std::vector<int> last(1 << 15, -1);
  const int n = int(in.size());
  for (int i = 0; i < n;) {
    int length = 0, distance = 0;
    if (i + 4 <= n) {
      uint32_t v;
      memcpy(&v, &in[size_t(i)], 4);
      int& slot = last[(v * 2654435761u) >> 17];
      if (slot >= 0 && i - slot <= 32768) {
        distance = i - slot;
        while (length < 258 && i + length < n && in[size_t(i + length)] == in[size_t(slot + length)]) length++;
      }
      slot = i;
    }
    if (length >= 4) {
      bits.match(length, distance);
      i += length;
    } else {
      bits.symbol(in[size_t(i++)]);
    }
  }
  bits.symbol(256);
  bits.put(0, 7);
  uint32_t a = 1, b = 0;
  for (uint8_t v : in) a = (a + v) % 65521, b = (b + a) % 65521;
  for (uint32_t v : {b >> 8, b, a >> 8, a}) out.push_back(uint8_t(v));
  return out;
}

void chunk(std::vector<uint8_t>& png, const char* type, const std::vector<uint8_t>& data) {
  auto be32 = [&](uint32_t v) {
    for (int s = 24; s >= 0; s -= 8) png.push_back(uint8_t(v >> s));
  };
  be32(uint32_t(data.size()));
  const size_t from = png.size();
  png.insert(png.end(), type, type + 4);
  png.insert(png.end(), data.begin(), data.end());
  uint32_t crc = ~0u;
  for (size_t i = from; i < png.size(); i++) {
    crc ^= png[i];
    for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
  }
  be32(~crc);
}

}  // namespace

bool write_png(const std::string& path, const Image& image) {
  const size_t stride = size_t(image.w) * 3;
  std::vector<uint8_t> raw;
  raw.reserve((stride + 1) * size_t(image.h));
  for (size_t y = 0; y < size_t(image.h); y++) {
    raw.push_back(0);  // no filter
    raw.insert(raw.end(), image.rgb.begin() + long(y * stride), image.rgb.begin() + long((y + 1) * stride));
  }
  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  const uint32_t w = uint32_t(image.w), h = uint32_t(image.h);
  chunk(png, "IHDR", {uint8_t(w >> 24), uint8_t(w >> 16), uint8_t(w >> 8), uint8_t(w), uint8_t(h >> 24), uint8_t(h >> 16),
                      uint8_t(h >> 8), uint8_t(h), 8, 2, 0, 0, 0});
  chunk(png, "IDAT", zlib(raw));
  chunk(png, "IEND", {});
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return false;
  const bool ok = fwrite(png.data(), 1, png.size(), f) == png.size();
  return fclose(f) == 0 && ok;
}
