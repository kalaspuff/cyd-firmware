// The XPT2046 touch panel, on pins of its own, read without an SPI peripheral.
#pragma once

void touch_begin();
bool touch_read(int& raw_x, int& raw_y);  // false when nobody touches it; takes less than 1 ms
