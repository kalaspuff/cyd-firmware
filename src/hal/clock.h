// The wall clock. The board has no battery for it, so after a power cut it goes on from the last
// time that was saved, and says that this is uncertain.
#pragma once
#include <cstdint>

#include "core/screen.h"

void clock_begin();
WallTime clock_now();  // from any task

// Sets the clock, from any task: call this with the time from NTP. It is certain from then on.
void clock_set(int64_t unix_ms);

void clock_tick();  // call it every now and then: saves the time every few minutes
