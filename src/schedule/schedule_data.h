// The schedule the firmware ships with: data/schedule.bin, for Schedule::open().
#pragma once

#include <cstddef>
#include <cstdint>

namespace schedule {

extern const uint8_t kBuiltIn[];
extern const size_t kBuiltInSize;

}  // namespace schedule
