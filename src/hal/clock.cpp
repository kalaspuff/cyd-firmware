#include "hal/clock.h"

#include <Arduino.h>
#include <esp_attr.h>
#include <esp_system.h>
#include <sys/time.h>

#include <atomic>

#include "hal/settings.h"

namespace {

constexpr uint32_t SAVE_MS = 5 * 60 * 1000;
constexpr uint32_t MAGIC = 0x40C3C10C;

// The ESP32 keeps counting through a restart, unless it lost its power or was reset by its pin, and
// this memory says then how good the time was. Its content is random after a power cut.
RTC_NOINIT_ATTR struct {
  uint32_t magic, trust, check;
} kept;

std::atomic<TimeTrust> trust{TimeTrust::None};
std::atomic<bool> save_now{false};
uint32_t saved_ms = 0;

void set(int64_t unix_ms, TimeTrust t) {
  timeval tv = {};
  tv.tv_sec = time_t(unix_ms / 1000);
  tv.tv_usec = suseconds_t(unix_ms % 1000 * 1000);
  settimeofday(&tv, nullptr);
  trust = t;
  kept.magic = MAGIC, kept.trust = uint32_t(t), kept.check = ~(MAGIC ^ uint32_t(t));
}

}  // namespace

void clock_begin() {
  const esp_reset_reason_t why = esp_reset_reason();
  const bool kept_counting = why != ESP_RST_POWERON && why != ESP_RST_BROWNOUT && why != ESP_RST_UNKNOWN && why != ESP_RST_EXT;
  if (kept_counting && kept.magic == MAGIC && kept.trust <= uint32_t(TimeTrust::Certain) &&
      kept.check == ~(MAGIC ^ kept.trust) && time(nullptr) > 1767225600) {
    trust = TimeTrust(kept.trust);
  } else if (const int64_t last = settings_load_clock()) {
    set(last * 1000, TimeTrust::Uncertain);
  }
}

WallTime clock_now() {
  const TimeTrust t = trust;
  return {t == TimeTrust::None ? 0 : int64_t(time(nullptr)), t};
}

void clock_set(int64_t unix_ms) {
  set(unix_ms, TimeTrust::Certain);
  save_now = true;
}

void clock_tick() {
  if (trust == TimeTrust::None || (!save_now && millis() - saved_ms < SAVE_MS)) return;
  save_now = false;
  saved_ms = millis();
  settings_save_clock(time(nullptr));
}
