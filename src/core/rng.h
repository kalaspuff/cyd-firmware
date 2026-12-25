// Random numbers, the same everywhere for the same seed.
#pragma once
#include <cstdint>

// xorshift32: small, fast and the same everywhere for the same seed.
struct Rng {
  uint32_t state;
  explicit Rng(uint32_t seed = 1) : state(seed ? seed : 1) {}
  uint32_t next() {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
  }
  uint32_t below(uint32_t n) { return uint32_t(uint64_t(next()) * n >> 32); }              // 0 to n-1
  int range(int lo, int hi) { return lo + int(below(uint32_t(hi - lo + 1))); }  // lo to hi, both included
};
