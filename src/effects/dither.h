// Ordered dithering, shared by the effects: a color that lies between two others is shown as a
// regular pattern of both, like in print.
#pragma once
#include <cstdint>

// Thresholds 0 to 15. A share of n sixteenths is lit where n > BAYER4[y & 3][x & 3].
constexpr uint8_t BAYER4[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
