// The XPT2046 touch panel, on pins of its own, read without an SPI peripheral.
#pragma once
#include "core/input.h"

void touch_begin();
TouchSample touch_read();  // takes about 0.1 ms, or 0.6 ms while the panel is touched
