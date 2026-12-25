#include "hal/settings.h"

#include <Preferences.h>

namespace {
constexpr char SPACE[] = "cyd";
}

Settings settings_load() {
  Settings s;
  Preferences p;
  if (!p.begin(SPACE, false)) return s;
  s.flipped = p.getBool("flipped", s.flipped);
  s.inverted = p.getBool("inverted", s.inverted);
  s.rgb = p.getBool("rgb", s.rgb);
  s.light = p.getUChar("light", s.light);
  if (s.light > 100) s.light = 100;
  TouchCalibration touch;
  if (p.isKey("touch") && p.getBytes("touch", &touch, sizeof touch) == sizeof touch && touch.valid()) s.touch = touch;
  p.end();
  return s;
}

void settings_save(const Settings& s) {
  Preferences p;
  if (!p.begin(SPACE, false)) return;
  p.putBool("flipped", s.flipped);
  p.putBool("inverted", s.inverted);
  p.putBool("rgb", s.rgb);
  p.putUChar("light", s.light);
  p.putBytes("touch", &s.touch, sizeof s.touch);
  p.end();
}

int64_t settings_load_clock() {
  Preferences p;
  if (!p.begin(SPACE, false)) return 0;
  const int64_t t = p.getLong64("clock", 0);
  p.end();
  return t;
}

void settings_save_clock(int64_t unix_s) {
  Preferences p;
  if (!p.begin(SPACE, false)) return;
  p.putLong64("clock", unix_s);
  p.end();
}
