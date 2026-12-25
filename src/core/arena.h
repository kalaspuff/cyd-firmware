// Scratch memory for whatever is on the screen: allocated from the start, freed all at once.
#pragma once
#include <cstddef>
#include <cstdint>

constexpr size_t ARENA_BYTES = 40 * 1024;

struct Arena {
  uint8_t* base;
  size_t size;
  size_t used = 0;
  bool overflowed = false;  // an alloc didn't fit: the tests fail an effect for it

  Arena(void* memory, size_t bytes) : base(static_cast<uint8_t*>(memory)), size(bytes) { reset(); }

  void* alloc(size_t bytes);  // zeroed and aligned to 8 bytes, or nullptr when it doesn't fit
  template <typename T>
  T* make(size_t n = 1) {
    return static_cast<T*>(alloc(n * sizeof(T)));
  }
  void reset();
};
