#include "clock.h"

namespace {
int64_t offset_ms = 0;
uint32_t now_ms = 0;
TimeTrust trust = TimeTrust::None;
}  // namespace

void sim_clock(uint32_t t_ms) { now_ms = t_ms; }
void sim_clock_set(int64_t unix_ms, TimeTrust t) { offset_ms = unix_ms - now_ms, trust = t; }

void clock_begin() {}
void clock_tick() {}
void clock_set(int64_t unix_ms) { sim_clock_set(unix_ms, TimeTrust::Certain); }
WallTime clock_now() {
  if (trust == TimeTrust::None) return {};
  return {(offset_ms + now_ms) / 1000, trust};
}
