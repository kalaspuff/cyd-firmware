// hal/clock.h without a device: for the simulator, the fake device and the tests.
#pragma once
#include "hal/clock.h"

void sim_clock(uint32_t t_ms);  // how much time has passed, since any moment
void sim_clock_set(int64_t unix_ms, TimeTrust trust);
