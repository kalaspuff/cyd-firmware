// Fixed-point sines and square roots, without floats at run time.
#pragma once
#include <cstdint>

// A full turn is 65536, so angles wrap by themselves in a uint16_t.
extern const int16_t SIN_TABLE[1024];
inline int sin16(uint32_t angle) { return SIN_TABLE[(angle & 0xFFFF) >> 6]; }  // -32767 to 32767
inline int cos16(uint32_t angle) { return sin16(angle + 0x4000); }

// A full turn is 256: for the inner loops.
extern const int8_t SIN8_TABLE[256];
inline int sin8(uint32_t angle) { return SIN8_TABLE[angle & 0xFF]; }  // -127 to 127
inline int cos8(uint32_t angle) { return sin8(angle + 64); }

uint32_t isqrt(uint32_t v);  // rounded down
