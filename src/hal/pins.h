// The ESP32-2432S028's wiring.
#pragma once

namespace pin {
constexpr int DISPLAY_DC = 2, DISPLAY_CS = 15, DISPLAY_SCK = 14, DISPLAY_MOSI = 13, BACKLIGHT = 21;
constexpr int TOUCH_CS = 33, TOUCH_CLK = 25, TOUCH_MOSI = 32, TOUCH_MISO = 39;
constexpr int LED_RED = 4, LED_GREEN = 16, LED_BLUE = 17;  // lit when low
constexpr int BOOT = 0;                                    // pressed when low
// The SD card is on 5, 18, 19 and 23. It isn't ours: nothing may drive those pins.
}  // namespace pin
