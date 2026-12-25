// 256 colors in RGB565. Indices 0 to 15 are fixed, effects own 16 to 255.
#pragma once
#include <cstdint>

// The fixed colors. Style0 to Style11 are the style guide's colors 0 to 11.
namespace color {
enum : uint8_t {
  Dark = 0, Light = 1,
  Style0 = 2, Style1, Style2, Style3, Style4, Style5, Style6, Style7, Style8, Style9, Style10, Style11,
  Green = 2, Teal, Lavender, Purple, Pink, Coral, Orange, Yellow, Sage, Forest, Taupe, Brown,
  Black = 14, White = 15,
  FirstFree = 16,  // the first index an effect owns
};
}

constexpr uint32_t FIXED_RGB[16] = {
    0x031202, 0xDFEED5, 0x75B54B, 0x13AEA3, 0x999FCD, 0xB78FBF, 0xEB5D9D, 0xEB6F83,
    0xF28931, 0xFAB93E, 0x7EAE83, 0x3B5831, 0xB69D93, 0x584744, 0x000000, 0xFFFFFF,
};

struct Palette {
  uint16_t rgb565[256];

  void set(int i, uint8_t r, uint8_t g, uint8_t b) { rgb565[i & 255] = pack(r, g, b); }
  void set(int i, uint32_t rgb) { set(i, uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb)); }

  // Fills indices first to last with an even blend from one 0xRRGGBB color to another.
  void gradient(int first, int last, uint32_t from, uint32_t to);

  void set_fixed();  // puts the fixed colors in 0 to 15
  void reset();      // the fixed colors, and dark everywhere else

  // This palette = a blended towards one color: amount 0 is a, 256 is all `rgb`.
  void blend(const Palette& a, uint32_t rgb, int amount);

  static constexpr uint16_t pack(uint8_t r, uint8_t g, uint8_t b) {
    return uint16_t((r >> 3) << 11 | (g >> 2) << 5 | b >> 3);
  }
};

// Blends two 0xRRGGBB colors: amount 0 is a, 256 is b.
uint32_t mix_rgb(uint32_t a, uint32_t b, int amount);
