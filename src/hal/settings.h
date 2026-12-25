// What survives a power cut, in NVS.
#pragma once
#include <cstdint>

#include "core/input.h"
#include "net/updater.h"

struct Settings {
  bool flipped = false;   // the picture is upside down
  bool inverted = false;  // for panels that show a negative
  bool rgb = false;       // for panels that swap red and blue
  uint8_t light = 100;    // the backlight, in percent
  TouchCalibration touch;
};

Settings settings_load();
void settings_save(const Settings& settings);

int64_t settings_load_clock();  // Unix seconds, or 0
void settings_save_clock(int64_t unix_s);

net::Network settings_load_network();  // the second WiFi, from the console: no name if there is none
void settings_save_network(const net::Network& network);
