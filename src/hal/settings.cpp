#include "hal/settings.h"

#include <Preferences.h>

namespace {
constexpr char SPACE[] = "cyd";

// The first defaults, which didn't fit. Every change of a setting used to save them too, so finding
// them doesn't mean that anyone chose them.
constexpr TouchCalibration FIRST_EDGES{200, 3700, 240, 3800};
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
  if (p.isKey("touch") && p.getBytes("touch", &touch, sizeof touch) == sizeof touch && touch.valid() &&
      !(touch == FIRST_EDGES)) {
    s.touch = touch;
  }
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
  // Only edges of its own, so that a device without them follows the defaults.
  if (!(s.touch == TouchCalibration{})) p.putBytes("touch", &s.touch, sizeof s.touch);
  else if (p.isKey("touch")) p.remove("touch");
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

net::Network settings_load_network() {
  net::Network n;
  Preferences p;
  if (!p.begin(SPACE, false)) return n;
  if (p.isKey("ssid")) p.getString("ssid", n.ssid, sizeof n.ssid);
  if (p.isKey("password")) p.getString("password", n.password, sizeof n.password);
  p.end();
  return n;
}

void settings_save_network(const net::Network& n) {
  Preferences p;
  if (!p.begin(SPACE, false)) return;
  p.putString("ssid", n.ssid);
  p.putString("password", n.password);
  p.end();
}
