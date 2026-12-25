// Timing curves, shared by the effects that tell a story: floats, so for once a frame, not per pixel.
#pragma once
#include <cstdint>

constexpr float clamp01(float k) { return k < 0 ? 0 : k > 1 ? 1 : k; }
// How far t is on the way from `from` to `from + length`, both in milliseconds: 0 to 1.
constexpr float progress(uint32_t t, uint32_t from, uint32_t length) {
  return t <= from ? 0 : t - from >= length ? 1 : float(t - from) / float(length);
}
constexpr float ease_in(float k) { return k * k * k; }
constexpr float ease_out(float k) { return 1 - (1 - k) * (1 - k) * (1 - k); }
constexpr float ease_both(float k) { return k * k * (3 - 2 * k); }
// Goes a tenth too far, and comes back.
constexpr float ease_back(float k) { return 1 + 2.7f * (k - 1) * (k - 1) * (k - 1) + 1.7f * (k - 1) * (k - 1); }
constexpr float mix(float a, float b, float k) { return a + (b - a) * k; }
constexpr int iround(float v) { return int(v < 0 ? v - 0.5f : v + 0.5f); }
