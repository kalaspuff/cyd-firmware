#include "core/arena.h"

#include <cstring>

// With the address sanitizer (make test), memory that nobody allocated is out of bounds, and so is
// a gap after each allocation.
#if defined(__SANITIZE_ADDRESS__)
#include <sanitizer/asan_interface.h>
constexpr size_t GAP = 8;
#else
#define ASAN_POISON_MEMORY_REGION(p, n) ((void)0)
#define ASAN_UNPOISON_MEMORY_REGION(p, n) ((void)0)
constexpr size_t GAP = 0;
#endif

void Arena::reset() {
  used = 0;
  overflowed = false;
  ASAN_POISON_MEMORY_REGION(base, size);
}

void* Arena::alloc(size_t bytes) {
  const size_t room = size - used;
  if (bytes > room || ((bytes + 7) & ~size_t(7)) > room) {
    overflowed = true;
    return nullptr;
  }
  uint8_t* p = base + used;
  used += (bytes + 7) & ~size_t(7);
  used += used + GAP <= size ? GAP : 0;
  ASAN_UNPOISON_MEMORY_REGION(p, bytes);
  memset(p, 0, bytes);
  return p;
}
